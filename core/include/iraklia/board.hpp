#pragma once

// Board: immutable data, shared by all states of a game (the state does not copy it).
// Sea hexes are numbered once and for all (`SeaIndex`): the state addresses them by index,
// never by coordinates.

#include <array>
#include <bitset>
#include <compare>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "iraklia/types.hpp"

namespace iraklia {

/// Hexagonal cell (same coordinates as `hexgrid.py` and docs/board.md).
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
    std::uint8_t horns = 0;  // cornucopias (income)
    PlayerId owner = 0;      // starting owner, 0 if neutral
    std::uint8_t size = 0;   // number of hexes = number of building slots
    std::array<Hex, kMaxSlots> tiles{};
};

/// A game's rules: box components and variants (docs/rules.md §8). Defaults to the official rules;
/// JSON: `rules_to_json` / `rules_from_json` (json_io.hpp).
struct Rules {
    // Limited components (cards shared by all players); 0: no limit.
    // Default (1.0.9): no limit, the user chooses. Author's edition: 18 Priests, 17 Philosophers
    // (rules 1.0.1 to 1.0.8, and the `matériel limité` (limited components) variant).
    std::uint8_t priests = 0;
    std::uint8_t philosophers = 0;
    std::uint8_t bid_cap = 0;        // maximum offering; 0: no cap (official rule)
    bool chimera_reshuffle = true;   // the Chimera reshuffles draw and discard piles after use
    bool fleet_pickup = true;        // on the way, a fleet can pick up friendly fleets
    bool zephyr_jump = false;        // Zephyr: a single move of one fleet, up to 10 hexes
    // No fleet crosses a Polyphemus's shore (Legendary Edition; the base rulebook only says that no
    // fleet lands there). Variant (false): fleets cross it without stopping.
    bool polyphemus_blocks_passage = true;
    // Rule fix (not a variant: set by the rules version, so old games replay identically).
    bool figurines_until_first_turn = true;  // island figurine removed at the owner's 1st turn of the next round
    // Temple discount: once per Temple per round for a player (with 2 players, not once for each of their
    // two gods of the round); a captured Temple recharges, a Temple turned into a Metropolis does not.
    // Before 1.0.4: once per action turn.
    bool temple_once_per_cycle = true;
    // A player's last island (docs/derniere-ile.md): the attacker must have the Metropolis count right after the
    // conquest, including the Metropolis owed for the 4 types. Before 1.0.4: that one was forgotten.
    bool last_island_proof = true;
    // Creature effects (FAQ reviewed by the author): buying without the effect is allowed if the effect is
    // impossible, otherwise the effect is mandatory; Sphinx and Zephyr optional; Harpy on one's own troops.
    // Before 1.0.4: purchase refused without a target, Sphinx and Zephyr need at least one token or step,
    // Harpy on an enemy troop.
    bool mandatory_effects = true;
    // Variant (1.0.4): two island figurines on the same island both stay, instead of cancelling out
    // (official rule: both cards go to the discard pile).
    bool figurines_coexist = false;
    // Rule fix (1.0.8): the creature track refills from the cheapest slot to the dearest (the first card
    // drawn, or the first one after a reshuffle, goes to the cheapest free slot).
    // Before 1.0.8: from the dearest (4 gold) to the cheapest.
    bool refill_cheapest_first = true;
    // Fix (1.0.9): the map's starting positions (islands, armies, fleets of each seat) are drawn at random among
    // the players at the start of the game; the seat no longer fixes the position. Before 1.0.9: player N = start N.
    bool shuffle_starts = true;
    friend bool operator==(const Rules&, const Rules&) = default;
};
/// Rules of version 1.0.0 (test traces without a version): 16 Priests, unlimited Philosophers,
/// offering capped at 20, figurines removed at each of their owner's turns, Polyphemus's shore
/// crossable. The Zephyr of those versions (fleet moves with pick-up) is read back as one-hex
/// steps.
inline constexpr Rules kRules_1_0_0{16, 0, 20, true, true, false, false, false, false, false, false, false, false, false};
/// Rules of versions 1.0.1 and 1.0.2 (game logs without rules).
inline constexpr Rules kRules_1_0_2{18, 17, 20, true, true, false, false, false, false, false, false, false, false, false};
/// Rules of version 1.0.3: Temple discount once per action turn.
inline constexpr Rules kRules_1_0_3{18, 17, 0, true, true, false, true, true, false, false, false, false, false, false};
/// Rules of versions 1.0.4 to 1.0.7: creature track refilled from the 4-gold slot.
inline constexpr Rules kRules_1_0_4 = [] {
    Rules rules{};
    rules.priests = 18;
    rules.philosophers = 17;
    rules.refill_cheapest_first = false;
    rules.shuffle_starts = false;
    return rules;
}();
/// Rules of version 1.0.8: starts fixed by seat, 18 Priests and 17 Philosophers.
inline constexpr Rules kRules_1_0_8 = [] {
    Rules rules{};
    rules.priests = 18;
    rules.philosophers = 17;
    rules.shuffle_starts = false;
    return rules;
}();

struct Board {
    std::uint8_t players = 0;
    Rules rules{};  // not read from the map: set by the game (variants, old traces)
    std::vector<Hex> sea;               // sorted: the index is the SeaIndex
    std::bitset<kMaxSea> horns_at_sea;  // sea hexes with a cornucopia (sea trade)
    std::array<Island, kMaxIslands> islands{};  // indexed by id (slot 0 is empty)
    std::vector<IslandId> island_ids;           // ids present, ascending
    std::vector<std::pair<Hex, IslandId>> land;  // land hex -> island, sorted by hex
    std::vector<std::pair<PlayerId, SeaIndex>> fleets;  // starting fleets
    std::vector<std::pair<PlayerId, IslandId>> armies;  // starting armies

    // Precomputed neighbourhoods (`build_masks`): board traversals are done with bit operations.
    std::array<std::uint64_t, kMaxSea> sea_near{};      // neighbouring sea hexes (bit = SeaIndex)
    std::array<std::uint16_t, kMaxSea> sea_islands{};   // islands next to the hex (bit = IslandId)
    std::array<std::uint64_t, kMaxIslands> island_shore{};  // sea hexes next to the island
    // a hex's sea neighbours, in `Hex::neighbors` order (`kNoSea`: not sea)
    std::array<std::array<SeaIndex, 6>, kMaxSea> sea_adj{};

    /// Fills the masks above; call once the hexes and islands are known.
    void build_masks();

    [[nodiscard]] std::optional<SeaIndex> sea_index(Hex hex) const noexcept;
    [[nodiscard]] IslandId island_at(Hex hex) const noexcept;  // 0 if it is not land
};

}  // namespace iraklia
