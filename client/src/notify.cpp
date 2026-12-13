// Clignotement de la barre des tâches (Windows) : à part, pour que <windows.h> ne touche pas le reste.
#include "notify.hpp"

#if defined(_WIN32) && !defined(__EMSCRIPTEN__)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace iraklia {

void flash_taskbar(sf::WindowHandle window) {
    FLASHWINFO info{};
    info.cbSize = sizeof(info);
    info.hwnd = static_cast<HWND>(window);
    info.dwFlags = FLASHW_TRAY | FLASHW_TIMERNOFG;  // jusqu'à ce que la fenêtre revienne au premier plan
    FlashWindowEx(&info);
}

}  // namespace iraklia
#endif
