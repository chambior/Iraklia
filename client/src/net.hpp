// WebSocket connection to the server. Callbacks arrive on a network thread:
// messages are queued and fetched by poll() from the main thread.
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

    // `address`: the host typed by the player (server_url.hpp); we try wss:// then ws://. If neither answers,
    // a single error message, and no further attempt until the player retries.
    void connect(const std::string& address);
    // Closes the connection without reopening one (leaving the game); no automatic reconnection follows.
    void disconnect();
    void send(const protocol::Message& msg);
    bool connected() const { return connected_; }
    // Address (without protocol) of the current or pending connection: the seat token is only sent to the
    // server that issued it (main.cpp), whatever the text of the `Serveur` field.
    const std::string& url() const { return url_; }

    // Drains the queue; each entry is a decoded message or a text event.
    struct Event { std::string text; std::optional<protocol::Message> msg; };
    std::deque<Event> poll();

#ifdef __EMSCRIPTEN__
    // Browser (client/web/net_web.cpp): events from the browser's WebSocket.
    enum class WebEvent { Open, Close, Error, Message };
    void on_web_event(WebEvent kind, const std::uint8_t* data, std::size_t size);
#endif

private:
    void push(Event e);
    void start_attempt();  // opens candidates_[attempt_]
    std::vector<std::string> candidates_;  // wss://, then ws://
    std::size_t attempt_ = 0;
    std::atomic<bool> opened_{false};      // the connection succeeded once: later errors are reported
    std::atomic<int> failed_{-1};          // attempt that failed before connecting (handled by poll)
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
