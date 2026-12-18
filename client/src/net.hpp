// Connexion WebSocket au serveur. Les callbacks arrivent sur un thread réseau :
// les messages sont mis en file et récupérés par poll() depuis le thread principal.
#pragma once
#include "protocol.hpp"

#ifdef __EMSCRIPTEN__
#include <cstdint>
#else
#include <ixwebsocket/IXWebSocket.h>
#endif

#include <atomic>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace iraklia {

class Net {
public:
    Net();
    ~Net();
    Net(const Net&) = delete;
    Net& operator=(const Net&) = delete;

    // `address` : l'hôte tapé par le joueur (server_url.hpp) ; on essaie wss:// puis ws://. Si aucun ne répond,
    // un seul message d'erreur, et plus de tentative tant que le joueur ne relance pas.
    void connect(const std::string& address);
    // Ferme la connexion sans en rouvrir (quitter la partie) ; aucune reconnexion automatique ne suit.
    void disconnect();
    void send(const protocol::Message& msg);
    bool connected() const { return connected_; }
    // Adresse (sans protocole) de la connexion en cours ou en attente : le jeton de place n'est envoyé qu'au
    // serveur qui l'a donné (main.cpp), quel que soit le texte du champ « Serveur ».
    const std::string& url() const { return url_; }

    // Vide la file ; chaque entrée est un message décodé ou un évènement texte.
    struct Event { std::string text; std::optional<protocol::Message> msg; };
    std::deque<Event> poll();

#ifdef __EMSCRIPTEN__
    // Navigateur (client/web/net_web.cpp) : événements du WebSocket du navigateur.
    enum class WebEvent { Open, Close, Error, Message };
    void on_web_event(WebEvent kind, const std::uint8_t* data, std::size_t size);
#endif

private:
    void push(Event e);
    void start_attempt();  // ouvre candidates_[attempt_]
    std::vector<std::string> candidates_;  // wss://, puis ws://
    std::size_t attempt_ = 0;
    std::atomic<bool> opened_{false};      // la connexion a abouti une fois : les erreurs suivantes se disent
    std::atomic<int> failed_{-1};          // tentative qui a échoué avant d'aboutir (traitée par poll)
    std::string last_reason_;
#ifdef __EMSCRIPTEN__
    int ws_ = 0;  // EMSCRIPTEN_WEBSOCKET_T
#else
    ix::WebSocket ws_;
#endif
    std::mutex mutex_;
    std::deque<Event> inbox_;
    std::atomic<bool> connected_{false};
    std::string url_;
};

}  // namespace iraklia
