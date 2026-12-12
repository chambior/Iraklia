#pragma once

namespace iraklia {

// Windows : ferme la console si elle a été créée pour ce seul processus (lancement par double-clic) ;
// lancé depuis un terminal, rien ne change. Ailleurs : ne fait rien.
void hide_own_console();

}  // namespace iraklia
