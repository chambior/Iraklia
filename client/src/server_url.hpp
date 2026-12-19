// Server address typed by the player: the host only, the protocol (wss:// or ws://) is found by the client.
#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace iraklia {

// The address as the player sees it and as we store it: spaces removed, no protocol
// (ws://, wss://, http://, https:// are stripped). "ws://127.0.0.1:39250" becomes "127.0.0.1:39250".
inline std::string server_address(std::string_view in) {
    while (!in.empty() && (in.front() == ' ' || in.front() == '\t')) in.remove_prefix(1);
    while (!in.empty() && (in.back() == ' ' || in.back() == '\t')) in.remove_suffix(1);
    for (const std::string_view scheme : {"wss://", "ws://", "https://", "http://"})
        if (in.starts_with(scheme)) { in.remove_prefix(scheme.size()); break; }
    return std::string(in);
}

// Addresses to try, in order. Without a port (public server behind TLS): wss:// only, so the seat
// token is never sent in clear. With a port: wss:// then ws://; on a local address (127.*, localhost, private
// network), ws:// first. Empty: nothing.
inline std::vector<std::string> server_url_candidates(std::string_view in) {
    const std::string host = server_address(in);
    if (host.empty()) return {};
    const std::string name = host.substr(0, host.find_first_of(":/"));
    const bool port = host.substr(0, host.find('/')).find(':') != std::string::npos;
    if (!port) return {"wss://" + host};
    const bool local = name == "localhost" || name.starts_with("127.") || name.starts_with("10.") || name.starts_with("192.168.");
    if (local) return {"ws://" + host, "wss://" + host};
    return {"wss://" + host, "ws://" + host};
}

}  // namespace iraklia
