#include "net.hpp"

#include <algorithm>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "log.hpp"
#include "websocket.hpp"

namespace iraklia::server {

namespace {

using Clock = std::chrono::steady_clock;
using std::chrono::seconds;

constexpr std::size_t kMaxConnections = 1000;
constexpr std::size_t kPauseReading = 1u << 20;  // a client that does not read its answers is not read either…
constexpr std::size_t kMaxWaiting = 32u << 20;   // …and is dropped if the others' moves pile up for it
constexpr auto kHandshakeTime = seconds(10), kPingEvery = seconds(20), kPongTime = seconds(20), kCloseTime = seconds(5);

#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket kNone = INVALID_SOCKET;
void close_socket(Socket s) { closesocket(s); }
bool would_block() { return WSAGetLastError() == WSAEWOULDBLOCK; }
bool set_nonblocking(Socket s) { u_long on = 1; return ioctlsocket(s, FIONBIO, &on) == 0; }
int wait(std::vector<pollfd>& fds, int ms) { return WSAPoll(fds.data(), static_cast<ULONG>(fds.size()), ms); }
std::string last_error() { return "erreur " + std::to_string(WSAGetLastError()); }
constexpr int kSendFlags = 0;
struct Startup {
    Startup() { WSADATA d; if (WSAStartup(MAKEWORD(2, 2), &d) != 0) throw std::runtime_error("réseau indisponible"); }
    ~Startup() { WSACleanup(); }
};
#else
using Socket = int;
constexpr Socket kNone = -1;
void close_socket(Socket s) { ::close(s); }
bool would_block() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }
bool set_nonblocking(Socket s) { return ::fcntl(s, F_SETFL, ::fcntl(s, F_GETFL) | O_NONBLOCK) == 0 && ::fcntl(s, F_SETFD, FD_CLOEXEC) == 0; }
int wait(std::vector<pollfd>& fds, int ms) { return ::poll(fds.data(), static_cast<nfds_t>(fds.size()), ms); }
std::string last_error() { return std::strerror(errno); }
constexpr int kSendFlags = MSG_NOSIGNAL;
struct Startup {};
#endif

struct Handle {
    Socket s = kNone;
    explicit Handle(Socket socket) : s(socket) {}
    Handle(Handle&& o) noexcept : s(std::exchange(o.s, kNone)) {}
    Handle& operator=(Handle&& o) noexcept { std::swap(s, o.s); return *this; }
    ~Handle() { if (s != kNone) close_socket(s); }
};

/// Time given to one client's messages before the others get their turn: 64 KB can hold thousands of requests.
constexpr auto kTurnShare = std::chrono::milliseconds(5);

struct Connection {
    ConnId id;
    Handle socket;
    ws::Reader reader{};
    std::string request{}, out{};  // out: bytes still to send
    std::size_t sent = 0;
    bool unread = false;           // messages already received may be left in the reader
    bool open = false;             // handshake done
    bool closing = false;          // everything said: send what is left, then close
    bool half_closed = false;      // nothing more to send
    bool dead = false;
    Clock::time_point since = Clock::now(), heard = since, pinged{};  // since: start, or start of the closing
    Connection(ConnId number, Handle h) : id(number), socket(std::move(h)) {}
    std::size_t waiting() const { return out.size() - sent; }
    bool ready() const { return unread && !closing && waiting() < kPauseReading; }
};

std::string address(const sockaddr* a, socklen_t size) {
    char host[NI_MAXHOST], port[NI_MAXSERV];
    if (getnameinfo(a, size, host, sizeof(host), port, sizeof(port), NI_NUMERICHOST | NI_NUMERICSERV) != 0) return "?";
    return "('" + std::string(host) + "', " + port + ")";
}

std::vector<Handle> listen_on(const std::string& host, int port) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
    addrinfo* list = nullptr;
    if (getaddrinfo(host.empty() ? nullptr : host.c_str(), std::to_string(port).c_str(), &hints, &list) != 0) throw std::runtime_error("adresse inconnue : " + host);
    const std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> owner(list, freeaddrinfo);
    std::vector<Handle> out;
    std::string where, error;
    for (const auto* a = list; a; a = a->ai_next) {
        Handle h(::socket(a->ai_family, a->ai_socktype, a->ai_protocol));
        if (h.s == kNone) { error = last_error(); continue; }
        const int on = 1;
        const auto* value = reinterpret_cast<const char*>(&on);
#ifdef _WIN32
        setsockopt(h.s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, value, sizeof(on));  // nobody else on our port
#else
        setsockopt(h.s, SOL_SOCKET, SO_REUSEADDR, value, sizeof(on));  // restart without waiting
#endif
        if (a->ai_family == AF_INET6) setsockopt(h.s, IPPROTO_IPV6, IPV6_V6ONLY, value, sizeof(on));
        if (::bind(h.s, a->ai_addr, static_cast<socklen_t>(a->ai_addrlen)) != 0 || ::listen(h.s, 100) != 0 || !set_nonblocking(h.s)) {
            error = last_error();
            continue;
        }
        sockaddr_storage bound{};
        socklen_t size = sizeof(bound);
        getsockname(h.s, reinterpret_cast<sockaddr*>(&bound), &size);
        where += (where.empty() ? "" : ", ") + address(reinterpret_cast<sockaddr*>(&bound), size);
        out.push_back(std::move(h));
    }
    if (out.empty()) throw std::runtime_error("écoute impossible sur " + host + ":" + std::to_string(port) + " : " + error);
    log(Level::info, "iraklia", "écoute sur [" + where + "]");
    return out;
}

