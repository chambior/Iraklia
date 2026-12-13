// Notification « c'est ton tour » hors du jeu : l'icône clignote dans la barre des tâches Windows
// tant que la fenêtre n'est pas au premier plan. Ailleurs (navigateur, Linux, macOS) : rien ; le
// navigateur a le titre de l'onglet (« À toi », posé par main.cpp avec setTitle).
//
// Écrans (plein écran sur l'écran choisi) : la liste des moniteurs Windows ; ailleurs, un seul écran,
// le bureau.
#pragma once

#include <SFML/System/Vector2.hpp>
#include <SFML/Window/VideoMode.hpp>
#include <SFML/Window/WindowHandle.hpp>

#include <string>
#include <vector>

namespace iraklia {

struct Monitor {
    std::string id;     // nom stable (« \\.\DISPLAY2 ») : gardé dans les préférences
    std::string label;  // « Écran 2 — 1920 × 1080 (principal) »
    sf::Vector2i position;
    sf::Vector2u size;
    bool primary = false;
};

#if defined(_WIN32) && !defined(__EMSCRIPTEN__)
void flash_taskbar(sf::WindowHandle window);
std::vector<Monitor> monitors();               // dans l'ordre de Windows (DISPLAY1, DISPLAY2...)
std::string monitor_of(sf::WindowHandle window);  // id de l'écran qui porte la plus grande part de la fenêtre
#else
inline void flash_taskbar(sf::WindowHandle) {}
inline std::vector<Monitor> monitors() {
    const auto d = sf::VideoMode::getDesktopMode().size;
    return {Monitor{"desktop", "Écran", {0, 0}, d, true}};
}
inline std::string monitor_of(sf::WindowHandle) { return "desktop"; }
#endif

// Écran d'id `id` dans `list`, sinon le principal, sinon le premier (`list` non vide).
inline const Monitor& pick_monitor(const std::vector<Monitor>& list, const std::string& id) {
    for (const auto& m : list) if (m.id == id) return m;
    for (const auto& m : list) if (m.primary) return m;
    return list.front();
}

}  // namespace iraklia
