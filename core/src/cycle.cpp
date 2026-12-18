#include "iraklia/cycle.hpp"

#include <algorithm>
#include <numeric>

namespace iraklia {

std::uint16_t income(const Board& board, const State& state, PlayerId player) {
    std::uint16_t total = 0;
    for (const IslandId id : board.island_ids) {
        if (state.island_owner[id] == player) {
            total = static_cast<std::uint16_t>(total + board.islands[id].horns +
                                               state.extra_prosperity[id]);
        }
    }
    for (std::size_t cell = 0; cell < board.sea.size(); ++cell) {
        if (board.horns_at_sea[cell] && state.fleets[cell].owner() == player) ++total;
    }
    return total;
}

void refresh_creatures(State& state, Rng& rng, bool cheapest_first) {
    IRAKLIA_ASSERT(state.cycle >= 1);
    const std::size_t active = std::min<std::size_t>(state.cycle, kTrackSlots);
    auto& track = state.creature_track;

    if (track[active - 1] != Creature::none) {  // la carte la moins chère, inutilisée, est défaussée
        state.creature_discard.push_back(track[active - 1]);
        track[active - 1] = Creature::none;
    }
    // Les cartes restantes glissent vers la droite (les cartes prises laissent des trous).
    std::array<Creature, kTrackSlots> packed{Creature::none, Creature::none, Creature::none};
    const auto kept = static_cast<std::size_t>(std::count_if(
        track.begin(), track.begin() + static_cast<std::ptrdiff_t>(active),
        [](Creature c) { return c != Creature::none; }));
    std::size_t write = active - kept;
    for (std::size_t i = 0; i < active; ++i) {
        if (track[i] != Creature::none) packed[write++] = track[i];
    }
    for (std::size_t i = 0; i < active; ++i) track[i] = packed[i];

    // Cases vides (toutes du côté cher après le glissement) : de la moins chère vers la plus chère,
    // ou l'inverse avec les règles d'avant la 1.0.8.
    for (std::size_t step = 0; step < active; ++step) {
        const std::size_t i = cheapest_first ? active - 1 - step : step;
        if (track[i] != Creature::none) continue;
        if (state.creature_draw.empty()) {  // pioche vide : la défausse est remélangée
            state.creature_draw = state.creature_discard;
            shuffle(rng, state.creature_draw.span());
            state.creature_discard.clear();
        }
        if (!state.creature_draw.empty()) {
            track[i] = state.creature_draw.front();
            state.creature_draw.pop_front();
        }
    }
}

namespace {

SmallVec<God, 4> shuffled_main_gods(Rng& rng) {
    SmallVec<God, 4> gods{kMainGods[0], kMainGods[1], kMainGods[2], kMainGods[3]};
    shuffle(rng, gods.span());
    return gods;
}

}  // namespace

GodArrangement arrange_gods(std::uint16_t cycle, std::uint8_t players,
                            const SmallVec<God, 4>& previous_visible,
                            const SmallVec<God, 4>& previous_hidden, Rng& rng) {
    GodArrangement out;
    if (players >= 5) {
        out.visible = shuffled_main_gods(rng);
        return out;
    }
    if (players == 2 || players == 4) {  // le jeu à 2 joueurs se joue comme à 4 (livret p. 6)
        if (previous_hidden.empty()) {
            const auto order = shuffled_main_gods(rng);
            for (std::size_t i = 0; i < 4; ++i) (i < 3 ? out.visible : out.hidden).push_back(order[i]);
            return out;
        }
        const God first = previous_hidden[0];  // le dieu caché ouvre le cycle suivant
        SmallVec<God, 4> rest;
        for (const God god : kMainGods) {
            if (god != first) rest.push_back(god);
        }
        shuffle(rng, rest.span());
        out.visible = {first, rest[0], rest[1]};
        out.hidden.push_back(rest[2]);
        return out;
    }
    IRAKLIA_ASSERT(players == 3);
    if (cycle % 2 == 1) {  // nouvelle paire tirée au sort tous les deux cycles
        const auto order = shuffled_main_gods(rng);
        for (std::size_t i = 0; i < 4; ++i) (i < 2 ? out.visible : out.hidden).push_back(order[i]);
        return out;
    }
    out.visible = previous_hidden;
    out.hidden = previous_visible;
    return out;
}

std::uint16_t offering_cost(const PlayerState& player, std::uint16_t amount) {
    const int cost = static_cast<int>(amount) - static_cast<int>(player.priests);
    return static_cast<std::uint16_t>(std::max(1, cost));
}

std::uint16_t offerings_cost(const PlayerState& player, std::span<const std::uint8_t> amounts) {
    if (amounts.empty()) return 0;
    const int sum = std::accumulate(amounts.begin(), amounts.end(), 0);
    const int cost = std::max(static_cast<int>(amounts.size()), sum - static_cast<int>(player.priests));
    return static_cast<std::uint16_t>(cost);
}

}  // namespace iraklia
