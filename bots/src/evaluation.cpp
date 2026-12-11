#include "iraklia/bots/evaluation.hpp"

#include <algorithm>
#include <bit>
#include <fstream>

#include <nlohmann/json.hpp>

#include "iraklia/cycle.hpp"
#include "iraklia/queries.hpp"

namespace iraklia::bots {

std::expected<Weights, std::string> load_weights(const std::filesystem::path& file) {
    std::ifstream in(file);
    if (!in) return std::unexpected("poids : impossible d'ouvrir " + file.string());
    const nlohmann::json data = nlohmann::json::parse(in, nullptr, false);
    if (!data.is_object()) return std::unexpected("poids : JSON invalide dans " + file.string());
    Weights weights;
    for (std::size_t i = 0; i < Weights::kCount; ++i) {
        const auto found = data.find(std::string(Weights::kNames[i]));
        if (found == data.end()) continue;  // un poids absent garde sa valeur par défaut
        if (!found->is_number()) return std::unexpected("poids : « " + std::string(Weights::kNames[i]) + " » n'est pas un nombre");
        weights.at(i) = found->get<double>();
    }
    return weights;
}

std::expected<void, std::string> save_weights(const std::filesystem::path& file, const Weights& weights) {
    nlohmann::json data = nlohmann::json::object();
    for (std::size_t i = 0; i < Weights::kCount; ++i) data[std::string(Weights::kNames[i])] = weights.at(i);
    std::ofstream out(file);
    if (!out) return std::unexpected("poids : impossible d'écrire " + file.string());
    out << data.dump(2) << '\n';
    return {};
}

unsigned metropolises_to_win(const State& state) { return state.player_count == 2 ? 3U : 2U; }

Threat conquest_threat(const Board& board, const State& state, PlayerId player) {
    Threat threat;
    // Pégase : visible et à portée de nos PO
    bool pegasus = false;
    for (std::size_t slot = 0; slot < state.creature_track.size(); ++slot) {
        if (state.creature_track[slot] == Creature::pegasus &&
            creature_cost(board, state, player, static_cast<std::uint8_t>(slot)) <= state.player(player).gold) {
            pegasus = true;
        }
    }
    const bool wins_with_one = metropolis_count(board, state, player) + 1U >= metropolises_to_win(state);
    for (const IslandId from : board.island_ids) {
        if (state.troops[from].owner() != player) continue;
        const unsigned army = state.troops[from].count() + minotaur_units(state, from, player);
        threat.biggest_army = std::max(threat.biggest_army, army);
        const std::uint16_t reachable = reachable_islands(board, state, player, from);
        for (const IslandId target : board.island_ids) {
            const PlayerId owner = state.island_owner[target];
            if (owner == 0 || owner == player || target == from) continue;
            unsigned defense = 0;
            bool city = false;
            for (std::size_t slot = 0; slot < board.islands[target].size; ++slot) {
                const Building built = state.buildings[target][slot];
                if (built == Building::metropolis) city = true;
                if (built == Building::metropolis || built == Building::fortress) ++defense;
            }
            if (!city) continue;
            if (state.troops[target].owner() == owner) defense += state.troops[target].count();
            defense += minotaur_units(state, target, owner);
            if (army <= defense) continue;
            threat.weaker_target = true;
            const bool by_ares = ((reachable >> target) & 1U) != 0;
            const bool by_pegasus = pegasus && figurine_on(state, Creature::chiron, target) == nullptr;
            threat.via_ares = threat.via_ares || by_ares;
            threat.via_pegasus = threat.via_pegasus || by_pegasus;
            if ((by_ares || by_pegasus) && wins_with_one) threat.winning = true;
        }
    }
    return threat;
}

Evaluation evaluate(const Board& board, const State& state, const Weights& w) {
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

        score += w.metropolis * metropolis_count(board, state, player);
        score += w.building_type * kind_count + w.building * buildings;
        score += w.philosopher * me.philosophers + w.priest * me.priests;
        score += w.island * islands + w.income * income(board, state, player);
        score += w.gold * std::min<double>(me.gold, w.gold_cap);
        score += w.troop * troops + w.fleet * fleets;

        // Menaces militaires et voies de victoire
        const Threat threat = conquest_threat(board, state, player);
        score += w.big_army * std::min(3.0, std::max(0.0, static_cast<double>(threat.biggest_army) - 2.0));
        const bool can_conquer = threat.via_ares || threat.via_pegasus;
        if (can_conquer) score += w.conquest * (threat.winning ? 2.0 : 1.0);
        const unsigned paths = (kind_count >= 3 ? 1U : 0U) + (me.philosophers >= 2 ? 1U : 0U) + (can_conquer ? 1U : 0U);
        if (paths > 1) score += w.paths * static_cast<double>(paths - 1U);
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
