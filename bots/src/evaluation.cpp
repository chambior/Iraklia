#include "iraklia/bots/evaluation.hpp"

#include <algorithm>
#include <bit>

#include "iraklia/cycle.hpp"
#include "iraklia/queries.hpp"

namespace iraklia::bots {

namespace {

// Poids écrits à la main : une Métropole est presque la victoire, le reste compte pour ce qu'il
// rapproche d'elle ou ce qu'il rapporte chaque cycle.
constexpr double kMetropolis = 100.0;
constexpr double kBuildingType = 6.0;  // chacun des 4 types de bâtiments possédé (4 = une Métropole)
constexpr double kBuilding = 3.0;
constexpr double kPhilosopher = 5.0;   // le 4e devient une Métropole
constexpr double kIsland = 4.0;
constexpr double kIncome = 5.0;        // par PO de revenu
constexpr double kGold = 1.0;
constexpr double kGoldCap = 14.0;      // au-delà, les PO ne valent presque plus rien
constexpr double kTroop = 2.0;
constexpr double kFleet = 1.5;
constexpr double kPriest = 2.0;

}  // namespace

Evaluation evaluate(const Board& board, const State& state) {
    Evaluation out;
    for (PlayerId player = 1; player <= state.player_count; ++player) {
        const PlayerState& me = state.player(player);
        double score = 0;
        unsigned kinds = 0;  // bit par type de bâtiment de base possédé
        unsigned buildings = 0;
        unsigned islands = 0;
        for (const IslandId island : board.island_ids) {
            if (state.island_owner[island] != player) continue;
            ++islands;
            for (std::size_t slot = 0; slot < board.islands[island].size; ++slot) {
                const Building built = state.buildings[island][slot];
                if (built == Building::none) continue;
                ++buildings;
                if (built != Building::metropolis) kinds |= 1U << static_cast<unsigned>(built);
            }
        }
        const unsigned kind_count = static_cast<unsigned>(std::popcount(kinds));
        unsigned troops = 0, fleets = 0;
        for (const IslandId island : board.island_ids) {
            if (state.troops[island].owner() == player) troops += state.troops[island].count();
        }
        for (std::size_t cell = 0; cell < board.sea.size(); ++cell) {
            if (state.fleets[cell].owner() == player) fleets += state.fleets[cell].count();
        }

        score += kMetropolis * metropolis_count(board, state, player);
        score += kBuildingType * kind_count + kBuilding * buildings;
        score += kPhilosopher * me.philosophers + kPriest * me.priests;
        score += kIsland * islands + kIncome * income(board, state, player);
        score += kGold * std::min<double>(me.gold, kGoldCap);
        score += kTroop * troops + kFleet * fleets;
        out.score[player - 1U] = score;
    }
    if (state.phase == Phase::finished) {
        for (PlayerId player = 1; player <= state.player_count; ++player) {
            if (((state.winners >> (player - 1U)) & 1U) != 0) out.score[player - 1U] += kWinScore;
        }
    }
    return out;
}

double advantage(const Evaluation& evaluation, PlayerId me, unsigned players) {
    double others = 0;
    for (PlayerId player = 1; player <= players; ++player) {
        if (player != me) others += evaluation.score[player - 1U];
    }
    const double mean = players > 1 ? others / static_cast<double>(players - 1U) : 0.0;
    return evaluation.score[me - 1U] - mean;
}

}  // namespace iraklia::bots
