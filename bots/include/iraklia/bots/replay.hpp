#pragma once

// Relecture des journaux de partie du serveur (docs/game-logs.md) : on reconstruit chaque position
// avec le cœur C++ à partir de la graine et des actions acceptées, en vérifiant que le moteur produit
// exactement les événements enregistrés.

#include <cstdint>
#include <expected>
#include <istream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "iraklia/action.hpp"
#include "iraklia/board.hpp"
#include "iraklia/rng.hpp"
#include "iraklia/state.hpp"

namespace iraklia::bots {

struct LoggedAction {
    std::uint32_t seq = 0;
    PlayerId player = 0;
    nlohmann::json action;  // au format du protocole
    nlohmann::json events;  // ceux que le serveur a enregistrés
};

struct LoggedRejection {
    std::uint32_t seq = 0;
    PlayerId player = 0;
    nlohmann::json action;
    std::string reason;
};

/// Une annulation (ligne `undo`, 1.0.5) : les coups `undone` (par leur seq) sont repris. Ils restent dans
/// `LoggedGame::actions` ; `after` est le nombre d'actions lues avant la ligne.
struct LoggedUndo {
    std::size_t after = 0;
    std::vector<std::uint32_t> undone;
};

struct LoggedGame {
    std::string room;
    unsigned players = 0;
    std::vector<std::string> names;  // par siège
    std::vector<bool> bots;          // par siège
    std::uint64_t seed = 0;
    Rules rules{};  // celles de la ligne start ; à copier dans `Board::rules` avant de rejouer
    nlohmann::json start_events;
    std::vector<LoggedAction> actions;
    std::vector<LoggedRejection> rejections;
    std::vector<LoggedUndo> undos;
};

/// Lit un journal JSONL. Refuse un journal sans ligne `start`, ou dont le hasard n'est pas `pcg32`
/// (les anciens journaux du moteur Python ne se rejouent plus).
[[nodiscard]] std::expected<LoggedGame, std::string> parse_game_log(std::istream& in);

/// Une position rejouée : l'état juste avant l'action `index` de `LoggedGame::actions`, avec le
/// hasard du jeu à ce moment-là (pour rejouer la suite, ou un autre coup, avec les mêmes dés).
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324)  // State est aligné : remplissage attendu
#endif
struct ReplayStep {
    State state;
    Pcg32Rng rng;
    Action action;
};

#ifdef _MSC_VER
#pragma warning(pop)
#endif

struct Replay {
    std::vector<ReplayStep> steps;  // une par action acceptée et non annulée
    std::size_t undone = 0;         // actions reprises par une annulation (absentes de `steps`)
    State final_state;
};

/// Rejoue la partie. Échoue si une action ne se décode pas, est refusée par le moteur, ou ne produit
/// pas les événements enregistrés (journal d'une autre version des règles). Une annulation reprend
/// l'état d'avant les coups annulés sans remettre le hasard en arrière (docs/game-logs.md).
[[nodiscard]] std::expected<Replay, std::string> replay_game(const Board& board, const LoggedGame& game);

}  // namespace iraklia::bots
