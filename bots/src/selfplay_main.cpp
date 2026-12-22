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
// enregistrements de float32 : l'encodage (features.hpp), la cible, le nombre de joueurs,
// l'avantage du joueur selon l'évaluation écrite à la main (--weights) : la référence à battre, et
// (version 2) la cible à court terme : la part de victoire estimée par `--net` au début du cycle
// suivant (NaN sans `--net`).
//
// Mises (version 2) :
// - `--explore-bids P` : une mise sur P est tirée au hasard parmi les moins chères de chaque dieu et Apollon,
//   pour que le réseau voie aussi ce qui arrive quand on ne mise pas comme le bot ;
// - `--sample-auction P` : probabilité de garder une position de mises ou un début d'actions (défaut : --sample) ;
// - `--teach P` (avec `--net`) : à une mise sur P, chaque mise candidate est essayée : l'enchère puis tout le
//   cycle d'actions sont joués par les bots, `--teach-rollouts` fois, et la position juste après la mise est
//   écrite pour le joueur avec cette valeur comme cible à court terme (sans cible finale : NaN). C'est la
//   recherche complète à travers les mises, trop chère pour jouer, utilisée comme professeur.

#include <atomic>
#include <bit>
#include <cmath>
#include <limits>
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
#include "iraklia/bots/value_net.hpp"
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
    double explore_bids = 0.0;
    double sample_auction = -1.0;  // < 0 : comme --sample
    double teach = 0.0;
    unsigned teach_rollouts = 2;
    std::filesystem::path net;  // cible à court terme et professeur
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
        else if (flag == "--explore-bids") o.explore_bids = std::stod(v);
        else if (flag == "--sample-auction") o.sample_auction = std::stod(v);
        else if (flag == "--teach") o.teach = std::stod(v);
        else if (flag == "--teach-rollouts") o.teach_rollouts = static_cast<unsigned>(std::stoul(v));
        else if (flag == "--net") o.net = v;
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
    if (o.sample_auction < 0.0) o.sample_auction = o.sample;
    return o.games > 0 && !o.players.empty() && (o.teach <= 0.0 || (!o.net.empty() && o.teach_rollouts > 0));
}

constexpr float kNoTarget = std::numeric_limits<float>::quiet_NaN();

#ifdef _MSC_VER
#pragma warning(disable : 4324)  // State est aligné : remplissage attendu
#endif

/// Une position gardée : pour tous les joueurs (`only` = 0) avec la cible finale, ou pour un seul joueur avec
/// la seule cible à court terme (positions du professeur).
struct Kept {
    State state;
    PlayerId only = 0;
    float next = kNoTarget;
};

double share(const ValueNet& net, const Board& board, const State& state, PlayerId player, Features& features) {
    if (state.phase == Phase::finished) {
        const int winners = std::popcount(static_cast<unsigned>(state.winners));
        return ((state.winners >> (player - 1U)) & 1U) != 0 && winners > 0 ? 1.0 / winners : 0.0;
    }
    encode(board, state, player, features);
    return net.predict(features);
}

}  // namespace

