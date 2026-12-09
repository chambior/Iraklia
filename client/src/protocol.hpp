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
struct GetBoard { std::int64_t players; };
struct BoardMsg { nlohmann::json board; };
using Message = std::variant<Ping, Pong, Error, GetBoard, BoardMsg>;

inline std::vector<std::uint8_t> encode(const Message& msg) {
    nlohmann::json j{{"v", kVersion}};
    std::visit(
        [&](const auto& m) {
            using T = std::decay_t<decltype(m)>;
            if constexpr (std::is_same_v<T, Ping>) { j["type"] = "ping"; j["seq"] = m.seq; }
            else if constexpr (std::is_same_v<T, Pong>) { j["type"] = "pong"; j["seq"] = m.seq; }
            else if constexpr (std::is_same_v<T, Error>) { j["type"] = "error"; j["reason"] = m.reason; }
            else if constexpr (std::is_same_v<T, GetBoard>) { j["type"] = "get_board"; j["players"] = m.players; }
            else { j["type"] = "board"; j["board"] = m.board; }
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
        if (type == "get_board") return GetBoard{j.at("players").get<std::int64_t>()};
        if (type == "board" && j.at("board").is_object()) return BoardMsg{j.at("board")};
    } catch (const nlohmann::json::exception&) {
    }
    return std::nullopt;
}

}  // namespace iraklia::protocol
