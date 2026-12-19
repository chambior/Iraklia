#pragma once

// Actions: a 64-byte tagged value type (one cache line), trivially copyable.
// Parameter lists (hexes, islands...) have a known maximum capacity: no allocation.

#include <cstdint>

#include "iraklia/small_vec.hpp"
#include "iraklia/tagged.hpp"
#include "iraklia/types.hpp"

namespace iraklia {

enum class ActionKind : std::uint8_t {
    place_bid,
    end_turn,
    recruit_fleets,
    recruit_troops,
    recruit_priests,
    recruit_philosophers,
    build,
    move_fleets,
    move_troops,
    retreat,
    stand,
    buy_creature,
    replace_creature,
    found_metropolis,
};

/// Bid on a god (`amount` is 0 for Apollo, who is free).
struct PlaceBid {
    static constexpr ActionKind kind = ActionKind::place_bid;
    PlayerId player = 0;
    God god = God::apollo;
    std::uint8_t amount = 0;
};

/// End one's action turn. Apollo's first player names the island to bless (`apollo_island`,
/// 0 for none).
struct EndTurn {
    static constexpr ActionKind kind = ActionKind::end_turn;
    PlayerId player = 0;
    IslandId apollo_island = 0;
};

/// Poseidon: one fleet per given sea hex (at most 4 per turn).
struct RecruitFleets {
    static constexpr ActionKind kind = ActionKind::recruit_fleets;
    PlayerId player = 0;
    SmallVec<SeaIndex, 4> seas{};  // `kNoSea`: a hex that is not sea (rejected)
};

/// Ares: one troop per given island (at most 4 per turn).
struct RecruitTroops {
    static constexpr ActionKind kind = ActionKind::recruit_troops;
    PlayerId player = 0;
    SmallVec<IslandId, 4> islands{};
};

/// Zeus: Priests (at most 2 per turn).
struct RecruitPriests {
    static constexpr ActionKind kind = ActionKind::recruit_priests;
    PlayerId player = 0;
    std::uint8_t count = 0;
};

/// Athena: Philosophers (at most 2 per turn). Every 4th becomes a Metropolis: one island to
/// name for each.
struct RecruitPhilosophers {
    static constexpr ActionKind kind = ActionKind::recruit_philosophers;
    PlayerId player = 0;
    std::uint8_t count = 0;
    SmallVec<IslandId, 2> metropolis_islands{};
};

/// Building slot: island and slot number.
struct SlotRef {
    IslandId island = 0;
    std::uint8_t slot = 0;
};

/// Build the god's building (2 gold). If the 4 types are gathered, a Metropolis is created on
/// `metropolis_island` and one building of each type is removed; `remove` says which ones when
/// a type exists in several copies (empty, or 4 slots).
struct Build {
    static constexpr ActionKind kind = ActionKind::build;
    PlayerId player = 0;
    IslandId island = 0;
    std::uint8_t slot = 0;
    IslandId metropolis_island = 0;  // 0: none
    SmallVec<SlotRef, 4> remove{};
};

/// One step of the fleet group. On arrival: pick up `pickup` friendly fleets that are there, then
/// leave `drop` fleets behind.
struct FleetStep {
    SeaIndex to = 0;
    std::uint8_t pickup = 0;
    std::uint8_t drop = 0;
};

/// Poseidon: `count` fleets leave `origin` and advance at most 3 hexes (1 gold).
struct MoveFleets {
    static constexpr ActionKind kind = ActionKind::move_fleets;
    PlayerId player = 0;
    SeaIndex origin = 0;
    std::uint8_t count = 0;
    SmallVec<FleetStep, 3> steps{};
};

/// Ares: `count` troops from one island to another, linked by a chain of friendly fleets (1 gold).
struct MoveTroops {
    static constexpr ActionKind kind = ActionKind::move_troops;
    PlayerId player = 0;
    IslandId origin = 0;
    IslandId destination = 0;
    std::uint8_t count = 0;
};

/// Leave the battle: to a neighbouring sea hex (sea battle, `sea`) or an island linked by friendly
/// fleets (land battle, `island`). The other field keeps its "none" value.
struct Retreat {
    static constexpr ActionKind kind = ActionKind::retreat;
    PlayerId player = 0;
    SeaIndex sea = kNoSea;
    IslandId island = 0;
};

/// Refuse to retreat: the battle goes on.
struct Stand {
    static constexpr ActionKind kind = ActionKind::stand;
    PlayerId player = 0;
};

// --- creatures -----------------------------------------------------------------------------
// Each creature has its own effect parameters (a small named struct). An effect is a tagged
// value type, like actions: `BasicEffect` (all but the Chimera) and `Effect` (plus the
// Chimera: it copies the effect of a card from the discard pile, so it contains one).

enum class EffectKind : std::uint8_t {
    fates, siren, pegasus, giant, cyclops, sphinx, harpy, griffin, satyr, dryad, sylph, chimera,
    figurine, polyphemus, kraken, nothing,
};

/// Purchase without effect (rules 1.0.4, `Rules::mandatory_effects`): accepted for any card, but only
/// if its effect is impossible, or optional (Sphinx, Zephyr). A possible effect is mandatory (FAQ
/// reviewed by the author). Inside a Chimera: the copied card has no possible effect. On its own, for a
/// Chimera: the discard pile is empty.
struct NoEffect {
    static constexpr EffectKind kind = EffectKind::nothing;
    std::uint8_t reserved = 0;
};

/// The Fates: the player collects their income. No parameter.
struct FatesEffect {
    static constexpr EffectKind kind = EffectKind::fates;
    std::uint8_t reserved = 0;
};

/// Siren: removes an isolated enemy fleet; if the reserve is empty, `take_from` gives one up.
struct SirenEffect {
    static constexpr EffectKind kind = EffectKind::siren;
    SeaIndex target = 0;
    SeaIndex take_from = kNoSea;  // kNoSea: none; kBadSea: a hex that is not sea
};

/// Pegasus: troops go from one island to another without a fleet chain.
struct PegasusEffect {
    static constexpr EffectKind kind = EffectKind::pegasus;
    IslandId origin = 0;
    IslandId destination = 0;
    std::uint8_t count = 0;
};

/// Giant: destroys a building (not a Metropolis).
struct GiantEffect {
    static constexpr EffectKind kind = EffectKind::giant;
    IslandId island = 0;
    std::uint8_t slot = 0;
};

/// Cyclops: replaces one of the player's buildings with another type (Metropolis possible, as `Build`).
struct CyclopsEffect {
    static constexpr EffectKind kind = EffectKind::cyclops;
    IslandId island = 0;
    std::uint8_t slot = 0;
    Building building = Building::none;
    IslandId metropolis_island = 0;
    SmallVec<SlotRef, 4> remove{};
};

/// Sphinx: sells back tokens, 2 gold each. Python accepts lists of any length; we stop at
/// 8 fleets and 8 troops (the in-game maximum).
struct SphinxEffect {
    static constexpr EffectKind kind = EffectKind::sphinx;
    SmallVec<SeaIndex, 8> fleets{};
    SmallVec<IslandId, 8> troops{};
    std::uint8_t priests = 0;
    std::uint8_t philosophers = 0;
};

/// Harpy: removes a troop from an island (rules 1.0.4: including one's own; before: an enemy one).
struct HarpyEffect {
    static constexpr EffectKind kind = EffectKind::harpy;
    IslandId island = 0;
};

/// Griffin: steals half of a player's gold.
struct GriffinEffect {
    static constexpr EffectKind kind = EffectKind::griffin;
    PlayerId target = 0;
};

/// Satyr: steals a Philosopher (the 4th becomes a Metropolis: `metropolis_island`).
struct SatyrEffect {
    static constexpr EffectKind kind = EffectKind::satyr;
    PlayerId target = 0;
    IslandId metropolis_island = 0;
};

/// Dryad: steals a Priest.
struct DryadEffect {
    static constexpr EffectKind kind = EffectKind::dryad;
    PlayerId target = 0;
};

/// Sylph (Zephyr): up to 10 one-hex moves, played in one go. Each takes `count` of our ships from
/// a sea hex to a neighbouring hex; fleets, their number and the order are chosen freely, and a ship
/// already moved can move again. Entering an enemy fleet's hex starts a battle, which can only be
/// the last move.
struct SylphMove {
    SeaIndex from = 0;
    SeaIndex to = 0;
    std::uint8_t count = 0;
    friend constexpr bool operator==(const SylphMove&, const SylphMove&) = default;
};

inline constexpr std::size_t kSylphMoves = 10;

struct SylphEffect {
    static constexpr EffectKind kind = EffectKind::sylph;
    SmallVec<SylphMove, kSylphMoves> moves{};
};

/// Minotaur, Medusa or Chiron: the figurine is placed on the island of one's choice.
struct FigurineEffect {
    static constexpr EffectKind kind = EffectKind::figurine;
    Creature creature = Creature::none;
    IslandId island = 0;
};

/// Polyphemus: places the figurine then pushes the fleets off the shore, one destination hex for
/// each occupied hex (`kNoSea`: fleet destroyed, only if no move is possible).
/// No island has more than 9 neighbouring sea hexes on the current boards; 12 leaves some margin.
struct Push {
    SeaIndex origin = 0;
    SeaIndex destination = kNoSea;
    friend constexpr bool operator==(const Push&, const Push&) = default;
};

struct PolyphemusEffect {
    static constexpr EffectKind kind = EffectKind::polyphemus;
    IslandId island = 0;
    SmallVec<Push, 12> pushes{};
};

/// Kraken: places the monster at `start`, then moves it along `path` (1 gold per hex).
struct KrakenEffect {
    static constexpr EffectKind kind = EffectKind::kraken;
    SeaIndex start = 0;
    SmallVec<SeaIndex, 16> path{};
};

using BasicEffect = Tagged<EffectKind, 48, 1>;
using Effect = Tagged<EffectKind, 50, 1>;

/// Chimera: copies the effect of a creature from the discard pile (`pick`) with that creature's parameters.
/// The Chimera does not imitate itself, so the copied effect is never a Chimera.
struct ChimeraEffect {
    static constexpr EffectKind kind = EffectKind::chimera;
    Creature pick = Creature::none;
    BasicEffect effect{};
};

/// Buy the creature in track slot `slot` (0, 1, 2: 4, 3, 2 gold) and apply its effect.
struct BuyCreature {
    static constexpr ActionKind kind = ActionKind::buy_creature;
    PlayerId player = 0;
    std::uint8_t slot = 0;
    Effect effect{};
};

/// Zeus: 1 gold, discards a visible creature and replaces it from the draw pile.
struct ReplaceCreature {
    static constexpr ActionKind kind = ActionKind::replace_creature;
    PlayerId player = 0;
    std::uint8_t slot = 0;
};

/// Found the Metropolis owed after a conquest (`State::pending_metropolis`): the player took an
/// island and thereby owns the 4 building types. As for `Build`: the Metropolis is placed on
/// `metropolis_island` and one building of each type is removed; `remove` says which ones when
/// a type exists in several copies (empty, or 4 slots).
struct FoundMetropolis {
    static constexpr ActionKind kind = ActionKind::found_metropolis;
    PlayerId player = 0;
    IslandId metropolis_island = 0;
    SmallVec<SlotRef, 4> remove{};
};

using Action = Tagged<ActionKind, 64, 64>;
static_assert(sizeof(Action) == 64, "an action fits in one cache line");

}  // namespace iraklia
