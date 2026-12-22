// The server's own log, on the error output, laid out like the Python server's:
//   2026-12-22 03:00:00,000 INFO iraklia : écoute sur ...
#pragma once
#include <string>

namespace iraklia::server {
enum class Level { info, warning, error };
void log(Level level, const std::string& name, const std::string& text);
/// Seconds since 1970.
double now();
}  // namespace iraklia::server
