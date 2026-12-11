// Génère des positions étiquetées pour entraîner le réseau de valeur (nn/train.py).
//
//   iraklia-selfplay --games 4000 --bots heuristic@bots/weights/tuned-v3.json --out nn/data/v1.bin
//
// Les bots jouent entre eux (2 à 5 joueurs en alternance, ou --players) ; avec la probabilité
// --epsilon, un coup est remplacé par un coup légal au hasard (hors fin de tour), pour varier les
// positions. Chaque position est gardée avec la probabilité --sample, une fois par joueur (vue
// par lui), avec pour cible sa part de victoire à la fin de la partie (1 / nombre de vainqueurs
// s'il gagne, 0 sinon). Les parties arrêtées par la limite d'actions sont écartées.
//
// Fichier : "IRDS", version de l'encodage (u32), nombre de valeurs par position (u32), puis des
// enregistrements de float32 : l'encodage (features.hpp), la cible, le nombre de joueurs, et
// l'avantage du joueur selon l'évaluation écrite à la main (--weights) : la référence à battre.

#include <atomic>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "iraklia/bots/arena.hpp"
#include "iraklia/bots/evaluation.hpp"
#include "iraklia/bots/features.hpp"
#include "iraklia/engine.hpp"
#include "iraklia/json_io.hpp"
#include "iraklia/legal.hpp"
#include "iraklia/sink.hpp"

using namespace iraklia;
using namespace iraklia::bots;

namespace {

struct Options {
    unsigned games = 1000;
    std::vector<unsigned> players{2, 3, 4, 5};
    std::string bot = "heuristic";
    std::filesystem::path weights;  // pour la colonne de référence (évaluation à la main)
    double epsilon = 0.03;
    double sample = 0.1;
    bool turn_starts = false;  // --when turns : seulement les débuts de tour (là où juge `look`)
    std::uint64_t seed = 1;
    unsigned threads = 0;
    std::filesystem::path out = "positions.bin";
    std::filesystem::path maps = MAPS_DIR;
};

bool parse(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string flag = argv[i];
        if (i + 1 >= argc) return false;
        const std::string v = argv[++i];
        if (flag == "--games") o.games = static_cast<unsigned>(std::stoul(v));
        else if (flag == "--bots") o.bot = v;
        else if (flag == "--epsilon") o.epsilon = std::stod(v);
        else if (flag == "--sample") o.sample = std::stod(v);
        else if (flag == "--seed") o.seed = std::stoull(v);
        else if (flag == "--threads") o.threads = static_cast<unsigned>(std::stoul(v));
        else if (flag == "--out") o.out = v;
        else if (flag == "--weights") o.weights = v;
        else if (flag == "--when") {
            if (v != "turns" && v != "all") return false;
            o.turn_starts = v == "turns";
        }
        else if (flag == "--maps") o.maps = v;
        else if (flag == "--players") {
            o.players.clear();
            std::stringstream stream(v);
            for (std::string item; std::getline(stream, item, ',');) o.players.push_back(static_cast<unsigned>(std::stoul(item)));
        } else {
            return false;
        }
    }
    return o.games > 0 && !o.players.empty();
}

}  // namespace

