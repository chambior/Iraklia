#pragma once

// Game state: a flat struct, trivially copyable, with no pointer or allocation.
// Copying a state = copying a few hundred bytes; that is what the search does.
//
// Design rules:
//  - everything is addressed by index (player, island, sea hex); the board lives apart (`Board`);
//  - no padding bytes (checked by static_assert): bytewise equality and hashing are exact;
//  - the rest of the code accesses the state only through these fields and the functions of
//    `engine.hpp`, so that a more compact representation stays possible without touching the bots.

#include <array>
#include <cstdint>
#include <type_traits>

#include "iraklia/small_vec.hpp"
#include "iraklia/types.hpp"

namespace iraklia {

struct PlayerState {
    std::uint16_t gold = 0;
    std::uint8_t priests = 0;
    std::uint8_t philosophers = 0;
    std::uint8_t temples_used = 0;  // Temple discounts used this round (Rules::temple_once_per_cycle)
    std::uint8_t reserved = 0;      // spare byte (always 0): no implicit padding
    friend constexpr bool operator==(const PlayerState&, const PlayerState&) = default;
};

/// A player's fleets or troops on a hex: (owner, count) in one byte.
class UnitStack {
public:
    constexpr UnitStack() = default;
    constexpr UnitStack(PlayerId owner, std::uint8_t count)
        : raw_(static_cast<std::uint8_t>((owner << 5) | count)) {}

    [[nodiscard]] constexpr PlayerId owner() const noexcept {
        return static_cast<PlayerId>(raw_ >> 5);
    }
    [[nodiscard]] constexpr std::uint8_t count() const noexcept {
        return static_cast<std::uint8_t>(raw_ & 0x1F);
    }
    [[nodiscard]] constexpr bool empty() const noexcept { return raw_ == 0; }

    friend constexpr bool operator==(const UnitStack&, const UnitStack&) = default;

private:
    std::uint8_t raw_ = 0;
};

struct Bid {
    PlayerId player = 0;  // 0 = no offering on this god
    std::uint8_t amount = 0;
    friend constexpr bool operator==(const Bid&, const Bid&) = default;
};

/// Displaced player who must bid on another god (`player == 0`: nobody).
struct Displaced {
    PlayerId player = 0;
    God god = God::apollo;
    std::uint8_t amount = 0;
    friend constexpr bool operator==(const Displaced&, const Displaced&) = default;
};

/// Place in the action order: (player, god they play).
struct ActionSlot {
    PlayerId player = 0;
    God god = God::apollo;
    friend constexpr bool operator==(const ActionSlot&, const ActionSlot&) = default;
};

struct TurnState {
    std::uint8_t recruited = 0;
    std::uint8_t temple_discount_used = 0;
    friend constexpr bool operator==(const TurnState&, const TurnState&) = default;
};

enum class BattleKind : std::uint8_t { none, sea, land };

/// Ongoing battle (next milestone). `where`: sea hex index, or island id.
struct Battle {
    BattleKind kind = BattleKind::none;
    std::uint8_t where = 0;
    PlayerId attacker = 0;
    std::uint8_t attackers = 0;
    PlayerId defender = 0;
    PlayerId deciding = 0;  // player who must choose: retreat or fight; 0 = nobody
    friend constexpr bool operator==(const Battle&, const Battle&) = default;
};

struct Figurine {
    Creature creature = Creature::none;
    PlayerId player = 0;
    IslandId island = 0;
    friend constexpr bool operator==(const Figurine&, const Figurine&) = default;
};

struct State {
    std::array<PlayerState, kMaxPlayers> players{};
    std::uint16_t cycle = 0;

    std::uint8_t player_count = 0;
    Phase phase = Phase::offerings;

    std::array<PlayerId, kMaxIslands> island_owner{};  // 0 = neutral
    std::array<std::array<Building, kMaxSlots>, kMaxIslands> buildings{};
    std::array<std::uint8_t, kMaxIslands> extra_prosperity{};
    std::array<UnitStack, kMaxSea> fleets{};
    std::array<UnitStack, kMaxIslands> troops{};

    SmallVec<PlayerId, kMaxPlayers> turn_order{};  // offering order of the round
    std::array<Creature, kTrackSlots> creature_track{Creature::none, Creature::none, Creature::none};
    SmallVec<Creature, kCreatureCount> creature_draw{};
    SmallVec<Creature, kCreatureCount> creature_discard{};
    SmallVec<God, 4> gods_visible{};
    SmallVec<God, 4> gods_hidden{};

    std::array<Bid, kGodCount> bids{};  // indexed by God (Apollo is never in it)
    SmallVec<PlayerId, kMaxPlayers> apollo_order{};
    std::uint8_t bid_cursor = 0;
    Displaced displaced{};
    SmallVec<ActionSlot, kMaxPlayers> action_order{};
    std::uint8_t action_cursor = 0;
    TurnState turn{};

    Battle battle{};
    SmallVec<Figurine, 4> figurines{};
    SeaIndex kraken = kNoSea;
    std::uint8_t winners = 0;  // bit mask: bit (player - 1)
    /// Player who must found a Metropolis after a conquest (`FoundMetropolis`); 0 = nobody.
    /// While it is set, no other action is accepted.
    PlayerId pending_metropolis = 0;
    /// Player who must buy all the remaining creatures on the track after taking a last island
    /// (docs/derniere-ile.md §6.2); 0 = nobody. While it is set, that player can only buy.
    PlayerId pending_clear_track = 0;
    /// Player who took a last island during this turn: their following actions, until the end of their
    /// turn, must keep the proof that the game ends (§7); 0 = nobody.
    PlayerId last_island_attacker = 0;
    std::uint8_t reserved = 0;  // spare byte (always 0): the size stays even, with no implicit padding

    friend constexpr bool operator==(const State&, const State&) = default;

    [[nodiscard]] constexpr PlayerState& player(PlayerId id) { return players[id - 1]; }
    [[nodiscard]] constexpr const PlayerState& player(PlayerId id) const { return players[id - 1]; }
};

static_assert(std::is_trivially_copyable_v<State>);
static_assert(std::has_unique_object_representations_v<State>,
              "the state must contain no padding bytes");
static_assert(sizeof(State) <= 512, "the state must stay small: it is copied on every move");

}  // namespace iraklia
