// Connexion WebSocket au serveur. Les callbacks arrivent sur un thread réseau :
// les messages sont mis en file et récupérés par poll() depuis le thread principal.
#pragma once
#include "protocol.hpp"

#include <ixwebsocket/IXWebSocket.h>

#include <deque>
#include <mutex>
#include <string>

namespace iraklia {

class Net {
public:
    Net();
    ~Net();
    Net(const Net&) = delete;
    Net& operator=(const Net&) = delete;

    void connect(const std::string& url);
    void send(const protocol::Message& msg);
    bool connected() const { return connected_; }

    // Vide la file ; chaque entrée est un message décodé ou un évènement texte.
    struct Event { std::string text; std::optional<protocol::Message> msg; };
    std::deque<Event> poll();

private:
    void push(Event e);
    ix::WebSocket ws_;
    std::mutex mutex_;
    std::deque<Event> inbox_;
    std::atomic<bool> connected_{false};
};

}  // namespace iraklia
