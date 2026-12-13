#include "iraklia/legal.hpp"

#include <algorithm>
#include <bit>
#include <optional>
#include <span>

#include "iraklia/engine.hpp"
#include "iraklia/queries.hpp"
#include "iraklia/rng.hpp"
#include "iraklia/sink.hpp"

namespace iraklia {

PlayerId current_player(const State& state) {
    if (state.phase == Phase::finished) return 0;
    if (state.pending_metropolis != 0) return state.pending_metropolis;  // Métropole due après une conquête
    if (state.phase == Phase::offerings) {
        if (state.displaced.player != 0) return state.displaced.player;
        return state.bid_cursor < state.turn_order.size() ? state.turn_order[state.bid_cursor] : PlayerId{0};
    }
    if (state.battle.kind != BattleKind::none) return state.battle.deciding;
    return state.action_cursor < state.action_order.size() ? state.action_order[state.action_cursor].player
                                                           : PlayerId{0};
}

namespace {

constexpr std::array<Building, 4> kBasicBuildings{Building::port, Building::fortress, Building::temple,
                                                   Building::university};
constexpr unsigned kFleetSteps = 3;  // pas d'un déplacement de Poséidon

constexpr Building god_building(God god) noexcept {
    switch (god) {
        case God::poseidon: return Building::port;
        case God::ares: return Building::fortress;
        case God::zeus: return Building::temple;
        case God::athena: return Building::university;
        case God::apollo: break;
    }
    return Building::none;
}

constexpr std::uint64_t bit(std::size_t index) noexcept { return std::uint64_t{1} << index; }

using Buildings = std::array<std::array<Building, kMaxSlots>, kMaxIslands>;

/// Plus courts chemins depuis une case de mer : file d'attente et pères, dans l'ordre du moteur
/// Python (`reachable_in`), pour produire les mêmes chemins.
struct Reach {
    std::array<SeaIndex, kMaxSea> parent{};
    std::array<std::uint8_t, kMaxSea> depth{};
    std::array<SeaIndex, kMaxSea> queue{};  // la case de départ, puis les cases atteintes
    std::size_t reached = 0;                // nombre de cases atteintes, départ exclu
};

class Generator {
public:
    Generator(const Board& board, const State& state, PlayerId player, ActionList& out)
        : board_(board), state_(state), player_(player), out_(out) {
        for (const IslandId island : board.island_ids) {
            if (state.island_owner[island] != player) continue;
            owned_.push_back(island);
            owned_mask_ = static_cast<std::uint16_t>(owned_mask_ | (1U << island));
        }
        for (std::size_t cell = 0; cell < board.sea.size(); ++cell) {
            const UnitStack stack = state.fleets[cell];
            if (stack.empty()) continue;
            (stack.owner() == player ? mine_ : enemy_) |= bit(cell);
        }
    }

    void run() {
        if (state_.pending_metropolis != 0) {  // seule la Métropole due est permise
            completions(state_.buildings, [&](IslandId metropolis, const SmallVec<SlotRef, 4>& remove) {
                try_push(FoundMetropolis{player_, metropolis, remove});
            });
        } else if (state_.phase == Phase::offerings) {
            bids();
        } else if (state_.battle.kind != BattleKind::none) {
            battle();
        } else {
            turn();
        }
    }

private:
    const Board& board_;
    const State& state_;
    PlayerId player_;
    ActionList& out_;
    Pcg32Rng rng_{0};   // `apply` ne s'en sert que pour les dés ; on jette le résultat
    SmallVec<IslandId, kMaxIslands> owned_{};
    std::uint16_t owned_mask_ = 0;  // bit = identifiant d'île
    std::uint64_t mine_ = 0;   // cases de mer où le joueur a des flottes
    std::uint64_t enemy_ = 0;  // cases de mer où un adversaire en a

    template <class P>
    void try_push(const P& payload) {
        const Action action = Action::make(payload);
        State probe = state_;
        NullSink sink;
        if (apply(board_, probe, action, rng_, sink) == ErrorCode::ok) out_.push(action);
    }

    // --- offrandes et combats -----------------------------------------------------------------

