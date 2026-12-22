#include "hub.hpp"

#include <algorithm>

#include "log.hpp"
#include "text.hpp"

namespace iraklia::server {

namespace {

constexpr const char* kLog = "iraklia.hub";

/// A message for the server's log. Never the seat token: it would let a reader take the player's place.
std::string summary(const Message& msg) {
    struct {
        std::string operator()(const Ping&) const { return "Ping"; }
        std::string operator()(const GetBoard& m) const { return "GetBoard " + m.players.dump(); }
        std::string operator()(const Join& m) const {
            return "Join room=" + repr(m.room) + " name=" + repr(m.name) + " players=" + m.players.dump() + (m.token ? " token=***" : "");
        }
        std::string operator()(const Action& m) const { return "Action " + repr(m.action); }
        std::string operator()(const Undo& m) const { return m.all ? "Undo all" : "Undo"; }
        std::string operator()(const SetColor& m) const { return "SetColor " + repr(m.color) + " " + repr(m.backdrop); }
        std::string operator()(const GetState&) const { return "GetState"; }
        std::string operator()(const Unexpected&) const { return "?"; }
    } visitor;
    return shorten(std::visit(visitor, msg));
}

}  // namespace

Hub::Hub(Lobby lobby) : lobby_(std::move(lobby)) {
    lobby_.in_use = [this](const Room& room) { return std::ranges::any_of(sessions_, [&](const Session& s) { return s.room.get() == &room; }); };
}

Hub::Session* Hub::find(ConnId conn) {
    const auto it = std::ranges::find(sessions_, conn, &Session::conn);
    return it == sessions_.end() ? nullptr : &*it;
}

Hub::Session& Hub::session(ConnId conn) {
    if (auto* s = find(conn)) return *s;
    throw LobbyError("rejoignez d'abord un salon (join)", "lobby.join_first");
}

json Hub::lobby_message(const Room& room) const {
    json online = json::array();
    for (int seat = 1; seat <= room.players(); ++seat)
        online.push_back(std::ranges::any_of(sessions_, [&](const Session& s) { return s.room.get() == &room && s.seat == seat; }));
    return {{"type", "lobby"}, {"room", room.id()}, {"seats", room.names()}, {"started", room.started()},
            {"rules", room.rules()}, {"online", online}, {"colors", room.colors()}};
}

json Hub::update(const Room& room, int seat, const json& events) const {
    return {{"type", "update"}, {"events", events}, {"state", room.view(seat)}};
}

void Hub::to_members(Replies& out, const Room& room, const json& body, const ConnId* except) const {
    const auto data = encode(body);
    for (const auto& s : sessions_)
        if (s.room.get() == &room && !(except && s.conn == *except)) out.push_back({s.conn, data});
}

void Hub::broadcast(Replies& out, const Room& room, const json& events) const {
    for (const auto& s : sessions_)
        if (s.room.get() == &room) out.push_back({s.conn, encode(update(room, s.seat, events))});
}

Replies Hub::disconnect(ConnId conn) {
    const auto* s = find(conn);
    if (!s) return {};
    const auto left = *s;
    std::erase_if(sessions_, [&](const Session& x) { return x.conn == conn; });
    left.room->note("disconnect", {{"seat", left.seat}});
    Replies out;
    to_members(out, *left.room, lobby_message(*left.room));
    return out;
}

Replies Hub::receive(ConnId conn, std::string_view raw) {
    Message msg;
    try {
        msg = decode(raw);
    } catch (const ProtocolError& e) {
        log(Level::warning, "iraklia", std::string("message invalide : ") + e.what());
        if (auto* s = find(conn))
            s->room->note("invalid", {{"seat", s->seat}, {"reason", e.what()}, {"size", raw.size()}, {"head", hex(raw.substr(0, 200))}});
        return {{conn, encode(e.to_message())}};
    }
    try {
        return handle(conn, msg);
    } catch (const CodedError& e) {
        const auto* s = find(conn);
        const auto who = s ? "joueur " + std::to_string(s->seat) + " (" + s->room->id() + ")" : std::string("hors salon");
        log(Level::warning, kLog, "refus pour " + who + " : " + e.what() + " | message : " + summary(msg));
        return {{conn, encode(e.to_message())}};
    }
}

Replies Hub::handle(ConnId conn, const Message& msg) {
    Replies out;
    if (const auto* m = std::get_if<Ping>(&msg)) return {{conn, encode({{"type", "pong"}, {"seq", m->seq}})}};
    if (const auto* m = std::get_if<GetBoard>(&msg)) return {{conn, encode({{"type", "board"}, {"board", load_map(m->players)}})}};
    if (const auto* m = std::get_if<Join>(&msg)) return join(conn, *m);
    if (const auto* m = std::get_if<Action>(&msg)) {
        const auto s = session(conn);
        log(Level::info, kLog, "action du joueur " + std::to_string(s.seat) + " (" + s.room->id() + ") : " + summary(msg));
        broadcast(out, *s.room, s.room->act(s.seat, m->action));
        return out;
    }
    if (const auto* m = std::get_if<Undo>(&msg)) {
        const auto s = session(conn);
        log(Level::info, kLog, "annulation du joueur " + std::to_string(s.seat) + " (" + s.room->id() + ")" + (m->all ? " : tout le tour" : ""));
        broadcast(out, *s.room, s.room->undo(s.seat, m->all));
        return out;
    }
    if (const auto* m = std::get_if<SetColor>(&msg)) {
        const auto s = session(conn);
        s.room->set_color(s.seat, m->color, m->backdrop);
        to_members(out, *s.room, lobby_message(*s.room));
        return out;
    }
    if (std::get_if<GetState>(&msg)) {
        const auto s = session(conn);
        if (!s.room->started()) throw LobbyError("la partie n'a pas commencé", "lobby.not_started");
        return {{conn, encode(update(*s.room, s.seat, json::array()))}};
    }
    throw CodedError("message inattendu côté serveur", "protocol.unexpected_message");
}

Replies Hub::join(ConnId conn, const Join& msg) {
    if (find(conn)) throw LobbyError("déjà dans un salon", "lobby.already_joined");
    const auto room = lobby_.room(msg.room, msg.players, msg.rules);
    const auto [seat, token] = room->join(msg.name, msg.token);
    std::erase_if(sessions_, [&, seat = seat](const Session& s) { return s.room == room && s.seat == seat; });  // one connection per seat: the most recent
    sessions_.push_back({conn, room, seat});
    room->note("connect", {{"seat", seat}, {"reconnect", msg.token.has_value()}});
    Replies out{{conn, encode({{"type", "joined"}, {"room", room->id()}, {"seat", seat}, {"token", token}, {"seats", room->names()},
                               {"started", room->started()}, {"rules", room->rules()}})}};
    if (msg.token && room->started()) {
        out.push_back({conn, encode(update(*room, seat, json::array()))});
        to_members(out, *room, lobby_message(*room));  // the returning player included
        return out;
    }
    json events = json::array();
    if (room->full() && !room->started()) events = room->start();
    const auto lobby = lobby_message(*room);
    to_members(out, *room, lobby, &conn);
    out.push_back({conn, encode(lobby)});
    if (room->started()) broadcast(out, *room, events);
    return out;
}

}  // namespace iraklia::server
