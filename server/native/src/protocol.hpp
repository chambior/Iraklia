// Client/server protocol: versioned MessagePack envelopes (docs/protocol.md), the server's side.
#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>

#include <nlohmann/json.hpp>

namespace iraklia::server {

using nlohmann::json;

/// An error reported to a client: the French text (`reason`), its stable code and its values (`args`).
struct CodedError : std::runtime_error {
    explicit CodedError(const std::string& reason, std::string code_ = {}, json args_ = json::object())
        : std::runtime_error(reason), code(std::move(code_)), args(std::move(args_)) {}
    std::string code;
    json args;
    [[nodiscard]] json to_message() const;
};
/// Malformed message or unsupported version.
struct ProtocolError : CodedError { using CodedError::CodedError; };

struct Ping { json seq; };
struct GetBoard { json players; };
struct Join {
    std::string room, name;
    json players;
    std::optional<std::string> token;
    std::optional<json> rules;
};
struct Action { json action; };
struct Undo { bool all = false; };
struct SetColor { std::string color, backdrop; };
struct GetState {};
struct Unexpected {};  // a message that only the server sends
using Message = std::variant<Ping, GetBoard, Join, Action, Undo, SetColor, GetState, Unexpected>;

/// Reads a client's message; throws ProtocolError.
Message decode(std::string_view raw);
/// `body`: `{"type": ..., fields}`.
std::string encode(json body);

}  // namespace iraklia::server
