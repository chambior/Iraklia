// Protocole Iraklia (miroir de server/src/iraklia/protocol.py, voir docs/protocol.md).
#pragma once
#include <nlohmann/json.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace iraklia::protocol {

inline constexpr int kVersion = 1;

struct Ping { std::int64_t seq; };
struct Pong { std::int64_t seq; };
struct Error { std::string reason; };
using Message = std::variant<Ping, Pong, Error>;

inline std::vector<std::uint8_t> encode(const Message& msg) {
    nlohmann::json j{{"v", kVersion}};
    std::visit(
        [&](const auto& m) {
            using T = std::decay_t<decltype(m)>;
            if constexpr (std::is_same_v<T, Ping>) { j["type"] = "ping"; j["seq"] = m.seq; }
            else if constexpr (std::is_same_v<T, Pong>) { j["type"] = "pong"; j["seq"] = m.seq; }
            else { j["type"] = "error"; j["reason"] = m.reason; }
        },
        msg);
    return nlohmann::json::to_msgpack(j);
}

// Retourne nullopt si le message est mal formé (jamais d'exception vers l'appelant).
inline std::optional<Message> decode(const std::uint8_t* data, std::size_t size) {
    try {
        const auto j = nlohmann::json::from_msgpack(data, data + size);
        if (!j.is_object() || j.value("v", -1) != kVersion) return std::nullopt;
        const auto type = j.value("type", std::string{});
        if (type == "ping") return Ping{j.at("seq").get<std::int64_t>()};
        if (type == "pong") return Pong{j.at("seq").get<std::int64_t>()};
        if (type == "error") return Error{j.value("reason", std::string{})};
    } catch (const nlohmann::json::exception&) {
    }
    return std::nullopt;
}

}  // namespace iraklia::protocol
