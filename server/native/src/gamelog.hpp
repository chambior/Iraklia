// Game logs: one JSON Lines file per lobby (docs/game-logs.md), the same as the Python server's.
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace iraklia::server {

/// Fields of a log line, in the order they are written.
using Fields = std::vector<std::pair<std::string, nlohmann::json>>;
/// Writes one line.
using Recorder = std::function<void(const Fields&)>;

/// A lobby with no activity for longer than this is neither resumed nor kept when space runs short.
inline constexpr double kIdleHoursWaiting = 24, kIdleHoursStarted = 72;

/// Factory: `factory(room)` writes to `directory/<date>-<room>.jsonl`.
std::function<Recorder(const std::string&)> file_recorders(std::filesystem::path directory);

struct Resumable {
    std::vector<nlohmann::json> entries;
    Recorder recorder;  // continues the same file
};
/// Logs to resume: unfinished, recent, the most recent one per lobby. Never throws for one bad file.
std::vector<Resumable> load_resumable(const std::filesystem::path& directory);

/// Time of a log line (0 if missing or unreadable).
double timestamp(const nlohmann::json& entry);

}  // namespace iraklia::server
