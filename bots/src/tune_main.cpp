// Règle les poids de l'évaluation par auto-jeu (stratégie d'évolution).
//
//   iraklia-tune --generations 60 --population 24 --games 600 --out weights.json
//
// Chaque génération : des variantes des poids moyens (mutation multiplicative) jouent chacune
// `games` parties contre des copies des poids moyens actuels (2 à 5 joueurs en alternance, sièges
// tournants, mêmes graines pour toutes les variantes de la génération). Les meilleures font la
// nouvelle moyenne. La fitness d'une variante est son taux de victoire rapporté à celui d'un siège
// à armes égales : 1 = autant que l'incumbent, plus = mieux.
// À la fin : validation de la moyenne trouvée contre les poids d'origine, sur d'autres graines.

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <numeric>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "iraklia/bots/arena.hpp"
#include "iraklia/json_io.hpp"

using namespace iraklia;
using namespace iraklia::bots;

namespace {

struct Options {
    unsigned generations = 40;
    unsigned population = 24;
    unsigned games = 400;
    double sigma = 0.25;
    double decay = 0.985;
    std::uint64_t seed = 1;
    unsigned threads = 0;
    unsigned depth = 0;  // 0 : bot heuristic ; sinon recherche en faisceau 4 x depth
    unsigned players = 0;  // 0 : 2 à 5 joueurs en alternance ; sinon ce nombre seulement
    std::filesystem::path start;
    std::filesystem::path out = "weights.json";
    std::filesystem::path maps = MAPS_DIR;
};

bool parse(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string flag = argv[i];
        if (i + 1 >= argc) return false;
        const char* v = argv[++i];
        if (flag == "--generations") o.generations = static_cast<unsigned>(std::strtoul(v, nullptr, 10));
        else if (flag == "--population") o.population = static_cast<unsigned>(std::strtoul(v, nullptr, 10));
        else if (flag == "--games") o.games = static_cast<unsigned>(std::strtoul(v, nullptr, 10));
        else if (flag == "--sigma") o.sigma = std::strtod(v, nullptr);
        else if (flag == "--decay") o.decay = std::strtod(v, nullptr);
        else if (flag == "--seed") o.seed = std::strtoull(v, nullptr, 10);
        else if (flag == "--threads") o.threads = static_cast<unsigned>(std::strtoul(v, nullptr, 10));
        else if (flag == "--players") o.players = static_cast<unsigned>(std::strtoul(v, nullptr, 10));
        else if (flag == "--beam-depth") o.depth = static_cast<unsigned>(std::strtoul(v, nullptr, 10));
        else if (flag == "--start") o.start = v;
        else if (flag == "--out") o.out = v;
        else if (flag == "--maps") o.maps = v;
        else return false;
    }
    return o.population >= 4 && o.games >= 2 && (o.players == 0 || (o.players >= 2 && o.players <= 5));
}

struct Boards {
    std::array<Board, 4> by_count;  // 2 à 5 joueurs
    [[nodiscard]] const Board& of(unsigned players) const { return by_count[players - 2U]; }
};

std::unique_ptr<Bot> make(const Options& o, const Weights& w) {
    return o.depth == 0 ? make_heuristic_bot(w) : make_beam_bot(4, o.depth, w);
}

/// La part de victoires du joueur `tested` sur `games` parties contre `field`, rapportée à la part
/// d'un siège à armes égales (1 = à égalité). Les parties se jouent en parallèle ; `seed` fixe tout.
double match(const Options& o, const Boards& boards, const Weights& tested, const Weights& field, unsigned games,
             std::uint64_t seed) {
    double share = 0, expected = 0;
    for (unsigned g = 0; g < games; ++g) {
        const unsigned players = o.players != 0 ? o.players : 2U + g % 4U;
        std::vector<std::unique_ptr<Bot>> seats;
        const unsigned mine = (g / 4) % players;
        for (unsigned seat = 0; seat < players; ++seat) seats.push_back(make(o, seat == mine ? tested : field));
        const GameResult result = play_game(boards.of(players), seats, seed + g, 20000);
        const auto winners = static_cast<unsigned>(std::popcount(result.winners));
        if (winners != 0 && ((result.winners >> mine) & 1U) != 0) share += 1.0 / winners / (1.0 / players);
        expected += 1.0;
    }
    return share / expected;
}

}  // namespace

