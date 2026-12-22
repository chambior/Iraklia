// Ties connections to lobbies. Pure: takes a message, returns the messages to send (see net.hpp for the network).
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "lobby.hpp"
#include "protocol.hpp"

namespace iraklia::server {

using ConnId = std::uint64_t;

struct Outgoing {
    ConnId conn;
    std::string data;  // encoded message
};
using Replies = std::vector<Outgoing>;

class Hub {
public:
    explicit Hub(Lobby lobby);
    Hub(const Hub&) = delete;
    Hub& operator=(const Hub&) = delete;

    /// A binary message as received. Refusals are answered; only a bug throws.
    Replies receive(ConnId conn, std::string_view raw);
    /// The seat stays reserved; the others in the lobby see that the player left.
    Replies disconnect(ConnId conn);

private:
    struct Session {
        ConnId conn;
        std::shared_ptr<Room> room;
        int seat;
    };
    Session* find(ConnId conn);
    Session& session(ConnId conn);  // throws LobbyError: not in a lobby
    Replies handle(ConnId conn, const Message& msg);
    Replies join(ConnId conn, const Join& msg);
    json lobby_message(const Room& room) const;
    json update(const Room& room, int seat, const json& events) const;
    void to_members(Replies& out, const Room& room, const json& body, const ConnId* except = nullptr) const;
    void broadcast(Replies& out, const Room& room, const json& events) const;

    Lobby lobby_;
    std::vector<Session> sessions_;  // in order of arrival
};

}  // namespace iraklia::server
