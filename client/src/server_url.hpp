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

// Adresses à essayer dans l'ordre : chiffrée d'abord (wss://), puis en clair (ws://). Vide : rien.
inline std::vector<std::string> server_url_candidates(std::string_view in) {
    const std::string host = server_address(in);
    if (host.empty()) return {};
    return {"wss://" + host, "ws://" + host};
}

}  // namespace iraklia
