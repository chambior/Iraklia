// Fait jouer des bots les uns contre les autres et affiche les taux de victoire.
//
//   iraklia-arena --games 200 --players 4 --bots heuristic,random,random,random
//
// Les bots sont répartis sur les sièges en tournant d'une partie à l'autre (siège i, partie g :
// bot (i + g) modulo le nombre de bots listés), pour que la place ne favorise personne.

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "iraklia/bots/arena.hpp"
#include "iraklia/json_io.hpp"

using namespace iraklia;
using namespace iraklia::bots;

namespace {

struct Options {
    unsigned games = 100;
    unsigned players = 4;
    std::vector<std::string> bots{"heuristic", "random"};
    std::uint64_t seed = 1;
    unsigned threads = 0;
    std::uint32_t max_actions = 20000;
    std::filesystem::path maps = MAPS_DIR;
};

std::vector<std::string> split(const std::string& text) {
    std::vector<std::string> out;
    std::stringstream stream(text);
    for (std::string item; std::getline(stream, item, ',');) out.push_back(item);
    return out;
}

bool parse(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string flag = argv[i];
        const auto value = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
        const char* text = nullptr;
        if (flag == "--help" || flag == "-h") return false;
        if (!(text = value())) return false;
        if (flag == "--games") options.games = static_cast<unsigned>(std::strtoul(text, nullptr, 10));
        else if (flag == "--players") options.players = static_cast<unsigned>(std::strtoul(text, nullptr, 10));
        else if (flag == "--bots") options.bots = split(text);
        else if (flag == "--seed") options.seed = std::strtoull(text, nullptr, 10);
        else if (flag == "--threads") options.threads = static_cast<unsigned>(std::strtoul(text, nullptr, 10));
        else if (flag == "--max-actions") options.max_actions = static_cast<std::uint32_t>(std::strtoul(text, nullptr, 10));
        else if (flag == "--maps") options.maps = text;
        else return false;
    }
    return !options.bots.empty();
}

void usage() {
    std::puts("usage : iraklia-arena [--games N] [--players 2..5] [--bots a,b,...] [--seed S] [--threads T]\n"
              "                      [--max-actions M] [--maps DOSSIER]\n"
              "bots disponibles : random, heuristic");
}

}  // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parse(argc, argv, options)) {
        usage();
        return 2;
    }
    for (const std::string& name : options.bots) {
        if (!make_bot(name)) {
            std::printf("bot inconnu : %s\n", name.c_str());
            usage();
            return 2;
        }
    }
    auto board = load_board(options.maps / (std::to_string(options.players) + "p.json"));
    if (!board) {
        std::printf("carte : %s\n", board.error().c_str());
        return 2;
    }

    const unsigned thread_count = options.threads != 0 ? options.threads : std::max(1U, std::thread::hardware_concurrency());
    std::vector<GameResult> results(options.games);
    std::atomic<unsigned> next{0};
    const auto start = std::chrono::steady_clock::now();
    std::vector<std::thread> workers;
    for (unsigned t = 0; t < thread_count; ++t) {
        workers.emplace_back([&] {
            for (unsigned game = next++; game < options.games; game = next++) {
                std::vector<std::unique_ptr<Bot>> seats;
                for (unsigned seat = 0; seat < options.players; ++seat) {
                    seats.push_back(make_bot(options.bots[(seat + game) % options.bots.size()]));
                }
                results[game] = play_game(*board, seats, options.seed + game, options.max_actions);
            }
        });
    }
    for (std::thread& worker : workers) worker.join();
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();

    struct Tally {
        unsigned seats = 0;
        double wins = 0;
    };
    std::map<std::string, Tally> per_bot;
    std::vector<double> per_seat(options.players, 0.0);
    unsigned finished = 0, failed = 0;
    double actions = 0, cycles = 0;
    for (unsigned game = 0; game < options.games; ++game) {
        const GameResult& result = results[game];
        finished += result.finished ? 1U : 0U;
        failed += result.failed ? 1U : 0U;
        actions += result.actions;
        cycles += result.cycles;
        const auto winners = static_cast<unsigned>(std::popcount(result.winners));
        for (unsigned seat = 0; seat < options.players; ++seat) {
            Tally& tally = per_bot[options.bots[(seat + game) % options.bots.size()]];
            ++tally.seats;
            if (((result.winners >> seat) & 1U) != 0) {
                tally.wins += 1.0 / winners;
                per_seat[seat] += 1.0 / winners;
            }
        }
    }

    std::printf("%u parties à %u joueurs (%u terminées, %u en erreur), %.1f s (%.0f parties/s, %u threads)\n",
                options.games, options.players, finished, failed, seconds,
                seconds > 0 ? options.games / seconds : 0.0, thread_count);
    std::printf("par partie : %.0f actions, %.1f cycles ; part de victoires attendue à armes égales : %.1f %%\n\n",
                actions / options.games, cycles / options.games, 100.0 / options.players);
    std::printf("%-12s %10s %10s %10s\n", "bot", "sièges", "victoires", "taux");
    for (const auto& [name, tally] : per_bot) {
        std::printf("%-12s %10u %10.1f %9.1f %%\n", name.c_str(), tally.seats, tally.wins,
                    tally.seats ? 100.0 * tally.wins / tally.seats : 0.0);
    }
    std::printf("\nvictoires par siège :");
    for (unsigned seat = 0; seat < options.players; ++seat) std::printf(" %.1f", per_seat[seat]);
    std::puts("");
    return failed == 0 ? 0 : 1;
}
