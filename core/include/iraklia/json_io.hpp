#pragma once

// JSON bridge: maps, state snapshots, events and actions. Used by the differential tests
// against the Python engine and, later, by the protocol.
//
// The snapshot and event format is the one of `server/tests/core_trace.py`.

#include <expected>
#include <filesystem>
#include <string>

#include <nlohmann/json_fwd.hpp>

#include "iraklia/action.hpp"
#include "iraklia/board.hpp"
#include "iraklia/events.hpp"
#include "iraklia/state.hpp"

namespace iraklia {

/// Loads a map in v1 format (see docs/board.md).
[[nodiscard]] std::expected<Board, std::string> board_from_json(const nlohmann::json& data);
[[nodiscard]] std::expected<Board, std::string> load_board(const std::filesystem::path& file);

/// Decodes an action in protocol format (`{"_": "PlaceBid", ...}`). The board is used to turn
/// `[x, y]` hexes into sea indices; a hex that is not sea becomes `kNoSea`, which the engine
/// rejects (as the Python engine rejects the hex).
[[nodiscard]] std::expected<Action, std::string> action_from_json(const Board& board,
                                                                  const nlohmann::json& data);

/// Inverse of `action_from_json`: the action in protocol format (`{"_": "PlaceBid", ...}`), with all
/// fields written as the Python engine writes them. Actions must come from the engine: a sea hex
/// off the board has no written form.
[[nodiscard]] nlohmann::json action_to_json(const Board& board, const Action& action);

/// The state as the protocol shows it to `player` (0: spectator): no draw pile or hidden gods
/// (only their count), other players' gold hidden. Same format as `state_view` in
/// `server/src/iraklia/serial.py`; the map is not included.
[[nodiscard]] nlohmann::json state_view(const Board& board, const State& state, PlayerId player);

/// The board is used to recover the `[x, y]` coordinates of sea hexes.
[[nodiscard]] nlohmann::json event_to_json(const Board& board, const Event& event);
[[nodiscard]] nlohmann::json snapshot(const Board& board, const State& state);

/// Inverse of `snapshot`: rebuilds a state (tests that start from a prepared position).
/// Rejects anything invalid (unknown creature, too many figurines, Kraken off the sea...).
[[nodiscard]] std::expected<State, std::string> state_from_snapshot(const Board& board,
                                                                    const nlohmann::json& data);

/// A game's rules as JSON (docs/protocol.md): every field, plus `"version"`.
[[nodiscard]] nlohmann::json rules_to_json(const Rules& rules);
/// Reads rules: `"version"` (optional: "1.0.0", "1.0.2", "1.0.3", "1.0.4") picks the base, the other
/// fields modify it. Rejects an unknown field or an out-of-range value.
[[nodiscard]] std::expected<Rules, std::string> rules_from_json(const nlohmann::json& data);
/// Current rules version (fixes included).
inline constexpr const char* kRulesVersion = "1.0.9";

}  // namespace iraklia
