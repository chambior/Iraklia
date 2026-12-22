// Update of the server, only when it starts (docs/server.md): never while games are being played.
#pragma once
#include <optional>

namespace iraklia::server {
/// Installs the latest release if it is newer, then runs it in our place: returns its exit code (Windows; on
/// Linux the process becomes the new one). nullopt: nothing done, start as usual.
std::optional<int> update_at_start(int argc, char** argv);
}  // namespace iraklia::server