    void bids() {
        const PlayerState& me = state_.player(player_);
        try_push(PlaceBid{player_, God::apollo, 0});
        const unsigned cap = board_.rules.bid_cap != 0 ? board_.rules.bid_cap : kMaxBid;
        const unsigned most = std::min<unsigned>(cap, unsigned{me.gold} + me.priests);
        for (const God god : state_.gods_visible) {
            const Bid& taken = state_.bids[static_cast<std::size_t>(god)];
            const unsigned first = taken.player != 0 ? taken.amount + 1U : 1U;
            for (unsigned amount = first; amount <= most; ++amount) {
                try_push(PlaceBid{player_, god, static_cast<std::uint8_t>(amount)});
            }
        }
    }

    void battle() {
        try_push(Stand{player_});
        const Battle& fight = state_.battle;
        if (fight.kind == BattleKind::sea) {
            for (const SeaIndex next : board_.sea_adj[fight.where]) {
                if (next != kNoSea) try_push(Retreat{player_, next, 0});
            }
            return;
        }
        for (const IslandId island : board_.island_ids) try_push(Retreat{player_, kNoSea, island});
    }

    // --- tour d'actions -----------------------------------------------------------------------

    void turn() {
        const God god = state_.action_order[state_.action_cursor].god;
        try_push(EndTurn{player_, 0});
        for (const IslandId island : owned_) try_push(EndTurn{player_, island});  // Apollon : `apply` tranche
        if (god == God::apollo) return;
        switch (god) {
            case God::poseidon: poseidon(); break;
            case God::ares: ares(); break;
            case God::zeus:
                try_push(RecruitPriests{player_, 1});
                for (std::uint8_t slot = 0; slot < kTrackSlots; ++slot) try_push(ReplaceCreature{player_, slot});
                break;
            default:  // Athéna : le 4e Philosophe devient une Métropole, île à indiquer
                try_push(RecruitPhilosophers{player_, 1, {}});
                for (const IslandId island : owned_) try_push(RecruitPhilosophers{player_, 1, {island}});
                break;
        }
        builds(god);
        creatures();
    }

    void poseidon() {
        for (std::size_t cell = 0; cell < board_.sea.size(); ++cell) {
            if ((board_.sea_islands[cell] & owned_mask_) != 0) {
                try_push(RecruitFleets{player_, {static_cast<SeaIndex>(cell)}});
            }
        }
        fleet_moves(kFleetSteps, [&](SeaIndex origin, std::uint8_t count, std::span<const SeaIndex> path) {
            MoveFleets move{player_, origin, count, {}};
            for (const SeaIndex cell : path) move.steps.push_back(FleetStep{cell, 0, 0});
            try_push(move);
        });
    }

    void ares() {
        for (const IslandId island : owned_) try_push(RecruitTroops{player_, {island}});
        for (const IslandId origin : board_.island_ids) {
            const UnitStack army = state_.troops[origin];
            if (army.empty() || army.owner() != player_) continue;
            const std::uint16_t reachable = reachable_islands(board_, state_, player_, origin);
            for (const IslandId destination : board_.island_ids) {
                if (((reachable >> destination) & 1U) == 0) continue;
                for (std::uint8_t count = 1; count <= army.count(); ++count) {
                    try_push(MoveTroops{player_, origin, destination, count});
                }
            }
        }
    }

    // --- déplacements de flottes --------------------------------------------------------------

    void reach(SeaIndex start, unsigned max_steps, Reach& r) const {
        std::uint64_t seen = bit(start);
        std::uint64_t wall = state_.kraken == kNoSea ? 0 : bit(state_.kraken);
        if (board_.rules.polyphemus_blocks_passage) wall |= forbidden_seas(board_, state_);  // pas de passage
        r.depth[start] = 0;
        r.queue[0] = start;
        std::size_t head = 0, tail = 1;
        while (head < tail) {
            const SeaIndex cur = r.queue[head++];
            if (r.depth[cur] >= max_steps || (cur != start && (enemy_ & bit(cur)) != 0)) continue;
            for (const SeaIndex next : board_.sea_adj[cur]) {
                if (next == kNoSea || ((seen | wall) & bit(next)) != 0) continue;
                seen |= bit(next);
                r.parent[next] = cur;
                r.depth[next] = static_cast<std::uint8_t>(r.depth[cur] + 1);
                r.queue[tail++] = next;
            }
        }
        r.reached = tail - 1;
    }

