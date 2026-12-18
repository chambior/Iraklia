#pragma once

// Briques d'un cycle : revenus, piste des créatures, ordre des dieux, coût des offrandes.
// Portage de `cycle.py` et des fonctions de coût de `engine.py`.

#include <cstdint>
#include <span>

#include "iraklia/board.hpp"
#include "iraklia/rng.hpp"
#include "iraklia/small_vec.hpp"
#include "iraklia/state.hpp"

namespace iraklia {

/// Revenu d'un joueur : prospérité de ses îles + cases de commerce maritime avec flotte.
[[nodiscard]] std::uint16_t income(const Board& board, const State& state, PlayerId player);

/// Met à jour la piste au début du cycle `state.cycle` (déjà incrémenté, donc ≥ 1) : défausse la
/// carte la moins chère si elle n'a pas servi, tasse les autres vers la droite, complète depuis la
/// pioche (remélangée avec la défausse quand elle est vide), de la case la moins chère vers la plus
/// chère si `cheapest_first` (`Rules::refill_cheapest_first`, 1.0.8), sinon depuis la case à 4 PO.
void refresh_creatures(State& state, Rng& rng, bool cheapest_first);

struct GodArrangement {
    SmallVec<God, 4> visible;  // dans l'ordre de la piste
    SmallVec<God, 4> hidden;   // face cachée
};

[[nodiscard]] GodArrangement arrange_gods(std::uint16_t cycle, std::uint8_t players,
                                          const SmallVec<God, 4>& previous_visible,
                                          const SmallVec<God, 4>& previous_hidden, Rng& rng);

/// PO réellement payés pour une offrande : −1 par Prêtre, mais jamais moins de 1.
[[nodiscard]] std::uint16_t offering_cost(const PlayerState& player, std::uint16_t amount);

/// Coût total des offrandes d'un joueur (Apollon exclu). Les Prêtres économisent sur la totalité,
/// sans descendre sous 1 PO par offrande (à 2 joueurs, un joueur en fait deux).
[[nodiscard]] std::uint16_t offerings_cost(const PlayerState& player,
                                           std::span<const std::uint8_t> amounts);

}  // namespace iraklia
