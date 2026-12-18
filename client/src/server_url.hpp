// Adresse du serveur tapée par le joueur : l'hôte seul, le protocole (wss:// ou ws://) est trouvé par le client.
#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace iraklia {

// L'adresse telle que le joueur la voit et telle qu'on la garde : espaces retirés, sans protocole
// (ws://, wss://, http://, https:// sont enlevés). « ws://127.0.0.1:39250 » devient « 127.0.0.1:39250 ».
inline std::string server_address(std::string_view in) {
    while (!in.empty() && (in.front() == ' ' || in.front() == '\t')) in.remove_prefix(1);
    while (!in.empty() && (in.back() == ' ' || in.back() == '\t')) in.remove_suffix(1);
    for (const std::string_view scheme : {"wss://", "ws://", "https://", "http://"})
        if (in.starts_with(scheme)) { in.remove_prefix(scheme.size()); break; }
    return std::string(in);
}

// Adresses à essayer dans l'ordre. Sans port (serveur public derrière TLS) : wss:// seulement, pour que le jeton de
// place ne parte jamais en clair. Avec un port : wss:// puis ws:// ; sur une adresse locale (127.*, localhost, réseau
// privé), ws:// d'abord. Vide : rien.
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