int main(int argc, char** argv) {
    Options o;
    try {
        if (!parse(argc, argv, o)) throw std::invalid_argument("options");
    } catch (const std::exception&) {
        std::puts("usage : iraklia-selfplay [--games N] [--players 2,3,4,5] [--bots NOM] [--epsilon E] [--sample P]\n"
                  "                         [--seed S] [--threads T] [--out FICHIER] [--weights POIDS.json] [--when all|turns]\n"
                  "                         [--net RESEAU.bin] [--explore-bids P] [--sample-auction P] [--teach P] [--teach-rollouts R]");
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
    const std::uint32_t version = kFeatureVersion, width = static_cast<std::uint32_t>(kFeatureCount + 4);
    std::shared_ptr<const ValueNet> net;
    if (!o.net.empty()) {
        auto loaded = ValueNet::load(o.net);
        if (!loaded) {
            std::printf("%s\n", loaded.error().c_str());
            return 2;
        }
        net = *loaded;
    }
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
            Features scratch;
            for (unsigned game = next++; game < o.games; game = next++) {
                const unsigned n = o.players[game % o.players.size()];
                const Board& board = boards[n];
                std::vector<std::unique_ptr<Bot>> bots;
                for (unsigned i = 0; i < n; ++i) bots.push_back(make_bot(o.bot));
                const std::uint64_t seed = o.seed * 1000003ULL + game;
                Pcg32Rng rng(seed), thinking(seed ^ 0x9e3779b97f4a7c15ULL), explore(seed + 12345);
                NullSink sink;
                State state = *new_game(board, rng, sink);
                std::vector<Kept> kept;
                // parts de victoire estimées au début de chaque cycle (cible à court terme des positions d'avant)
                std::vector<std::array<float, kMaxPlayers>> cycle_start(1);
                PlayerId previous = 0;
                Phase previous_phase = Phase::offerings;
                for (unsigned step = 0; step < 20000 && state.phase != Phase::finished; ++step) {
                    const PlayerId player = current_player(state);
                    const bool turn_start = state.phase == Phase::actions && state.battle.kind == BattleKind::none &&
                                            (previous_phase != Phase::actions || previous != player);
                    previous = player;
                    previous_phase = state.phase;
                    if (net && state.cycle >= cycle_start.size()) {
                        cycle_start.resize(state.cycle + 1U);
                        for (PlayerId p = 1; p <= n; ++p)
                            cycle_start[state.cycle][p - 1U] = static_cast<float>(share(*net, board, state, p, scratch));
                    }
                    const bool auction = state.phase == Phase::offerings || (turn_start && state.action_cursor == 0);
                    if ((!o.turn_starts || turn_start) &&
                        explore.below(1000000) < static_cast<std::uint32_t>((auction ? o.sample_auction : o.sample) * 1e6)) {
                        kept.push_back({state, 0, kNoTarget});
                    }
                    Action action = bots[player - 1U]->choose(board, state, thinking);
                    if (state.phase == Phase::offerings) {
                        legal_actions(board, state, *list);
                        // les mises les moins chères de chaque dieu (et la suivante), et Apollon
                        std::array<unsigned, 8> lowest;
                        lowest.fill(1000);
                        for (const Action& a : *list)
                            lowest[static_cast<std::size_t>(a.get<PlaceBid>().god)] =
                                std::min<unsigned>(lowest[static_cast<std::size_t>(a.get<PlaceBid>().god)], a.get<PlaceBid>().amount);
                        std::vector<Action> cheap;
                        for (const Action& a : *list)
                            if (a.get<PlaceBid>().amount <= lowest[static_cast<std::size_t>(a.get<PlaceBid>().god)] + 1U) cheap.push_back(a);
                        if (net && o.teach > 0.0 && cheap.size() > 1 &&
                            explore.below(1000000) < static_cast<std::uint32_t>(o.teach * 1e6)) {
                            // Professeur : chaque mise candidate, puis l'enchère et le cycle joués par les bots.
                            for (const Action& first : cheap) {
                                State placed = state;
                                Pcg32Rng first_dice(explore.next());
                                if (apply(board, placed, first, first_dice, sink) != ErrorCode::ok) continue;
                                double total = 0.0;
                                for (unsigned r = 0; r < o.teach_rollouts; ++r) {
                                    State sim = placed;
                                    Pcg32Rng dice(explore.next());
                                    shuffle(dice, sim.creature_draw.span());
                                    shuffle(dice, sim.gods_hidden.span());
                                    std::vector<std::unique_ptr<Bot>> actors;
                                    for (unsigned i = 0; i < n; ++i) actors.push_back(make_bot(o.bot));
                                    bool in_actions = false;
                                    for (unsigned guard = 0; guard < 4000 && sim.phase != Phase::finished; ++guard) {
                                        if (sim.phase == Phase::actions) in_actions = true;
                                        else if (in_actions) break;  // début du cycle suivant
                                        const Action a = actors[current_player(sim) - 1U]->choose(board, sim, thinking);
                                        if (apply(board, sim, a, dice, sink) != ErrorCode::ok) break;
                                    }
                                    total += share(*net, board, sim, player, scratch);
                                }
                                kept.push_back({placed, player, static_cast<float>(total / o.teach_rollouts)});
                            }
                        }
                        if (o.explore_bids > 0.0 && cheap.size() > 1 &&
                            explore.below(1000000) < static_cast<std::uint32_t>(o.explore_bids * 1e6)) {
                            action = cheap[explore.below(static_cast<std::uint32_t>(cheap.size()))];
                        }
                    }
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
                std::uint64_t written = 0;
                for (const Kept& entry : kept) {
                    const State& position = entry.state;
                    const Evaluation judged = evaluate(board, position, reference);
                    for (PlayerId p = 1; p <= n; ++p) {
                        if (entry.only != 0 && entry.only != p) continue;
                        const float result = ((state.winners >> (p - 1U)) & 1U) != 0 ? 1.0F / winners : 0.0F;
                        encode(board, position, p, features);
                        buffer.insert(buffer.end(), features.begin(), features.end());
                        buffer.push_back(entry.only != 0 ? kNoTarget : result);
                        buffer.push_back(static_cast<float>(n));
                        buffer.push_back(static_cast<float>(advantage(judged, p, n)));
                        // cible à court terme : le professeur, sinon le début du cycle suivant (la fin de partie
                        // si elle arrive avant)
                        float soon = entry.next;
                        if (entry.only == 0 && net)
                            soon = position.cycle + 1U < cycle_start.size() ? cycle_start[position.cycle + 1U][p - 1U] : result;
                        buffer.push_back(soon);
                        ++written;
                    }
                }
                ++kept_games;
                records += written;
                const std::lock_guard guard(lock);
                file.write(reinterpret_cast<const char*>(buffer.data()),
                           static_cast<std::streamsize>(buffer.size() * sizeof(float)));
            }
        });
    }
    for (std::thread& worker : workers) worker.join();
    std::printf("%u parties gardées sur %u, %llu enregistrements (positions x joueurs) écrits dans %s (%u valeurs chacun)\n",
                kept_games.load(), o.games, static_cast<unsigned long long>(records.load()), o.out.string().c_str(), width);
    return file ? 0 : 1;
}