class Loop {
public:
    Loop(Hub& hub, std::vector<Handle> listeners) : hub_(hub), listeners_(std::move(listeners)) {}

    void run(const std::atomic<bool>& stop) {
        while (!stop) turn(250);
        for (auto& c : connections_)
            if (c->open && !c->closing) finish(*c, 1001);
        for (const auto end = Clock::now() + seconds(1); Clock::now() < end && !connections_.empty();) turn(50);
    }

private:
    void turn(int ms) {
        std::vector<pollfd> fds;
        const bool accepting = connections_.size() < kMaxConnections;
        if (accepting)
            for (const auto& l : listeners_) fds.push_back({l.s, POLLIN, 0});
        const auto first = fds.size(), count = connections_.size();
        for (const auto& c : connections_) {
            short events = 0;
            if (c->waiting() < kPauseReading && !c->ready()) events |= POLLIN;
            if (c->ready()) ms = 0;
            if (c->waiting() > 0) events |= POLLOUT;
            fds.push_back({c->socket.s, events, 0});
        }
        if (fds.empty() || wait(fds, ms) < 0) return;
        for (std::size_t i = 0; i < count; ++i) {
            auto& c = *connections_[i];
            const auto got = fds[first + i].revents;
            if (got & POLLNVAL) c.dead = true;
            else if (c.ready()) read_messages(c);  // before anything else, even if the client is gone
            else if (got & (POLLIN | POLLHUP | POLLERR)) receive(c);
        }
        for (std::size_t i = 0; i < first; ++i)
            if (fds[i].revents) accept_all(listeners_[i].s);
        const auto now = Clock::now();
        for (auto& c : connections_) check_time(*c, now);
        for (auto& c : connections_) flush(*c);
        drop_dead();
    }

