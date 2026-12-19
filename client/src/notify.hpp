// "Your turn" notification outside the game: the icon flashes in the Windows taskbar
// while the window is not in the foreground. Elsewhere (browser, Linux, macOS): nothing; the
// browser has the tab title (`À toi`, set by main.cpp with setTitle).
//
// Screens (fullscreen on the chosen screen): the list of Windows monitors; elsewhere, a single screen,
// the desktop.
#pragma once

#include <SFML/System/Vector2.hpp>
#include <SFML/Window/VideoMode.hpp>
#include <SFML/Window/WindowHandle.hpp>

#include "i18n.hpp"

#include <string>
#include <vector>

namespace iraklia {

struct Monitor {
    std::string id;     // stable name ("\\.\DISPLAY2"): kept in the preferences
    std::string label;  // `Écran 2 — 1920 × 1080 (principal)`
    sf::Vector2i position;
    sf::Vector2u size;
    bool primary = false;
};

#if defined(_WIN32) && !defined(__EMSCRIPTEN__)
void flash_taskbar(sf::WindowHandle window);
std::vector<Monitor> monitors();               // in Windows order (DISPLAY1, DISPLAY2...)
std::string monitor_of(sf::WindowHandle window);  // id of the screen holding the largest part of the window
#else
inline void flash_taskbar(sf::WindowHandle) {}
inline std::vector<Monitor> monitors() {
    const auto d = sf::VideoMode::getDesktopMode().size;
    return {Monitor{"desktop", i18n::tr("Écran"), {0, 0}, d, true}};
}
inline std::string monitor_of(sf::WindowHandle) { return "desktop"; }
#endif

// Screen with id `id` in `list`, else the primary, else the first (`list` not empty).
inline const Monitor& pick_monitor(const std::vector<Monitor>& list, const std::string& id) {
    for (const auto& m : list) if (m.id == id) return m;
    for (const auto& m : list) if (m.primary) return m;
    return list.front();
}

}  // namespace iraklia
