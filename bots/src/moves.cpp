#include "iraklia/bots/moves.hpp"

#include <algorithm>
#include <array>
#include <bit>

#include "iraklia/engine.hpp"
#include "iraklia/queries.hpp"
#include "iraklia/rng.hpp"
#include "iraklia/sink.hpp"

namespace iraklia::bots {

namespace {

constexpr std::uint64_t bit(std::size_t cell) { return std::uint64_t{1} << cell; }

/// Recherche en profondeur sur l'ordre des poussées et leurs cases d'arrivée, bornée en nombre de nœuds.
struct PushSearch {
    const Board& board;
    PlayerId me;
    std::uint64_t forbidden;
    unsigned nodes = 0;
    static constexpr unsigned kMaxNodes = 4000;

    int best = -1000;
    SmallVec<Push, 12> best_pushes{};
    SmallVec<Push, 12> pushes{};

    void run(std::array<UnitStack, kMaxSea>& fleets, std::uint64_t left, int score) {
        if (++nodes > kMaxNodes) return;
        if (left == 0) {
            if (score > best) {
                best = score;
                best_pushes = pushes;
            }
            return;
        }
        // nos flottes d'abord : elles peuvent boucher les sorties des flottes adverses
        std::array<SeaIndex, 12> order{};
        std::size_t count = 0;
        for (const bool own : {true, false}) {
            for (std::uint64_t cells = left; cells != 0; cells &= cells - 1) {
                const auto cell = static_cast<SeaIndex>(std::countr_zero(cells));
                if ((fleets[cell].owner() == me) == own && count < order.size()) order[count++] = cell;
            }
        }
        for (std::size_t i = 0; i < count; ++i) {
            const SeaIndex origin = order[i];
            const UnitStack moving = fleets[origin];
            fleets[origin] = UnitStack{};
            bool moved = false;
            for (std::uint64_t near = board.sea_near[origin] & ~forbidden; near != 0; near &= near - 1) {
                const auto to = static_cast<SeaIndex>(std::countr_zero(near));
                if (!fleets[to].empty() && fleets[to].owner() != moving.owner()) continue;
                moved = true;
                const UnitStack before = fleets[to];
                fleets[to] = UnitStack(moving.owner(), static_cast<std::uint8_t>(before.count() + moving.count()));
                pushes.push_back(Push{origin, to});
                run(fleets, left & ~bit(origin), score);
                pushes.erase(pushes.size() - 1);
                fleets[to] = before;
            }
            if (!moved) {  // coincée : détruite
                const int lost = static_cast<int>(moving.count());
                pushes.push_back(Push{origin, kNoSea});
                run(fleets, left & ~bit(origin), score + (moving.owner() == me ? -lost : lost));
                pushes.erase(pushes.size() - 1);
            }
            fleets[origin] = moving;
            if (nodes > kMaxNodes) return;
        }
    }
};

}  // namespace

PolyphemusEffect best_polyphemus(const Board& board, const State& state, PlayerId player, IslandId island,
                                 int& destroyed) {
    PolyphemusEffect effect{island, {}};
    destroyed = 0;
    const std::uint64_t shore = board.island_shore[island];
    std::uint64_t occupied = 0;
    for (std::uint64_t cells = shore; cells != 0; cells &= cells - 1) {
        const auto cell = static_cast<std::size_t>(std::countr_zero(cells));
        if (!state.fleets[cell].empty()) occupied |= bit(cell);
    }
    if (occupied == 0 || static_cast<std::size_t>(std::popcount(occupied)) > effect.pushes.capacity()) return effect;
    const std::uint64_t forbidden =
        polyphemus_shore(board, state) | shore | (state.kraken == kNoSea ? 0 : bit(state.kraken));
    PushSearch search{board, player, forbidden};
    auto fleets = state.fleets;
    search.run(fleets, occupied, 0);
    effect.pushes = search.best_pushes;
    destroyed = search.best;
    return effect;
}

namespace {

/// Minotaure et Chiron protègent l'île où on les pose : chez un adversaire, ils protègent l'adversaire. La
/// seule raison d'en poser un chez lui est d'annuler sa figurine (sans la variante `figurines_coexist`).
bool protects_someone_else(const Board& board, const State& state, const Action& action) {
    if (action.kind() != ActionKind::buy_creature) return false;
    const BuyCreature buy = action.get<BuyCreature>();
    FigurineEffect figurine{};
    if (buy.effect.kind() == EffectKind::figurine) {
        figurine = buy.effect.get<FigurineEffect>();
    } else if (buy.effect.kind() == EffectKind::chimera) {
        const ChimeraEffect chimera = buy.effect.get<ChimeraEffect>();
        if (chimera.effect.kind() != EffectKind::figurine) return false;
        figurine = chimera.effect.get<FigurineEffect>();
    } else {
        return false;
    }
    if (figurine.creature != Creature::minotaur && figurine.creature != Creature::chiron) return false;
    if (state.island_owner[figurine.island] == buy.player) return false;
    if (!board.rules.figurines_coexist) {
        for (const Figurine& other : state.figurines) {
            if (other.island == figurine.island && other.player != buy.player) return false;  // annule la sienne
        }
    }
    return true;
}

}  // namespace

void bot_actions(const Board& board, const State& state, ActionList& out) {
    legal_actions(board, state, out);
    // Achats forcés (dernière île) : la liste du moteur telle quelle.
    if (state.pending_clear_track == 0 &&
        std::ranges::any_of(out, [&](const Action& a) { return protects_someone_else(board, state, a); }) &&
        !std::ranges::all_of(out, [&](const Action& a) { return protects_someone_else(board, state, a); })) {
        thread_local const auto kept = std::make_unique<ActionList>();
        kept->clear();
        for (const Action& action : out) {
            if (!protects_someone_else(board, state, action)) kept->push(action);
        }
        out.clear();
        for (const Action& action : *kept) out.push(action);
    }
    const std::size_t count = out.size();
    for (std::size_t i = 0; i < count; ++i) {
        const Action& action = out[i];
        if (action.kind() != ActionKind::buy_creature) continue;
        const BuyCreature buy = action.get<BuyCreature>();
        if (buy.effect.kind() != EffectKind::polyphemus) continue;
        const PolyphemusEffect plain = buy.effect.get<PolyphemusEffect>();
        if (plain.pushes.empty()) continue;  // rien à repousser (ou figurine annulée)
        int destroyed = 0;
        const PolyphemusEffect best = best_polyphemus(board, state, buy.player, plain.island, destroyed);
        if (destroyed <= 0 || best.pushes.size() != plain.pushes.size()) continue;
        if (std::ranges::equal(best.pushes, plain.pushes)) continue;
        const Action better = Action::make(BuyCreature{buy.player, buy.slot, Effect::make(best)});
        State probe = state;  // comme le cœur : seul pply dit ce qui est légal
        Pcg32Rng dice(0);
        NullSink sink;
        if (apply(board, probe, better, dice, sink) == ErrorCode::ok) out.push(better);
    }
}

}  // namespace iraklia::bots
