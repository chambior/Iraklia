#pragma once

// Plateau : données immuables, partagées par tous les états d'une partie (l'état ne les copie pas).
// Les cases de mer sont numérotées une fois pour toutes (`SeaIndex`) : l'état les adresse par
// indice, jamais par coordonnées.

#include <array>
#include <bitset>
#include <compare>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "iraklia/types.hpp"

namespace iraklia {

/// Case hexagonale (mêmes coordonnées que `hexgrid.py` et docs/board.md).
struct Hex {
    std::int16_t x = 0;
    std::int16_t y = 0;

    friend constexpr auto operator<=>(const Hex&, const Hex&) = default;

    [[nodiscard]] constexpr std::array<Hex, 6> neighbors() const noexcept {
        constexpr std::array<std::pair<int, int>, 6> offsets{
            {{1, 0}, {1, 1}, {0, 1}, {-1, 0}, {-1, -1}, {0, -1}}};
        std::array<Hex, 6> out{};
        for (std::size_t i = 0; i < 6; ++i) {
            out[i] = Hex{static_cast<std::int16_t>(x + offsets[i].first),
                         static_cast<std::int16_t>(y + offsets[i].second)};
        }
        return out;
    }
};

struct Island {
    IslandId id = 0;
    std::uint8_t horns = 0;  // cornes d'abondance (revenu)
    PlayerId owner = 0;      // propriétaire de départ, 0 si neutre
    std::uint8_t size = 0;   // nombre de cases = nombre d'emplacements de bâtiment
    std::array<Hex, kMaxSlots> tiles{};
};

/// Règles d'une partie : matériel de la boîte et variantes (docs/rules.md §8). Par défaut, les règles
/// officielles ; JSON : `rules_to_json` / `rules_from_json` (json_io.hpp).
struct Rules {
    // Matériel limité (cartes communes à tous les joueurs) ; 0 : pas de limite.
    // Par défaut (1.0.9) : sans limite, au choix de l'utilisateur. Édition de l'auteur : 18 Prêtres, 17 Philosophes
    // (règles 1.0.1 à 1.0.8, et variante « matériel limité »).
    std::uint8_t priests = 0;
    std::uint8_t philosophers = 0;
    std::uint8_t bid_cap = 0;        // offrande maximale ; 0 : pas de plafond (règle officielle)
    bool chimera_reshuffle = true;   // la Chimère remélange pioche et défausse après usage
    bool fleet_pickup = true;        // en route, une flotte peut ramasser des flottes amies
    bool zephyr_jump = false;        // Zéphyr : un seul déplacement d'une flotte, jusqu'à 10 cases
    // Aucune flotte ne traverse le rivage d'un Polyphème (Legendary Edition ; le livret de base dit
    // seulement qu'aucune flotte n'y accoste). Variante (false) : on le traverse sans s'y arrêter.
    bool polyphemus_blocks_passage = true;
    // Correction de règle (pas une variante : réglée par la version des règles, pour rejouer les
    // anciennes parties à l'identique).
    bool figurines_until_first_turn = true;  // figurine d'île retirée au 1er tour du propriétaire au cycle suivant
    // Réduction de Temple : une fois par Temple et par cycle pour un joueur (à 2 joueurs, pas pour ses deux
    // dieux du cycle) ; un Temple capturé se recharge, pas un Temple changé en Métropole. Avant la 1.0.4 :
    // une fois par tour d'action.
    bool temple_once_per_cycle = true;
    // Dernière île d'un joueur (docs/derniere-ile.md) : l'attaquant doit avoir le compte de Métropoles juste après la
    // conquête, Métropole due pour les 4 types comprise. Avant la 1.0.4 : celle-là était oubliée.
    bool last_island_proof = true;
    // Effets de créature (FAQ relue par l'auteur) : achat sans effet permis si l'effet est impossible, sinon
    // effet obligatoire ; Sphinx et Zéphyr facultatifs ; Harpie sur ses propres troupes. Avant la 1.0.4 : achat
    // refusé sans cible, Sphinx et Zéphyr à au moins un pion ou un pas, Harpie sur une troupe adverse.
    bool mandatory_effects = true;
    // Variante (1.0.4) : deux figurines d'île sur la même île restent toutes les deux, au lieu de s'annuler
    // (règle officielle : les deux cartes vont à la défausse).
    bool figurines_coexist = false;
    // Correction de règle (1.0.8) : la piste des créatures se complète de la case la moins chère vers la plus
    // chère (la première carte piochée, ou la première après un remélange, va à la case la moins chère libre).
    // Avant la 1.0.8 : de la plus chère (4 PO) vers la moins chère.
    bool refill_cheapest_first = true;
    // Correction (1.0.9) : les départs de la carte (îles, armées, flottes de chaque siège) sont tirés au sort entre
    // les joueurs au début de la partie ; le siège ne fixe plus la position. Avant la 1.0.9 : joueur N = départ N.
    bool shuffle_starts = true;
    friend bool operator==(const Rules&, const Rules&) = default;
};
/// Règles de la version 1.0.0 (traces de tests sans version) : 16 Prêtres, Philosophes sans limite,
/// offrande plafonnée à 20, figurines retirées à chaque tour de leur propriétaire, rivage d'un
/// Polyphème traversable. Le Zéphyr de ces versions (déplacements de flottes avec ramassage) est relu
/// en pas d'une case.
inline constexpr Rules kRules_1_0_0{16, 0, 20, true, true, false, false, false, false, false, false, false, false, false};
/// Règles des versions 1.0.1 et 1.0.2 (journaux de partie sans règles).
inline constexpr Rules kRules_1_0_2{18, 17, 20, true, true, false, false, false, false, false, false, false, false, false};
/// Règles de la version 1.0.3 : réduction de Temple une fois par tour d'action.
inline constexpr Rules kRules_1_0_3{18, 17, 0, true, true, false, true, true, false, false, false, false, false, false};
/// Règles des versions 1.0.4 à 1.0.7 : piste des créatures complétée depuis la case à 4 PO.
inline constexpr Rules kRules_1_0_4 = [] {
    Rules rules{};
    rules.priests = 18;
    rules.philosophers = 17;
    rules.refill_cheapest_first = false;
    rules.shuffle_starts = false;
    return rules;
}();
/// Règles de la version 1.0.8 : départs fixés par le siège, 18 Prêtres et 17 Philosophes.
inline constexpr Rules kRules_1_0_8 = [] {
    Rules rules{};
    rules.priests = 18;
    rules.philosophers = 17;
    rules.shuffle_starts = false;
    return rules;
}();

struct Board {
    std::uint8_t players = 0;
    Rules rules{};  // pas lu dans la carte : réglé par la partie (variantes, anciennes traces)
    std::vector<Hex> sea;               // triées : l'indice est le SeaIndex
    std::bitset<kMaxSea> horns_at_sea;  // cases de mer avec une corne (commerce maritime)
    std::array<Island, kMaxIslands> islands{};  // indexé par identifiant (la case 0 est vide)
    std::vector<IslandId> island_ids;           // identifiants présents, croissants
    std::vector<std::pair<Hex, IslandId>> land;  // case de terre -> île, triée par case
    std::vector<std::pair<PlayerId, SeaIndex>> fleets;  // flottes de départ
    std::vector<std::pair<PlayerId, IslandId>> armies;  // armées de départ

    // Voisinages précalculés (`build_masks`) : les parcours du plateau se font en opérations sur bits.
    std::array<std::uint64_t, kMaxSea> sea_near{};      // cases de mer voisines (bit = SeaIndex)
    std::array<std::uint16_t, kMaxSea> sea_islands{};   // îles voisines de la case (bit = IslandId)
    std::array<std::uint64_t, kMaxIslands> island_shore{};  // cases de mer voisines de l'île
    // voisines de mer d'une case, dans l'ordre de `Hex::neighbors` (`kNoSea` : ce n'est pas de la mer)
    std::array<std::array<SeaIndex, 6>, kMaxSea> sea_adj{};

    /// Remplit les masques ci-dessus ; à appeler une fois les cases et les îles connues.
    void build_masks();

    [[nodiscard]] std::optional<SeaIndex> sea_index(Hex hex) const noexcept;
    [[nodiscard]] IslandId island_at(Hex hex) const noexcept;  // 0 si ce n'est pas de la terre
};

}  // namespace iraklia
