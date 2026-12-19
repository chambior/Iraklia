#include "net.hpp"

#include <ixwebsocket/IXNetSystem.h>

#include "i18n.hpp"
#include "server_url.hpp"

namespace iraklia {

Net::Net() { ix::initNetSystem(); }

Net::~Net() {
    ws_.stop();
    ix::uninitNetSystem();
}

void Net::connect(const std::string& address) {
    url_ = server_address(address);
    candidates_ = server_url_candidates(url_);
    attempt_ = 0;
    last_reason_.clear();
    start_attempt();
}

void Net::start_attempt() {
    // One connection at a time: the previous one (even mid-handshake) is stopped
    // before opening another, otherwise it could connect and receive what we send.
    ws_.stop();
    connected_ = false;
    opened_ = false;
    failed_ = -1;
    if (attempt_ >= candidates_.size()) {
        push({i18n::tr("erreur réseau : adresse de serveur vide"), std::nullopt});
        return;
    }
    ws_.setUrl(candidates_[attempt_]);
    // No automatic reconnection before succeeding: wss:// then ws://, once each (poll).
    ws_.disableAutomaticReconnection();
    const int n = static_cast<int>(attempt_);
    ws_.setOnMessageCallback([this, n](const ix::WebSocketMessagePtr& m) {
        using T = ix::WebSocketMessageType;
        switch (m->type) {
            case T::Open:
                ws_.enableAutomaticReconnection();
                opened_ = true;
                connected_ = true;
                push({"connecté", std::nullopt});
                break;
            case T::Close:
                connected_ = false;
                if (opened_) push({"déconnecté", std::nullopt});
                else failed_ = n;
                break;
            case T::Error:
                if (opened_) push({i18n::trf("erreur réseau : {}", {m->errorInfo.reason}), std::nullopt});
                else {
                    std::lock_guard lock(mutex_);
                    last_reason_ = m->errorInfo.reason;
                    failed_ = n;
                }
                break;
            case T::Message: {
                auto msg = protocol::decode(reinterpret_cast<const std::uint8_t*>(m->str.data()),
                                            m->str.size());
                push({msg ? "message reçu" : i18n::tr("message invalide"), msg});  // "message reçu": an identifier (main.cpp)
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
    candidates_.clear();
    failed_ = -1;
    std::lock_guard lock(mutex_);  // what was left (including the close) no longer concerns the game we left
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
    // Attempt failed before connecting (on the main thread: the WebSocket cannot be stopped from its
    // own callback): try the next one, or a single error when none are left.
    if (const int n = failed_.exchange(-1); n >= 0 && static_cast<std::size_t>(n) == attempt_ && !opened_) {
        if (++attempt_ < candidates_.size()) start_attempt();
        else {
            ws_.stop();  // IXWebSocket's reason ("Connect error: No error"...) tells the player nothing
            push({i18n::trf("erreur réseau : impossible de joindre le serveur {}, ni en chiffré (wss) ni en clair (ws)", {url_}), std::nullopt});
        }
    }
    std::lock_guard lock(mutex_);
    return std::exchange(inbox_, {});
}

}  // namespace iraklia
