#pragma once

namespace iraklia {

// Windows: closes the console if it was created for this process alone (launched by double-click);
// launched from a terminal, nothing changes. Elsewhere: does nothing.
void hide_own_console();

}  // namespace iraklia
