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
// Salon et partie : voir docs/protocol.md (section « Salon et partie »).
struct Join {
    std::string room;
    std::string name;
    std::int64_t players = 5;
    std::optional<std::string> token;  // reprise de place après déconnexion
    std::optional<nlohmann::json> rules;  // règles de la partie, lues seulement à la création du salon
};
using Seats = std::vector<std::optional<std::string>>;  // nil = place libre
// rules : règles complètes du salon (objet vide pour un serveur d'avant la 1.0.3).
struct Joined {
    std::string room; std::int64_t seat; std::string token; Seats seats; bool started;
    nlohmann::json rules = nlohmann::json::object();
};
// online : qui est connecté, par siège (serveur 1.0.5 ; vide avant : inconnu).
// colors : couleur choisie par siège (1.0.9) : « #rrggbb » et fond des pions (« dark » ou « light ») ; nullopt :
// celle du siège. Vide : serveur plus ancien.
struct SeatColor { std::string color, backdrop; };
struct Lobby {
    std::string room; Seats seats; bool started; nlohmann::json rules = nlohmann::json::object(); std::vector<bool> online;
    std::vector<std::optional<SeatColor>> colors;
};
// Client -> serveur (1.0.9) : sa couleur (vide : celle du siège) et le fond de ses pions.
struct SetColor { std::string color; std::string backdrop = "dark"; };
struct ActionMsg { nlohmann::json action; };  // {"_": "NomDeClasse", ...}
struct GetState {};
// Annulation du tour (docs/annulation.md) : son dernier coup du dieu en cours, ou tous (all).
struct Undo { bool all = false; };
struct Update { std::vector<nlohmann::json> events; nlohmann::json state; };
using Message = std::variant<Ping, Pong, Error, GetBoard, BoardMsg, Join, Joined, Lobby, ActionMsg,
                             GetState, Undo, Update, SetColor>;

inline nlohmann::json seats_json(const Seats& seats) {
    auto out = nlohmann::json::array();
    for (const auto& s : seats) out.push_back(s ? nlohmann::json(*s) : nlohmann::json(nullptr));
    return out;
}

inline std::vector<std::uint8_t> encode(const Message& msg) {
    nlohmann::json j{{"v", kVersion}};
    std::visit(
        [&](const auto& m) {
            using T = std::decay_t<decltype(m)>;
            if constexpr (std::is_same_v<T, Ping>) { j["type"] = "ping"; j["seq"] = m.seq; }
            else if constexpr (std::is_same_v<T, Pong>) { j["type"] = "pong"; j["seq"] = m.seq; }
            else if constexpr (std::is_same_v<T, Error>) { j["type"] = "error"; j["reason"] = m.reason; }
            else if constexpr (std::is_same_v<T, GetBoard>) { j["type"] = "get_board"; j["players"] = m.players; }
            else if constexpr (std::is_same_v<T, BoardMsg>) { j["type"] = "board"; j["board"] = m.board; }
            else if constexpr (std::is_same_v<T, Join>) {
                j["type"] = "join"; j["room"] = m.room; j["name"] = m.name; j["players"] = m.players;
                if (m.token) j["token"] = *m.token;
                if (m.rules) j["rules"] = *m.rules;
            }
            else if constexpr (std::is_same_v<T, Joined>) {
                j["type"] = "joined"; j["room"] = m.room; j["seat"] = m.seat; j["token"] = m.token;
                j["seats"] = seats_json(m.seats); j["started"] = m.started; j["rules"] = m.rules;
            }
            else if constexpr (std::is_same_v<T, Lobby>) {
                j["type"] = "lobby"; j["room"] = m.room; j["seats"] = seats_json(m.seats);
                j["started"] = m.started; j["rules"] = m.rules;
                if (!m.online.empty()) j["online"] = m.online;
                if (!m.colors.empty()) {
                    auto a = nlohmann::json::array();
                    for (const auto& c : m.colors) a.push_back(c ? nlohmann::json::array({c->color, c->backdrop}) : nlohmann::json(nullptr));
                    j["colors"] = a;
                }
            }
            else if constexpr (std::is_same_v<T, SetColor>) { j["type"] = "set_color"; j["color"] = m.color; j["backdrop"] = m.backdrop; }
            else if constexpr (std::is_same_v<T, ActionMsg>) { j["type"] = "action"; j["action"] = m.action; }
            else if constexpr (std::is_same_v<T, GetState>) { j["type"] = "get_state"; }
            else if constexpr (std::is_same_v<T, Undo>) { j["type"] = "undo"; j["all"] = m.all; }
            else {
                j["type"] = "update"; j["events"] = m.events; j["state"] = m.state;
            }
        },
        msg);
    return nlohmann::json::to_msgpack(j);
}

inline Seats parse_seats(const nlohmann::json& a) {
    Seats seats;
    for (const auto& s : a) {
        if (s.is_null()) seats.emplace_back(std::nullopt);
        else seats.emplace_back(s.get<std::string>());
    }
    return seats;
}

/// Règles d'un message joined ou lobby : objet vide si absentes (serveur d'avant la 1.0.3).
inline nlohmann::json rules_of(const nlohmann::json& j) {
    const auto r = j.find("rules");
    return r != j.end() && r->is_object() ? *r : nlohmann::json::object();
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
        if (type == "join") {
            Join m{j.at("room").get<std::string>(), j.value("name", std::string{}),
                   j.value("players", std::int64_t{5}), std::nullopt, std::nullopt};
            if (j.contains("token")) m.token = j.at("token").get<std::string>();
            if (j.contains("rules") && j.at("rules").is_object()) m.rules = j.at("rules");
            return m;
        }
        if (type == "joined" && j.at("seats").is_array())
            return Joined{j.at("room").get<std::string>(), j.at("seat").get<std::int64_t>(),
                          j.at("token").get<std::string>(), parse_seats(j.at("seats")),
                          j.at("started").get<bool>(), rules_of(j)};
        if (type == "lobby" && j.at("seats").is_array()) {
            Lobby l{j.at("room").get<std::string>(), parse_seats(j.at("seats")), j.at("started").get<bool>(), rules_of(j), {}};
            if (j.contains("online")) l.online = j.at("online").get<std::vector<bool>>();  // non booléen : rejeté
            if (j.contains("colors"))
                for (const auto& c : j.at("colors")) {
                    if (c.is_null()) l.colors.emplace_back(std::nullopt);
                    else l.colors.emplace_back(SeatColor{c.at(0).get<std::string>(), c.at(1).get<std::string>()});
                }
            return l;
        }
        if (type == "action" && j.at("action").is_object()) return ActionMsg{j.at("action")};
        if (type == "get_state") return GetState{};
        if (type == "undo") return Undo{j.value("all", false)};
        if (type == "set_color") return SetColor{j.at("color").get<std::string>(), j.value("backdrop", std::string("dark"))};
        if (type == "update" && j.at("events").is_array() && j.at("state").is_object())
            return Update{j.at("events").get<std::vector<nlohmann::json>>(), j.at("state")};
    } catch (const nlohmann::json::exception&) {
    }
    return std::nullopt;
}

}  // namespace iraklia::protocol
