// Sous Windows, le client reste un programme console (un terminal attend sa fin : captures
// --screenshot, tools/dev_game.py), mais au double-clic Windows lui crée une console à lui seul :
// on la ferme pour ne laisser que la fenêtre du jeu.
#include "console.hpp"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace iraklia {

void hide_own_console() {
    DWORD pids[2];
    // Un seul processus attaché : la console a été créée pour nous (double-clic), pas par un terminal.
    if (GetConsoleProcessList(pids, 2) == 1) FreeConsole();
}

}  // namespace iraklia
#else
namespace iraklia {
void hide_own_console() {}
}  // namespace iraklia
#endif
