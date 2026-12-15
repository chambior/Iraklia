// iraklia::Net (client/src/net.hpp) pour le navigateur : le WebSocket du navigateur par l'API
// d'Emscripten, à la place d'IXWebSocket. Les messages arrivent sur le fil principal (boucle
// d'événements du navigateur), mis en file comme en natif et relevés par poll().
#include "net.hpp"

#include <cstdlib>

#include <emscripten.h>
#include <emscripten/websocket.h>

namespace iraklia {

namespace {
// Le navigateur lève une exception (et figerait la page) pour une adresse mal formée ou un ws://
// depuis une page https : on vérifie avant. Renvoie un message d'erreur, ou une chaîne vide.
EM_JS_DEPS(iraklia_net, "$stringToNewUTF8,$UTF8ToString");
EM_JS(char*, web_url_problem, (const char* url), {
    var u = UTF8ToString(url), msg = '';
    try {
        var p = new URL(u);
        if (p.protocol !== 'ws:' && p.protocol !== 'wss:') msg = 'adresse en ws:// ou wss:// attendue';
        else if (p.protocol === 'ws:' && location.protocol === 'https:') msg = 'page en https : adresse en wss:// attendue';
    } catch (e) {
        msg = 'adresse de serveur invalide';
    }
    return stringToNewUTF8(msg);
});

bool on_open(int, const EmscriptenWebSocketOpenEvent*, void* self) {
    static_cast<Net*>(self)->on_web_event(Net::WebEvent::Open, nullptr, 0);
    return true;
}
bool on_close(int, const EmscriptenWebSocketCloseEvent*, void* self) {
    static_cast<Net*>(self)->on_web_event(Net::WebEvent::Close, nullptr, 0);
    return true;
}
bool on_error(int, const EmscriptenWebSocketErrorEvent*, void* self) {
    static_cast<Net*>(self)->on_web_event(Net::WebEvent::Error, nullptr, 0);
    return true;
}
bool on_message(int, const EmscriptenWebSocketMessageEvent* e, void* self) {
    if (!e->isText) static_cast<Net*>(self)->on_web_event(Net::WebEvent::Message, e->data, e->numBytes);
    return true;
}
}  // namespace

Net::Net() = default;

Net::~Net() {
    if (ws_ > 0) {
        emscripten_websocket_close(ws_, 1000, "fin");
        emscripten_websocket_delete(ws_);
    }
}

void Net::connect(const std::string& url) {
    connected_ = false;
    url_ = url;
    if (ws_ > 0) {
        emscripten_websocket_close(ws_, 1000, "reconnexion");
        emscripten_websocket_delete(ws_);
        ws_ = 0;
    }
    char* problem = web_url_problem(url.c_str());
    const std::string why = problem;
    std::free(problem);
    if (!why.empty()) {
        push({"erreur réseau : " + why + " (" + url + ")", std::nullopt});
        return;
    }
    EmscriptenWebSocketCreateAttributes attrs;
    emscripten_websocket_init_create_attributes(&attrs);
    attrs.url = url.c_str();
    const EMSCRIPTEN_WEBSOCKET_T ws = emscripten_websocket_new(&attrs);
    if (ws <= 0) {
        push({"erreur réseau : adresse invalide (" + url + ")", std::nullopt});
        return;
    }
    ws_ = ws;
    emscripten_websocket_set_onopen_callback(ws, this, on_open);
    emscripten_websocket_set_onclose_callback(ws, this, on_close);
    emscripten_websocket_set_onerror_callback(ws, this, on_error);
    emscripten_websocket_set_onmessage_callback(ws, this, on_message);
}

void Net::disconnect() {
    if (ws_ > 0) {
        emscripten_websocket_close(ws_, 1000, "partie quittée");
        emscripten_websocket_delete(ws_);
        ws_ = 0;
    }
    connected_ = false;
    url_.clear();
    std::lock_guard lock(mutex_);  // ce qui restait ne concerne plus la partie quittée
    inbox_.clear();
}

void Net::on_web_event(WebEvent kind, const std::uint8_t* data, std::size_t size) {
    switch (kind) {
        case WebEvent::Open: connected_ = true; push({"connecté", std::nullopt}); break;
        case WebEvent::Close: connected_ = false; push({"déconnecté", std::nullopt}); break;
        case WebEvent::Error: push({"erreur réseau", std::nullopt}); break;
        case WebEvent::Message: {
            auto msg = protocol::decode(data, size);
            push({msg ? "message reçu" : "message invalide", msg});
            break;
        }
    }
}

void Net::send(const protocol::Message& msg) {
    if (ws_ <= 0 || !connected_) return;
    auto bytes = protocol::encode(msg);
    emscripten_websocket_send_binary(ws_, bytes.data(), static_cast<std::uint32_t>(bytes.size()));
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