    void accept_all(Socket listener) {
        while (connections_.size() < kMaxConnections) {
            Handle h(::accept(listener, nullptr, nullptr));
            if (h.s == kNone) return;
            const int on = 1;
            setsockopt(h.s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&on), sizeof(on));
            if (set_nonblocking(h.s)) connections_.push_back(std::make_unique<Connection>(++last_id_, std::move(h)));
        }
    }

    void receive(Connection& c) {
        char buffer[65536];
        const auto n = ::recv(c.socket.s, buffer, sizeof(buffer), 0);
        if (n < 0 && would_block()) return;
        if (n <= 0) { c.dead = true; return; }
        c.heard = Clock::now();
        if (c.closing) {  // only its answer to our close still matters
            c.reader.feed({buffer, static_cast<std::size_t>(n)});
            for (;;) {
                const auto e = c.reader.next();
                if (e.kind == ws::Reader::Event::none) return;
                if (e.kind == ws::Reader::Event::close || e.kind == ws::Reader::Event::error) { c.dead = c.waiting() == 0; return; }
            }
        }
        std::string_view bytes(buffer, static_cast<std::size_t>(n));
        std::string rest;
        if (!c.open) {
            c.request += bytes;
            const auto h = ws::handshake(c.request);
            if (!h) return;
            c.out += h->answer;
            if (!h->accepted) { c.closing = true; c.since = Clock::now(); return; }
            c.open = true;
            rest = c.request.substr(h->used);
            c.request.clear();
            bytes = rest;
        }
        c.reader.feed(bytes);
        read_messages(c);
    }

    void read_messages(Connection& c) {
        c.unread = true;
        const auto end = Clock::now() + kTurnShare;
        do {
            const auto e = c.reader.next();
            using E = ws::Reader::Event;
            switch (e.kind) {
                case E::none: c.unread = false; return;
                case E::pong: break;
                case E::ping: c.out += ws::frame(ws::Op::pong, e.data); break;
                case E::close: case E::error: finish(c, e.code); return;
                case E::text:
                    c.out += ws::frame(ws::Op::binary, encode(CodedError("binaire attendu", "protocol.binary_expected").to_message()));
                    break;
                case E::binary:
                    try {
                        deliver(hub_.receive(c.id, e.data));
                    } catch (const std::exception& error) {  // a bug: this connection only
                        log(Level::error, "iraklia", std::string("erreur interne : ") + error.what());
                        finish(c, 1011);
                    }
            }
        } while (!c.closing && !c.dead && c.waiting() < kPauseReading && Clock::now() < end);
    }

    void deliver(const Replies& replies) {
        for (const auto& r : replies)
            for (auto& c : connections_)
                if (c->id == r.conn && !c->closing && !c->dead) {
                    c->out += ws::frame(ws::Op::binary, r.data);
                    if (c->waiting() > kMaxWaiting) c->dead = true;
                }
    }

    void finish(Connection& c, std::uint16_t code) {
        c.out += ws::close_frame(code);
        c.closing = true;
        c.since = Clock::now();
    }

    void check_time(Connection& c, Clock::time_point now) {
        if (c.closing) { if (now - c.since > kCloseTime) c.dead = true; return; }
        if (!c.open) { if (now - c.since > kHandshakeTime) c.dead = true; return; }
        if (c.pinged > c.heard) {
            if (now - c.pinged > kPongTime) finish(c, 1011);
        } else if (now - std::max(c.heard, c.pinged) > kPingEvery) {
            c.out += ws::frame(ws::Op::ping, "iraklia");
            c.pinged = now;
        }
    }

    void flush(Connection& c) {
        while (!c.dead && c.waiting() > 0) {
            const auto n = ::send(c.socket.s, c.out.data() + c.sent, static_cast<int>(std::min<std::size_t>(c.waiting(), 1u << 20)), kSendFlags);
            if (n < 0 && would_block()) return;
            if (n <= 0) { c.dead = true; return; }
            c.sent += static_cast<std::size_t>(n);
            if (c.sent > (1u << 20)) { c.out.erase(0, c.sent); c.sent = 0; }
        }
        if (c.waiting() > 0) return;
        c.out.clear();
        c.sent = 0;
        if (c.closing && !c.half_closed) {  // the client closes its side once it has read everything
#ifdef _WIN32
            ::shutdown(c.socket.s, SD_SEND);
#else
            ::shutdown(c.socket.s, SHUT_WR);
#endif
            c.half_closed = true;
        }
    }

    void drop_dead() {
        for (std::size_t i = 0; i < connections_.size();) {
            if (!connections_[i]->dead) { ++i; continue; }
            const auto gone = std::move(connections_[i]);
            connections_.erase(connections_.begin() + static_cast<std::ptrdiff_t>(i));
            try {
                deliver(hub_.disconnect(gone->id));  // sent at the next turn
            } catch (const std::exception& error) {
                log(Level::error, "iraklia", std::string("erreur interne : ") + error.what());
            }
            i = 0;  // a slow client may have been dropped by this
        }
    }

    Hub& hub_;
    std::vector<Handle> listeners_;
    std::vector<std::unique_ptr<Connection>> connections_;
    ConnId last_id_ = 0;
};

}  // namespace

void serve(Hub& hub, const std::string& host, int port, const std::atomic<bool>& stop) {
    [[maybe_unused]] const Startup startup;
    Loop(hub, listen_on(host, port)).run(stop);
}

}  // namespace iraklia::server
