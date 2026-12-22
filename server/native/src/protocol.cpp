#include "protocol.hpp"

#include <cstdint>
#include <vector>

#include "text.hpp"

namespace iraklia::server {

namespace {

constexpr int kVersion = 1;
constexpr std::size_t kMaxDepth = 64;  // our messages stay under ten levels

/// Checks a whole MessagePack value without recursion, before the parser (which is recursive) reads it:
/// complete, texts in UTF-8, not too deep.
bool well_formed(std::string_view s) {
    std::vector<std::uint64_t> left{1};  // values still to read, per level
    std::size_t i = 0;
    const auto number = [&](std::size_t bytes, std::uint64_t& out) {
        if (s.size() - i < bytes) return false;
        out = 0;
        while (bytes-- > 0) out = (out << 8) | static_cast<unsigned char>(s[i++]);
        return true;
    };
    while (!left.empty()) {
        if (left.back() == 0) { left.pop_back(); continue; }
        --left.back();
        if (i >= s.size()) return false;
        const auto c = static_cast<unsigned char>(s[i++]);
        std::uint64_t n = 0;
        enum { scalar, text, array, map } kind = scalar;
        if (c <= 0x7F || c >= 0xE0 || c == 0xC0 || c == 0xC2 || c == 0xC3) continue;
        if (c <= 0x8F) { kind = map; n = c & 0x0F; }
        else if (c <= 0x9F) { kind = array; n = c & 0x0F; }
        else if (c <= 0xBF) { kind = text; n = c & 0x1F; }
        else if (c >= 0xC4 && c <= 0xC6) { if (!number(std::size_t{1} << (c - 0xC4), n)) return false; }
        else if (c >= 0xC7 && c <= 0xC9) { if (!number(std::size_t{1} << (c - 0xC7), n)) return false; ++n; }
        else if (c == 0xCA) n = 4;
        else if (c == 0xCB) n = 8;
        else if (c >= 0xCC && c <= 0xCF) n = std::uint64_t{1} << (c - 0xCC);
        else if (c >= 0xD0 && c <= 0xD3) n = std::uint64_t{1} << (c - 0xD0);
        else if (c >= 0xD4 && c <= 0xD8) n = (std::uint64_t{1} << (c - 0xD4)) + 1;
        else if (c >= 0xD9 && c <= 0xDB) { kind = text; if (!number(std::size_t{1} << (c - 0xD9), n)) return false; }
        else if (c == 0xDC || c == 0xDD) { kind = array; if (!number(c == 0xDC ? 2 : 4, n)) return false; }
        else if (c == 0xDE || c == 0xDF) { kind = map; if (!number(c == 0xDE ? 2 : 4, n)) return false; }
        else return false;  // 0xC1: never used
        if (kind == array || kind == map) {
            if (left.size() > kMaxDepth) return false;
            left.push_back(kind == map ? n * 2 : n);
            continue;
        }
        if (n > s.size() - i) return false;
        if (kind == text && !valid_utf8(s.substr(i, static_cast<std::size_t>(n)))) return false;
        i += static_cast<std::size_t>(n);
    }
    return i == s.size();
}

const json& field(const json& data, const char* key) {
    static const json none;
    const auto it = data.find(key);
    return it == data.end() ? none : *it;
}

json integer(const json& data, const char* key) {
    const auto& v = field(data, key);
    if (!v.is_number_integer()) throw ProtocolError(std::string("champ '") + key + "' entier attendu", "protocol.expected_int", {{"field", key}});
    return v;
}

std::string text(const json& v, const char* key) {
    if (!v.is_string()) throw ProtocolError(std::string("champ '") + key + "' chaîne attendue", "protocol.expected_string", {{"field", key}});
    return v.get<std::string>();
}

json object(const json& data, const char* key) {
    const auto& v = field(data, key);
    if (!v.is_object()) throw ProtocolError(std::string("champ '") + key + "' map attendue", "protocol.expected_map", {{"field", key}});
    return v;
}

}  // namespace

json CodedError::to_message() const {
    json out{{"type", "error"}, {"reason", what()}};
    if (!code.empty()) out["code"] = code;
    if (!args.empty()) out["args"] = args;
    return out;
}

Message decode(std::string_view raw) {
    json data;
    if (well_formed(raw)) data = json::from_msgpack(raw.begin(), raw.end(), true, /*allow_exceptions=*/false);
    else data = json(json::value_t::discarded);
    if (data.is_discarded()) throw ProtocolError("MessagePack invalide", "protocol.invalid_msgpack");
    if (!data.is_object()) throw ProtocolError("map attendue", "protocol.not_a_map");
    if (const auto& v = field(data, "v"); v != json(kVersion)) {
        const auto version = repr(v);
        throw ProtocolError("version non supportée : " + version, "protocol.unsupported_version", {{"version", version}});
    }
    const auto& type = field(data, "type");
    if (type == "ping") return Ping{integer(data, "seq")};
    if (type == "get_board") return GetBoard{integer(data, "players")};
    if (type == "join") {
        const auto& token = field(data, "token");
        if (!token.is_null()) text(token, "token");
        Join m;
        m.players = data.contains("players") ? integer(data, "players") : json(5);
        m.room = text(field(data, "room"), "room");
        if (data.contains("name")) m.name = text(data["name"], "name");
        if (!token.is_null()) m.token = token.get<std::string>();
        if (data.contains("rules")) m.rules = object(data, "rules");
        return m;
    }
    if (type == "set_color") return SetColor{text(field(data, "color"), "color"), data.contains("backdrop") ? text(data["backdrop"], "backdrop") : "dark"};
    if (type == "action") return Action{object(data, "action")};
    if (type == "undo") {
        if (!data.contains("all")) return Undo{};
        if (!data["all"].is_boolean()) throw ProtocolError("champ 'all' booléen attendu", "protocol.expected_bool", {{"field", "all"}});
        return Undo{data["all"].get<bool>()};
    }
    if (type == "get_state") return GetState{};
    for (const char* ours : {"pong", "error", "board", "joined", "lobby", "update"})
        if (type == ours) return Unexpected{};
    throw ProtocolError("type inconnu : " + repr(type), "protocol.unknown_type", {{"type", repr(type)}});
}

std::string encode(json body) {
    body["v"] = kVersion;
    std::string out;
    json::to_msgpack(body, nlohmann::detail::output_adapter<char>(out));
    return out;
}

}  // namespace iraklia::server
