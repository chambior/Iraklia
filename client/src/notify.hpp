// Notification « c'est ton tour » hors du jeu : l'icône clignote dans la barre des tâches Windows
// tant que la fenêtre n'est pas au premier plan. Ailleurs (navigateur, Linux, macOS) : rien ; le
// navigateur a le titre de l'onglet (« À toi », posé par main.cpp avec setTitle).
#pragma once

#include <SFML/Window/WindowHandle.hpp>

namespace iraklia {

#if defined(_WIN32) && !defined(__EMSCRIPTEN__)
void flash_taskbar(sf::WindowHandle window);
#else
inline void flash_taskbar(sf::WindowHandle) {}
#endif

}  // namespace iraklia
