// On Windows the client stays a console program (a terminal waits for it to exit: --screenshot
// captures, tools/dev_game.py), but on double-click Windows creates a console just for it:
// we close it to leave only the game window.
#include "console.hpp"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace iraklia {

void hide_own_console() {
    DWORD pids[2];
    // Only one attached process: the console was created for us (double-click), not by a terminal.
    if (GetConsoleProcessList(pids, 2) == 1) FreeConsole();
}

}  // namespace iraklia
#else
namespace iraklia {
void hide_own_console() {}
}  // namespace iraklia
#endif
