// WebSocket (RFC 6455), the server's side, without any I/O: bytes in, messages and bytes out.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace iraklia::server::ws {

inline constexpr std::size_t kMaxMessage = 1u << 20;  // as the Python server (websockets)
inline constexpr std::size_t kMaxRequest = 16u << 10;

struct Handshake {
    bool accepted = false;
    std::string answer;    // to send, then close if refused
    std::size_t used = 0;  // bytes of the request
};
/// nullopt: the request is not complete yet.
std::optional<Handshake> handshake(std::string_view in);

enum class Op : std::uint8_t { more = 0, text = 1, binary = 2, close = 8, ping = 9, pong = 10 };
std::string frame(Op op, std::string_view payload);
std::string close_frame(std::uint16_t code);

/// Reads the frames of one client.
class Reader {
public:
    struct Event {
        enum Kind { none, text, binary, ping, pong, close, error } kind = none;
        std::string data;         // message, or ping content
        std::uint16_t code = 0;  // close, error: code to answer
    };
    void feed(std::string_view bytes) { in_ += bytes; }
    /// The next complete message; `none`: more bytes needed. After `close` or `error`, stop reading.
    Event next();

private:
    std::string in_, message_;
    std::size_t at_ = 0;
    std::optional<Op> open_;  // fragmented message in progress
};

std::string sha1(std::string_view data);
std::string base64(std::string_view data);

}  // namespace iraklia::server::ws
