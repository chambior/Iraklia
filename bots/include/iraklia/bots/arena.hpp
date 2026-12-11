#pragma once

// L'arène : fait jouer des bots les uns contre les autres. Une partie est entièrement déterminée par
// sa graine (plateau, dés, choix des bots), donc les résultats ne dépendent pas du nombre de threads.

#include <cstdint>
#include <memory>
#include <span>

#include "iraklia/bots/bot.hpp"

namespace iraklia::bots {

struct GameResult {
    std::uint8_t winners = 0;     // masque de bits : bit (joueur - 1) ; 0 si la partie n'a pas de vainqueur
    bool finished = false;        // vrai si la partie s'est terminée avant la limite d'actions
    bool failed = false;          // vrai si un bot a joué un coup refusé (bug du bot)
    std::uint16_t cycles = 0;     // cycle atteint
    std::uint32_t actions = 0;    // actions jouées (offrandes comprises)
};

/// Joue une partie : `bots[i]` occupe le siège `i + 1`. Au plus `max_actions` actions.
[[nodiscard]] GameResult play_game(const Board& board, std::span<const std::unique_ptr<Bot>> bots,
                                   std::uint64_t seed, std::uint32_t max_actions);

}  // namespace iraklia::bots