    /// Chaque déplacement possible des flottes du joueur : `emit(origin, count, chemin)`.
    template <class F>
    void fleet_moves(unsigned max_steps, F&& emit) const {
        Reach r;
        for (std::uint64_t cells = mine_; cells != 0; cells &= cells - 1) {
            const auto origin = static_cast<SeaIndex>(std::countr_zero(cells));
            reach(origin, max_steps, r);
            const std::uint8_t fleets = state_.fleets[origin].count();
            for (std::size_t i = 1; i <= r.reached; ++i) {
                std::array<SeaIndex, kSylphMoves> path{};
                const std::size_t length = r.depth[r.queue[i]];
                SeaIndex cell = r.queue[i];
                for (std::size_t k = length; k > 0; --k, cell = r.parent[cell]) path[k - 1] = cell;
                for (std::uint8_t count = 1; count <= fleets; ++count) {
                    emit(origin, count, std::span<const SeaIndex>(path.data(), length));
                }
            }
        }
    }

    // --- bâtiments ----------------------------------------------------------------------------

    [[nodiscard]] bool slot_is_free(IslandId island, unsigned slot) const {
        const auto& slots = state_.buildings[island];
        if (slot >= board_.islands[island].size || slots[slot] != Building::none) return false;
        return !(slot == 1 && slots[0] == Building::metropolis);
    }

    /// Une fois `after` posé : si les 4 types sont réunis, une Métropole se crée sur l'une des îles
    /// du joueur et un bâtiment de chaque type est retiré ; `emit(île, retraits)` pour chaque choix.
    template <class F>
    void completions(const Buildings& after, F&& emit) const {
        std::array<SmallVec<SlotRef, kMaxIslands * kMaxSlots>, 4> sites{};
        for (std::size_t kind = 0; kind < kBasicBuildings.size(); ++kind) {
            for (const IslandId island : owned_) {
                for (std::size_t slot = 0; slot < kMaxSlots; ++slot) {
                    if (after[island][slot] == kBasicBuildings[kind]) {
                        sites[kind].push_back(SlotRef{island, static_cast<std::uint8_t>(slot)});
                    }
                }
            }
        }
        if (std::ranges::any_of(sites, [](const auto& found) { return found.empty(); })) {
            emit(IslandId{0}, SmallVec<SlotRef, 4>{});
            return;
        }
        const bool unique = std::ranges::all_of(sites, [](const auto& found) { return found.size() == 1; });
        for (const IslandId island : owned_) {
            if (unique) {
                emit(island, SmallVec<SlotRef, 4>{});
                continue;
            }
            for (const SlotRef a : sites[0]) {
                for (const SlotRef b : sites[1]) {
                    for (const SlotRef c : sites[2]) {
                        for (const SlotRef d : sites[3]) emit(island, SmallVec<SlotRef, 4>{a, b, c, d});
                    }
                }
            }
        }
    }

    void builds(God god) {
        const Building building = god_building(god);
        for (const IslandId island : owned_) {
            for (std::uint8_t slot = 0; slot < board_.islands[island].size; ++slot) {
                if (!slot_is_free(island, slot)) continue;
                Buildings after = state_.buildings;
                after[island][slot] = building;
                completions(after, [&](IslandId metropolis, const SmallVec<SlotRef, 4>& remove) {
                    try_push(Build{player_, island, slot, metropolis, remove});
                });
            }
        }
    }

    // --- créatures ----------------------------------------------------------------------------

    void creatures() {
        const unsigned gold = state_.player(player_).gold;
        for (std::uint8_t slot = 0; slot < kTrackSlots; ++slot) {
            const Creature creature = state_.creature_track[slot];
            if (creature == Creature::none || creature_cost(board_, state_, player_, slot) > gold) continue;
            effects(creature, [&](const auto& effect) { try_push(BuyCreature{player_, slot, Effect::make(effect)}); });
            try_push(BuyCreature{player_, slot, Effect::make(NoEffect{})});  // sans effet : seulement si impossible
        }
    }

