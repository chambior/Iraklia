// Adresse du serveur tapée par le joueur : le préfixe ws:// est implicite.
#pragma once
#include <string>
#include <string_view>

namespace iraklia {

// « 127.0.0.1:39250 » devient « ws://127.0.0.1:39250 ». Sans port, c'est un serveur public derrière TLS :
// « iraklia.tchkll.fr » devient « wss://iraklia.tchkll.fr ». http:// et https:// deviennent ws:// et wss://.
// Les espaces autour sont retirés ; une adresse en ws:// ou wss:// ne change pas.
inline std::string normalize_server_url(std::string_view in) {
    while (!in.empty() && (in.front() == ' ' || in.front() == '\t')) in.remove_prefix(1);
    while (!in.empty() && (in.back() == ' ' || in.back() == '\t')) in.remove_suffix(1);
    std::string s(in);
    if (s.empty()) return s;
    if (s.starts_with("http://")) return "ws://" + s.substr(7);
    if (s.starts_with("https://")) return "wss://" + s.substr(8);
    if (s.find("://") != std::string::npos) return s;
    const auto host_end = s.find('/');
    const std::string host = s.substr(0, host_end);
    const bool port = host.find(':') != std::string::npos;
    return (port ? "ws://" : "wss://") + s;
}

}  // namespace iraklia
