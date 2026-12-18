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

/// Inverse de `action_from_json` : l'action au format du protocole (`{"_": "PlaceBid", ...}`), tous
/// les champs écrits comme le fait le moteur Python. Les actions doivent venir du moteur : une case
/// de mer hors plateau n'a pas d'écriture.
[[nodiscard]] nlohmann::json action_to_json(const Board& board, const Action& action);

/// L'état tel que le protocole le montre à `player` (0 : spectateur) : ni pioche ni dieux cachés
/// (seulement leur nombre), les PO des autres joueurs masqués. Même format que `state_view` de
/// `server/src/iraklia/serial.py` ; la carte n'y figure pas.
[[nodiscard]] nlohmann::json state_view(const Board& board, const State& state, PlayerId player);

/// Le plateau sert à retrouver les coordonnées `[x, y]` des cases de mer.
[[nodiscard]] nlohmann::json event_to_json(const Board& board, const Event& event);
[[nodiscard]] nlohmann::json snapshot(const Board& board, const State& state);

/// Inverse de `snapshot` : reconstruit un état (tests qui démarrent d'une position préparée).
/// Refuse ce qui est invalide (créature inconnue, trop de figurines, Kraken hors de la mer...).
[[nodiscard]] std::expected<State, std::string> state_from_snapshot(const Board& board,
                                                                    const nlohmann::json& data);

/// Règles d'une partie en JSON (docs/protocol.md) : tous les champs, plus `"version"`.
[[nodiscard]] nlohmann::json rules_to_json(const Rules& rules);
/// Lit des règles : `"version"` (facultatif : "1.0.0", "1.0.2", "1.0.3", "1.0.4") choisit la base, les autres
/// champs la modifient. Refuse un champ inconnu ou une valeur hors limites.
[[nodiscard]] std::expected<Rules, std::string> rules_from_json(const nlohmann::json& data);
/// Version actuelle des règles (corrections comprises).
inline constexpr const char* kRulesVersion = "1.0.9";

}  // namespace iraklia