int main(int argc, char** argv) {
    Options o;
    if (!parse(argc, argv, o)) {
        std::puts("usage : iraklia-tune [--generations N] [--population N] [--games N] [--sigma S] [--decay D]\n"
                  "                     [--seed S] [--threads T] [--beam-depth P] [--players N] [--start FICHIER]"
                  "                     [--out FICHIER]");
        return 2;
    }
    Boards boards;
    for (const unsigned players : {2U, 3U, 4U, 5U}) {
        auto board = load_board(o.maps / (std::to_string(players) + "p.json"));
        if (!board) {
            std::printf("carte : %s\n", board.error().c_str());
            return 2;
        }
        boards.by_count[players - 2U] = *board;
    }
    const Weights original = [&] {
        if (o.start.empty()) return Weights{};
        auto loaded = load_weights(o.start);
        if (!loaded) {
            std::printf("%s\n", loaded.error().c_str());
            std::exit(2);
        }
        return *loaded;
    }();
    const unsigned thread_count = o.threads != 0 ? o.threads : std::max(1U, std::thread::hardware_concurrency());

    std::mt19937_64 gen(o.seed);
    std::normal_distribution<double> normal(0.0, 1.0);
    Weights mean = original;
    double sigma = o.sigma;
    const std::size_t mu = std::max<std::size_t>(2, o.population / 4);
    // les poids dont l'échelle est fixée : la Métropole sert d'unité
    const auto fixed = [](std::size_t i) { return Weights::kNames[i] == "metropolis" || Weights::kNames[i] == "smart_bids" ||
                                         Weights::kNames[i] == "blocking" || Weights::kNames[i] == "reserve" ||
                                         Weights::kNames[i] == "type_progress" || Weights::kNames[i] == "rotation" || Weights::kNames[i] == "veto"; };

    const auto begin = std::chrono::steady_clock::now();
    for (unsigned generation = 1; generation <= o.generations; ++generation) {
        std::vector<Weights> candidates(o.population, mean);
        for (Weights& c : candidates) {
            for (std::size_t i = 0; i < Weights::kCount; ++i) {
                if (!fixed(i)) c.at(i) = mean.at(i) * std::exp(sigma * normal(gen));
            }
        }
        std::vector<double> fitness(o.population, 0.0);
        std::atomic<unsigned> next{0};
        const std::uint64_t seed = o.seed * 1000003ULL + generation * 7919ULL;
        std::vector<std::thread> workers;
        for (unsigned t = 0; t < thread_count; ++t) {
            workers.emplace_back([&] {
                for (unsigned c = next++; c < o.population; c = next++) {
                    // tous les candidats de la génération jouent les mêmes graines (hasard commun)
                    fitness[c] = match(o, boards, candidates[c], mean, o.games, seed);
                }
            });
        }
        for (std::thread& w : workers) w.join();

        std::vector<std::size_t> order(o.population);
        std::iota(order.begin(), order.end(), std::size_t{0});
        std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return fitness[a] > fitness[b]; });
        Weights next_mean = mean;
        for (std::size_t i = 0; i < Weights::kCount; ++i) {
            if (fixed(i)) continue;
            double log_sum = 0;  // moyenne géométrique des mu meilleurs (les poids sont positifs)
            for (std::size_t k = 0; k < mu; ++k) log_sum += std::log(std::max(1e-6, candidates[order[k]].at(i)));
            next_mean.at(i) = std::exp(log_sum / static_cast<double>(mu));
        }
        mean = next_mean;
        sigma *= o.decay;
        double avg = 0;
        for (const double f : fitness) avg += f;
        std::printf("génération %3u : fitness moyenne %.3f, meilleure %.3f, sigma %.3f   [", generation,
                    avg / o.population, fitness[order[0]], sigma);
        for (std::size_t i = 1; i < Weights::kCount; ++i) std::printf("%s%.2f", i > 1 ? " " : "", mean.at(i));
        std::puts("]");
        std::fflush(stdout);
        if (auto saved = save_weights(o.out, mean); !saved) std::printf("%s\n", saved.error().c_str());
    }
    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();

    // Validation : d'autres graines que celles de l'entraînement, contre les poids d'origine.
    const unsigned check_games = std::max(2000U, o.games * 4);
    const double tuned = match(o, boards, mean, original, check_games, 900000000ULL + o.seed);
    std::printf("\nterminé en %.0f s. Validation (%u parties contre les poids d'origine) : %.3f (1 = égalité)\n",
                elapsed, check_games, tuned);
    std::printf("poids écrits dans %s :\n", o.out.string().c_str());
    for (std::size_t i = 0; i < Weights::kCount; ++i) {
        std::printf("  %-14s %8.3f   (avant : %.3f)\n", std::string(Weights::kNames[i]).c_str(), mean.at(i), original.at(i));
    }
    return 0;
}
