#pragma once

// Attaque de la dernière île d'un joueur : la preuve que la partie se termine à la fin du cycle
// (docs/derniere-ile.md, §4 et §5). Fonctions pures, sans I/O.

#include <cstdint>
#include <string>
#include <vector>

#include "iraklia/board.hpp"
#include "iraklia/state.hpp"

namespace iraklia {

/// Verdict sur une conquête de dernière île.
struct LastIslandCheck {
    bool allowed = false;      // la conquête est permise
    bool clear_track = false;  // permise seulement avec l'obligation d'acheter les créatures restantes (§6)
    std::string reason;        // pourquoi elle est refusée (français), vide si elle est permise
};

/// Un tour restant du cycle, après celui de l'attaquant (ordre R, §2).
struct RemainingTurn {
    ActionSlot slot{};
    std::uint32_t creatures = 0;  // Acc : bit = Creature (§5.2)
    std::uint16_t takes = 0;      // Prise : bit = IslandId, ensemble fixe qui contient les îles du joueur (§5.3)
};

/// Bit d'une créature dans `RemainingTurn::creatures`.
[[nodiscard]] constexpr std::uint32_t creature_bit(Creature creature) noexcept {
    return creature == Creature::none ? 0U : 1U << static_cast<unsigned>(creature);
}

/// Métropoles de `player` juste après une conquête, dans l'état `after` : les siennes, plus celle qui
/// lui est due s'il a les 4 types de bâtiments et une île sans Métropole pour la recevoir (§4, P0).
[[nodiscard]] unsigned metropolises_after_conquest(const Board& board, const State& after, PlayerId player);

/// Les tours restants (R) avec, pour chacun, Acc et Prise calculés dans l'état après conquête `after`.
/// Le tour en cours (`after.action_cursor`) est celui de l'attaquant.
[[nodiscard]] std::vector<RemainingTurn> remaining_threats(const Board& board, const State& after);

/// Certificat de fin de partie (§4 et §5) dans l'état après conquête `after` (§2 : après l'achat de la
/// carte de l'attaque, l'île prise à l'attaquant). Prudent : refuse dès qu'une suite de prises par les
/// joueurs qui jouent encore peut laisser tout le monde sous le nombre de Métropoles de la victoire.
[[nodiscard]] LastIslandCheck last_island_certificate(const Board& board, const State& after, PlayerId attacker);

/// L'état où les créatures restantes de la piste sont parties à la défausse (§6).
[[nodiscard]] State with_empty_track(const State& state);

/// Plan d'achats (§6.4) : `attacker`, dont c'est le tour, peut acheter les créatures restantes de la piste
/// dans un ordre et avec des effets légaux tels que la preuve tienne après chaque achat (piste supposée
/// vidée). La Métropole due, s'il y en a une, est fondée d'abord, avec une pose qui garde la preuve.
[[nodiscard]] bool clear_plan_exists(const Board& board, const State& state, PlayerId attacker);

/// Verdict complet (§5 et §6) : permis tel quel, permis avec l'obligation de vider la piste (s'il existe un
/// plan d'achats), ou refusé avec sa raison.
[[nodiscard]] LastIslandCheck last_island_verdict(const Board& board, const State& after, PlayerId attacker);

}  // namespace iraklia
