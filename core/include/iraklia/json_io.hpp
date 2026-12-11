#pragma once

// Passerelle JSON : cartes, instantanés d'état, événements et actions. Sert aux tests
// différentiels contre le moteur Python et, plus tard, au protocole.
//
// Le format de l'instantané et des événements est celui de `server/tests/core_trace.py`.

#include <expected>
#include <filesystem>
#include <string>

#include <nlohmann/json_fwd.hpp>

#include "iraklia/action.hpp"
#include "iraklia/board.hpp"
#include "iraklia/events.hpp"
#include "iraklia/state.hpp"

namespace iraklia {

/// Charge une carte au format v1 (voir docs/board.md).
[[nodiscard]] std::expected<Board, std::string> board_from_json(const nlohmann::json& data);
[[nodiscard]] std::expected<Board, std::string> load_board(const std::filesystem::path& file);

/// Décode une action au format du protocole (`{"_": "PlaceBid", ...}`). Le plateau sert à
/// transformer les cases `[x, y]` en indices de mer ; une case qui n'est pas de la mer devient
/// `kNoSea`, que le moteur refuse (comme le moteur Python refuse la case).
[[nodiscard]] std::expected<Action, std::string> action_from_json(const Board& board,
                                                                  const nlohmann::json& data);

/// Le plateau sert à retrouver les coordonnées `[x, y]` des cases de mer.
[[nodiscard]] nlohmann::json event_to_json(const Board& board, const Event& event);
[[nodiscard]] nlohmann::json snapshot(const Board& board, const State& state);

/// Inverse de `snapshot` : reconstruit un état (tests qui démarrent d'une position préparée).
/// Refuse ce qui est invalide (créature inconnue, trop de figurines, Kraken hors de la mer...).
[[nodiscard]] std::expected<State, std::string> state_from_snapshot(const Board& board,
                                                                    const nlohmann::json& data);

}  // namespace iraklia
