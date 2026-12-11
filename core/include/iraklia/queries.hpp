#pragma once

// Questions simples sur un état (fonctions pures). Portage de `queries.py`.

#include <cstdint>

#include "iraklia/board.hpp"
#include "iraklia/state.hpp"

namespace iraklia {

[[nodiscard]] std::uint8_t owned_island_count(const Board& board, const State& state, PlayerId player);
[[nodiscard]] std::uint8_t metropolis_count(const Board& board, const State& state, PlayerId player);


/// Îles atteignables par une armée de `from` via une chaîne de flottes de `player` : une flotte
/// voisine de l'île amorce la chaîne, les flottes voisines la prolongent, toute île voisine d'une
/// flotte de la chaîne est atteignable (masque : bit = identifiant d'île, `from` exclue).
[[nodiscard]] std::uint16_t reachable_islands(const Board& board, const State& state, PlayerId player,
                                              IslandId from);

/// La figurine de `creature` posée sur `island`, ou rien.
[[nodiscard]] const Figurine* figurine_on(const State& state, Creature creature, IslandId island);

/// Le Minotaure compte comme 2 troupes pour son propriétaire, sur l'île où il se trouve.
[[nodiscard]] std::uint8_t minotaur_units(const State& state, IslandId island, PlayerId player);

/// Cases de mer voisines d'une île habitée par Polyphème : aucune flotte ne peut y accoster.
[[nodiscard]] std::uint64_t polyphemus_shore(const Board& board, const State& state);

/// Cases où aucune flotte ne peut s'arrêter : le Kraken, et le rivage d'un Polyphème.
[[nodiscard]] std::uint64_t forbidden_seas(const Board& board, const State& state);

/// Masque des cases de mer où `player` a des flottes.
[[nodiscard]] std::uint64_t fleet_mask(const Board& board, const State& state, PlayerId player);

}  // namespace iraklia
