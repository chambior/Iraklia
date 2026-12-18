#include "net.hpp"

#include <ixwebsocket/IXNetSystem.h>

namespace iraklia {

Net::Net() { ix::initNetSystem(); }

Net::~Net() {
    ws_.stop();
    ix::uninitNetSystem();
}

void Net::connect(const std::string& url) {
    // Une seule connexion à la fois : la précédente (même en pleine poignée de main) est arrêtée
    // avant d'en ouvrir une autre, sinon elle pourrait aboutir et recevoir ce qu'on enverra.
    ws_.stop();
    connected_ = false;
    url_ = url;
    ws_.setUrl(url);
    // Première connexion : une seule tentative (serveur absent ou adresse fausse : on le dit une
    // fois, le joueur réessaie lui-même). La reconnexion automatique ne vaut qu'une fois connecté.
    ws_.disableAutomaticReconnection();
    ws_.setOnMessageCallback([this](const ix::WebSocketMessagePtr& m) {
        using T = ix::WebSocketMessageType;
        switch (m->type) {
            case T::Open:
                ws_.enableAutomaticReconnection();
                connected_ = true;
                push({"connecté", std::nullopt});
                break;
            case T::Close: connected_ = false; push({"déconnecté", std::nullopt}); break;
            case T::Error: push({"erreur réseau : " + m->errorInfo.reason, std::nullopt}); break;
            case T::Message: {
                auto msg = protocol::decode(reinterpret_cast<const std::uint8_t*>(m->str.data()),
                                            m->str.size());
                push({msg ? "message reçu" : "message invalide", msg});
                break;
            }
            default: break;
        }
    });
    ws_.start();
}

void Net::disconnect() {
    ws_.stop();
    connected_ = false;
    url_.clear();
    std::lock_guard lock(mutex_);  // ce qui restait (dont la fermeture) ne concerne plus la partie quittée
    inbox_.clear();
}

void Net::send(const protocol::Message& msg) {
    const auto bytes = protocol::encode(msg);
    ws_.sendBinary(std::string(bytes.begin(), bytes.end()));
}

void Net::push(Event e) {
    std::lock_guard lock(mutex_);
    inbox_.push_back(std::move(e));
}

std::deque<Net::Event> Net::poll() {
    std::lock_guard lock(mutex_);
    return std::exchange(inbox_, {});
}

}  // namespace iraklia
