#include "websocket.hpp"

#include <array>
#include <bit>
#include <utility>

namespace iraklia::server::ws {

std::string sha1(std::string_view data) {
    std::array<std::uint32_t, 5> h{0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    std::string m(data);
    m += '\x80';
    while (m.size() % 64 != 56) m += '\0';
    for (int i = 7; i >= 0; --i) m += static_cast<char>((static_cast<std::uint64_t>(data.size()) * 8 >> (8 * i)) & 0xFF);
    for (std::size_t block = 0; block < m.size(); block += 64) {
        std::array<std::uint32_t, 80> w{};
        for (std::size_t i = 0; i < 64; ++i) w[i / 4] = (w[i / 4] << 8) | static_cast<unsigned char>(m[block + i]);
        for (std::size_t i = 16; i < 80; ++i) w[i] = std::rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        auto [a, b, c, d, e] = h;
        for (std::size_t i = 0; i < 80; ++i) {
            const std::uint32_t f = i < 20 ? ((b & c) | (~b & d)) + 0x5A827999 : i < 40 ? (b ^ c ^ d) + 0x6ED9EBA1
                                  : i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8F1BBCDC : (b ^ c ^ d) + 0xCA62C1D6;
            const std::uint32_t t = std::rotl(a, 5) + f + e + w[i];
            e = d; d = c; c = std::rotl(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    std::string out;
    for (const auto v : h)
        for (int i = 3; i >= 0; --i) out += static_cast<char>((v >> (8 * i)) & 0xFF);
    return out;
}

std::string base64(std::string_view data) {
    constexpr std::string_view digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (std::size_t i = 0; i < data.size(); i += 3) {
        std::uint32_t v = 0;
        for (std::size_t k = 0; k < 3; ++k) v = (v << 8) | (i + k < data.size() ? static_cast<unsigned char>(data[i + k]) : 0u);
        for (std::size_t k = 0; k < 4; ++k) out += i + k <= data.size() ? digits[(v >> (18 - 6 * k)) & 63] : '=';
    }
    return out;
}

namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

Handshake refuse(const std::string& status, const std::string& extra, const std::string& text, std::size_t used) {
    return {false, "HTTP/1.1 " + status + "\r\n" + extra + "Connection: close\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Length: " +
                       std::to_string(text.size()) + "\r\n\r\n" + text, used};
}

}  // namespace

std::optional<Handshake> handshake(std::string_view in) {
    const auto end = in.find("\r\n\r\n");
    if (end == in.npos || end > kMaxRequest) {
        if (in.size() <= kMaxRequest) return std::nullopt;
        return refuse("431 Request Header Fields Too Large", "", "", in.size());
    }
    const auto used = end + 4;
    const auto head = in.substr(0, end);
    auto line_end = head.find("\r\n");
    const auto request = head.substr(0, line_end);
    if (!request.starts_with("GET ") || !request.ends_with(" HTTP/1.1")) return refuse("400 Bad Request", "", "Bad request.\n", used);
    std::string upgrade, connection, key, version;
    while (line_end != head.npos) {
        const auto start = line_end + 2;
        line_end = head.find("\r\n", start);
        const auto line = head.substr(start, line_end == head.npos ? head.npos : line_end - start);
        const auto colon = line.find(':');
        if (colon == line.npos) return refuse("400 Bad Request", "", "Bad request.\n", used);
        const auto name = lower(line.substr(0, colon));
        const auto value = trim(line.substr(colon + 1));
        if (name == "upgrade") upgrade += lower(value) + ",";
        else if (name == "connection") connection += lower(value) + ",";
        else if (name == "sec-websocket-key") key = value;
        else if (name == "sec-websocket-version") version = value;
    }
    if (upgrade.find("websocket") == upgrade.npos || connection.find("upgrade") == connection.npos)
        return refuse("426 Upgrade Required", "Upgrade: websocket\r\n", "Iraklia server: connect with the game (WebSocket).\n", used);
    if (version != "13") return refuse("426 Upgrade Required", "Upgrade: websocket\r\nSec-WebSocket-Version: 13\r\n", "", used);
    if (key.size() != 24) return refuse("400 Bad Request", "", "Bad request.\n", used);
    return Handshake{true, "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " +
                               base64(sha1(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11")) + "\r\n\r\n", used};
}

std::string frame(Op op, std::string_view payload) {
    std::string out(1, static_cast<char>(0x80 | static_cast<unsigned>(op)));
    const auto n = payload.size();
    const auto number = [&](int bytes) {
        for (int i = bytes - 1; i >= 0; --i) out += static_cast<char>((static_cast<std::uint64_t>(n) >> (8 * i)) & 0xFF);
    };
    if (n < 126) out += static_cast<char>(n);
    else if (n < 65536) { out += static_cast<char>(126); number(2); }
    else { out += static_cast<char>(127); number(8); }
    out += payload;
    return out;
}

std::string close_frame(std::uint16_t code) {
    const char bytes[2] = {static_cast<char>(code >> 8), static_cast<char>(code & 0xFF)};
    return frame(Op::close, {bytes, 2});
}

Reader::Event Reader::next() {
    const auto fail = [](std::uint16_t code) { return Event{Event::error, {}, code}; };
    for (;;) {
        if (at_ > 0 && (at_ == in_.size() || at_ > kMaxMessage)) { in_.erase(0, at_); at_ = 0; }
        const auto left = in_.size() - at_;
        const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(in_[at_ + i]); };
        if (left < 2) return {};
        const bool fin = byte(0) & 0x80;
        const auto op = static_cast<Op>(byte(0) & 0x0F);
        const bool control = byte(0) & 0x08;
        if ((byte(0) & 0x70) || !(byte(1) & 0x80)) return fail(1002);  // extension not agreed on, or not masked
        if (op > Op::pong || (op > Op::binary && op < Op::close)) return fail(1002);
        std::uint64_t size = byte(1) & 0x7F;
        if (control && (size > 125 || !fin)) return fail(1002);
        std::size_t head = 2;
        if (size >= 126) {
            const std::size_t bytes = size == 126 ? 2 : 8;
            if (left < 2 + bytes) return {};
            size = 0;
            for (std::size_t i = 0; i < bytes; ++i) size = (size << 8) | byte(2 + i);
            head += bytes;
        }
        if (size > kMaxMessage || (!control && message_.size() + size > kMaxMessage)) return fail(1009);
        if (left < head + 4 + size) return {};
        std::string data(in_, at_ + head + 4, static_cast<std::size_t>(size));
        for (std::size_t i = 0; i < data.size(); ++i) data[i] = static_cast<char>(static_cast<unsigned char>(data[i]) ^ byte(head + i % 4));
        at_ += head + 4 + static_cast<std::size_t>(size);

        if (op == Op::ping) return {Event::ping, std::move(data), 0};
        if (op == Op::pong) return {Event::pong, {}, 0};
        if (op == Op::close) {
            if (data.size() == 1) return fail(1002);
            const auto code = data.empty() ? 1000 : (static_cast<unsigned char>(data[0]) << 8) | static_cast<unsigned char>(data[1]);
            const bool valid = (code >= 1000 && code <= 1014 && code != 1004 && code != 1005 && code != 1006) || (code >= 3000 && code < 5000);
            return {Event::close, {}, static_cast<std::uint16_t>(valid ? code : 1002)};
        }
        if ((op == Op::more) != open_.has_value()) return fail(1002);
        if (op != Op::more) open_ = op;
        message_ += data;
        if (!fin) continue;
        const auto kind = *open_ == Op::text ? Event::text : Event::binary;
        open_.reset();
        return {kind, std::exchange(message_, {}), 0};
    }
}

}  // namespace iraklia::server::ws