int main(int argc, char** argv) {
    Options o;
    try {
        if (!parse(argc, argv, o)) throw std::invalid_argument("options");
    } catch (const std::exception&) {
        std::puts("usage : iraklia-selfplay [--games N] [--players 2,3,4,5] [--bots NOM] [--epsilon E] [--sample P]\n"
                  "                         [--seed S] [--threads T] [--out FICHIER] [--weights POIDS.json] [--when all|turns]");
        return 2;
    }
    if (!make_bot(o.bot)) {
        std::printf("bot invalide : %s\n", o.bot.c_str());
        return 2;
    }
    std::vector<Board> boards(6);
    for (const unsigned n : o.players) {
        if (n < 2 || n > 5) return 2;
        auto board = load_board(o.maps / (std::to_string(n) + "p.json"));
        if (!board) {
            std::printf("carte : %s\n", board.error().c_str());
            return 2;
        }
        boards[n] = *board;
    }
    if (o.out.has_parent_path()) std::filesystem::create_directories(o.out.parent_path());
    std::ofstream file(o.out, std::ios::binary);
    if (!file) {
        std::printf("impossible d'écrire %s\n", o.out.string().c_str());
        return 2;
    }
    const std::uint32_t version = kFeatureVersion, width = static_cast<std::uint32_t>(kFeatureCount + 3);
    Weights reference;
    if (!o.weights.empty()) {
        auto loaded = load_weights(o.weights);
        if (!loaded) {
            std::printf("%s\n", loaded.error().c_str());
            return 2;
        }
        reference = *loaded;
    }
    file.write("IRDS", 4);
    file.write(reinterpret_cast<const char*>(&version), 4);
    file.write(reinterpret_cast<const char*>(&width), 4);

    std::mutex lock;
    std::atomic<unsigned> next{0}, kept_games{0};
    std::atomic<std::uint64_t> records{0};
    const unsigned thread_count = o.threads != 0 ? o.threads : std::max(1U, std::thread::hardware_concurrency());
    std::vector<std::thread> workers;
    for (unsigned t = 0; t < thread_count; ++t) {
        workers.emplace_back([&] {
            auto list = std::make_unique<ActionList>();
            std::vector<float> buffer;
            std::vector<std::pair<State, std::size_t>> sampled;  // l'état, et où il commence dans buffer
            for (unsigned game = next++; game < o.games; game = next++) {
                const unsigned n = o.players[game % o.players.size()];
                const Board& board = boards[n];
                std::vector<std::unique_ptr<Bot>> bots;
                for (unsigned i = 0; i < n; ++i) bots.push_back(make_bot(o.bot));
                const std::uint64_t seed = o.seed * 1000003ULL + game;
                Pcg32Rng rng(seed), thinking(seed ^ 0x9e3779b97f4a7c15ULL), explore(seed + 12345);
                NullSink sink;
                State state = *new_game(board, rng, sink);
                std::vector<State> kept;
                PlayerId previous = 0;
                Phase previous_phase = Phase::offerings;
                for (unsigned step = 0; step < 20000 && state.phase != Phase::finished; ++step) {
                    const PlayerId player = current_player(state);
                    const bool turn_start = state.phase == Phase::actions && state.battle.kind == BattleKind::none &&
                                            (previous_phase != Phase::actions || previous != player);
                    previous = player;
                    previous_phase = state.phase;
                    if ((!o.turn_starts || turn_start) &&
                        explore.below(1000000) < static_cast<std::uint32_t>(o.sample * 1e6)) {
                        kept.push_back(state);
                    }
                    Action action = bots[player - 1U]->choose(board, state, thinking);
                    if (explore.below(1000000) < static_cast<std::uint32_t>(o.epsilon * 1e6)) {
                        legal_actions(board, state, *list);
                        std::vector<const Action*> busy;
                        for (const Action& a : *list) {
                            if (a.kind() != ActionKind::end_turn) busy.push_back(&a);
                        }
                        if (!busy.empty()) action = *busy[explore.below(static_cast<std::uint32_t>(busy.size()))];
                    }
                    if (apply(board, state, action, rng, sink) != ErrorCode::ok) break;
                }
                if (state.phase != Phase::finished || state.winners == 0) continue;
                const auto winners = static_cast<float>(std::popcount(state.winners));
                buffer.clear();
                Features features;
                for (const State& position : kept) {
                    const Evaluation judged = evaluate(board, position, reference);
                    for (PlayerId p = 1; p <= n; ++p) {
                        encode(board, position, p, features);
                        buffer.insert(buffer.end(), features.begin(), features.end());
                        buffer.push_back(((state.winners >> (p - 1U)) & 1U) != 0 ? 1.0F / winners : 0.0F);
                        buffer.push_back(static_cast<float>(n));
                        buffer.push_back(static_cast<float>(advantage(judged, p, n)));
                    }
                }
                ++kept_games;
                records += kept.size() * n;
                const std::lock_guard guard(lock);
                file.write(reinterpret_cast<const char*>(buffer.data()),
                           static_cast<std::streamsize>(buffer.size() * sizeof(float)));
            }
        });
    }
    for (std::thread& worker : workers) worker.join();
    std::printf("%u parties gardées sur %u, %llu positions (x joueurs) écrites dans %s (%u valeurs chacune)\n",
                kept_games.load(), o.games, static_cast<unsigned long long>(records.load()), o.out.string().c_str(), width);
    return file ? 0 : 1;
}