    /// Les effets de `creature` à essayer ; la Chimère copie ceux d'une carte de la défausse.
    template <class F>
    void effects(Creature creature, F&& out) {
        if (creature != Creature::chimera) {
            basic_effects(creature, out);
            return;
        }
        std::uint32_t picked = 0;
        for (const Creature pick : state_.creature_discard) {
            if (pick == Creature::chimera || ((picked >> static_cast<unsigned>(pick)) & 1U) != 0) continue;
            picked |= 1U << static_cast<unsigned>(pick);
            basic_effects(pick, [&](const auto& effect) { out(ChimeraEffect{pick, BasicEffect::make(effect)}); });
            out(ChimeraEffect{pick, BasicEffect::make(NoEffect{})});  // carte copiée sans effet possible
        }
    }

    template <class F>
    void basic_effects(Creature creature, F&& out) {
        switch (creature) {
            case Creature::siren:
                for (std::uint64_t cells = enemy_; cells != 0; cells &= cells - 1) {
                    const auto cell = static_cast<SeaIndex>(std::countr_zero(cells));
                    if (state_.fleets[cell].count() != 1) continue;  // seulement une flotte isolée
                    out(SirenEffect{cell, kNoSea});
                    for (std::uint64_t own = mine_; own != 0; own &= own - 1) {
                        out(SirenEffect{cell, static_cast<SeaIndex>(std::countr_zero(own))});
                    }
                }
                break;
            case Creature::pegasus:
                for (const IslandId origin : board_.island_ids) {
                    const UnitStack army = state_.troops[origin];
                    if (army.empty() || army.owner() != player_) continue;
                    for (const IslandId destination : board_.island_ids) {
                        if (destination == origin) continue;
                        for (std::uint8_t count = 1; count <= army.count(); ++count) {
                            out(PegasusEffect{origin, destination, count});
                        }
                    }
                }
                break;
            case Creature::giant:
                for (const IslandId island : board_.island_ids) {
                    for (std::uint8_t slot = 0; slot < kMaxSlots; ++slot) {
                        const Building built = state_.buildings[island][slot];
                        if (built != Building::none && built != Building::metropolis) out(GiantEffect{island, slot});
                    }
                }
                break;
            case Creature::cyclops: cyclops(out); break;
            case Creature::sphinx:
                for (std::uint64_t cells = mine_; cells != 0; cells &= cells - 1) {
                    out(SphinxEffect{{static_cast<SeaIndex>(std::countr_zero(cells))}, {}, 0, 0});
                }
                for (const IslandId island : board_.island_ids) {
                    if (state_.troops[island].owner() == player_) out(SphinxEffect{{}, {island}, 0, 0});
                }
                out(SphinxEffect{{}, {}, 1, 0});
                out(SphinxEffect{{}, {}, 0, 1});
                break;
            case Creature::harpy:
                for (const IslandId island : board_.island_ids) {
                    const UnitStack army = state_.troops[island];
                    if (!army.empty()) out(HarpyEffect{island});  // 1.0.4 : les siennes aussi (le moteur tranche)
                }
                break;
            case Creature::griffin:
                for (PlayerId other = 1; other <= state_.player_count; ++other) {
                    if (other != player_) out(GriffinEffect{other});
                }
                break;
            case Creature::fates: out(FatesEffect{}); break;
            case Creature::satyr:
                for (PlayerId other = 1; other <= state_.player_count; ++other) {
                    if (other == player_) continue;
                    out(SatyrEffect{other, 0});
                    for (const IslandId island : owned_) out(SatyrEffect{other, island});
                }
                break;
            case Creature::dryad:
                for (PlayerId other = 1; other <= state_.player_count; ++other) {
                    if (other != player_) out(DryadEffect{other});
                }
                break;
            case Creature::sylph:  // un seul groupe, mené case par case le long d'un plus court chemin
                fleet_moves(static_cast<unsigned>(kSylphMoves),
                            [&](SeaIndex origin, std::uint8_t count, std::span<const SeaIndex> path) {
                                SylphEffect sylph;
                                if (board_.rules.zephyr_jump) {  // variante : un seul déplacement
                                    sylph.moves.push_back(SylphMove{origin, path.back(), count});
                                    out(sylph);
                                    return;
                                }
                                SeaIndex from = origin;
                                for (const SeaIndex cell : path) {
                                    sylph.moves.push_back(SylphMove{from, cell, count});
                                    from = cell;
                                }
                                out(sylph);
                            });
                break;
            case Creature::minotaur:
            case Creature::medusa:
            case Creature::chiron:
                for (const IslandId island : board_.island_ids) out(FigurineEffect{creature, island});
                break;
            case Creature::polyphemus:
                for (const IslandId island : board_.island_ids) {
                    if (const auto effect = polyphemus(island)) out(*effect);
                }
                break;
            case Creature::kraken: kraken(out); break;
            case Creature::chimera:  // jamais ici : `effects` s'en charge
            case Creature::none: break;
        }
    }

