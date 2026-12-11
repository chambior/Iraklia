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