    template <class F>
    void cyclops(F&& out) {
        for (const IslandId island : owned_) {
            for (std::uint8_t slot = 0; slot < kMaxSlots; ++slot) {
                const Building current = state_.buildings[island][slot];
                if (std::ranges::find(kBasicBuildings, current) == kBasicBuildings.end()) continue;
                for (const Building building : kBasicBuildings) {
                    if (building == current) continue;
                    Buildings after = state_.buildings;
                    after[island][slot] = building;
                    completions(after, [&](IslandId metropolis, const SmallVec<SlotRef, 4>& remove) {
                        out(CyclopsEffect{island, slot, building, metropolis, remove});
                    });
                }
            }
        }
    }

    /// Pose la figurine, puis repousse chaque flotte du rivage vers la première case voisine libre
    /// (détruite s'il n'y en a pas). Rien n'est repoussé si une autre figurine annule celle-ci.
    [[nodiscard]] std::optional<PolyphemusEffect> polyphemus(IslandId island) const {
        PolyphemusEffect effect{island, {}};
        if (!board_.rules.figurines_coexist &&
            std::ranges::any_of(state_.figurines, [&](const Figurine& f) { return f.island == island; })) {
            return effect;
        }
        const std::uint64_t shore = board_.island_shore[island];
        const std::uint64_t forbidden = polyphemus_shore(board_, state_) | shore |
                                        (state_.kraken == kNoSea ? 0 : bit(state_.kraken));
        std::array<UnitStack, kMaxSea> fleets = state_.fleets;
        std::uint64_t occupied = 0;
        for (std::uint64_t cells = shore; cells != 0; cells &= cells - 1) {
            const auto cell = static_cast<std::size_t>(std::countr_zero(cells));
            if (!fleets[cell].empty()) occupied |= bit(cell);
        }
        if (static_cast<std::size_t>(std::popcount(occupied)) > decltype(effect.pushes)::capacity()) {
            return std::nullopt;  // trop de cases à repousser pour être décrites
        }
        for (std::uint64_t cells = occupied; cells != 0; cells &= cells - 1) {
            const auto origin = static_cast<SeaIndex>(std::countr_zero(cells));
            const UnitStack stack = fleets[origin];
            fleets[origin] = UnitStack{};
            SeaIndex destination = kNoSea;
            for (const SeaIndex next : board_.sea_adj[origin]) {
                if (next == kNoSea || (forbidden & bit(next)) != 0) continue;
                if (fleets[next].empty() || fleets[next].owner() == stack.owner()) {
                    destination = next;
                    break;
                }
            }
            if (destination != kNoSea) {
                fleets[destination] = UnitStack{
                    stack.owner(), static_cast<std::uint8_t>(fleets[destination].count() + stack.count())};
            }
            effect.pushes.push_back(Push{origin, destination});
        }
        return effect;
    }

    /// Le Kraken se pose sur une flotte adverse et avance sur jusqu'à deux autres, voisines.
    template <class F>
    void kraken(F&& out) {
        for (std::uint64_t starts = enemy_; starts != 0; starts &= starts - 1) {
            const auto start = static_cast<SeaIndex>(std::countr_zero(starts));
            out(KrakenEffect{start, {}});
            for (const SeaIndex first : board_.sea_adj[start]) {
                if (first == kNoSea || (enemy_ & bit(first)) == 0) continue;
                out(KrakenEffect{start, {first}});
                for (const SeaIndex second : board_.sea_adj[first]) {
                    if (second == kNoSea || second == start || (enemy_ & bit(second)) == 0) continue;
                    out(KrakenEffect{start, {first, second}});
                }
            }
        }
    }
};

}  // namespace

void legal_actions(const Board& board, const State& state, ActionList& out) {
    out.clear();
    const PlayerId player = current_player(state);
    if (player == 0) return;
    Generator(board, state, player, out).run();
}

}  // namespace iraklia
