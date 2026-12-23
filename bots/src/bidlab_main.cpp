// Banc d'essai des mises : que coûte, et que choisit, une recherche à travers la phase d'offrandes ?
//
//   iraklia-bidlab --log partie.jsonl --steps 64,65 --bot plan:100000:43@poids.json#réseau.bin --net réseau.bin
//   iraklia-bidlab --log partie.jsonl --steps 64 --export dossier ...   (écrit la position, sans jeton)
//   iraklia-bidlab --position dossier/trio-64.json ...
//   iraklia-bidlab --measure --players 5 --games 8 --bot ... --net ...
//
// Pour une position d'offrandes, trois façons de choisir sa mise sont comparées :
// - « bot » : la mise du bot actuel (`Bot::choose`) ;
// - « A » : pour chaque mise candidate, l'enchère est jouée jusqu'au bout (chaque joueur mise selon
//   `--policy`, dans l'ordre réel, avec les délogements), puis le réseau juge la position au début de
//   la phase d'actions ;
// - « B » : comme A, puis tout le cycle d'actions est joué dans l'ordre réel de la file par `--turn-bot`,
//   et le réseau juge la position au début du cycle suivant.
// La pioche et les dieux cachés sont remélangés à chaque simulation (information cachée).
// Outil de mesure : il ne change rien au jeu des bots.

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "iraklia/bots/bot.hpp"
#include "iraklia/bots/features.hpp"
#include "iraklia/bots/replay.hpp"
#include "iraklia/bots/value_net.hpp"
#include "iraklia/engine.hpp"
#include "iraklia/json_io.hpp"
#include "iraklia/legal.hpp"
#include "iraklia/sink.hpp"

using namespace iraklia;
using namespace iraklia::bots;

namespace {

#ifdef _MSC_VER
#pragma warning(disable : 4324)  // State est aligné : remplissage attendu
#endif

struct Options {
    std::filesystem::path log;
    std::filesystem::path export_dir;          // avec --log : écrit les positions (sans le journal ni ses jetons)
    std::vector<std::filesystem::path> positions;  // positions exportées à rejouer
    std::vector<std::size_t> steps;
    bool measure = false;
    bool only_bot = false;  // seulement la mise du bot (pas de A ni de B)
    unsigned players = 2;
    unsigned games = 8;
    unsigned per_game = 6;    // positions d'offrandes gardées par partie
    unsigned max_cycle = 8;   // on arrête les parties de mesure à ce cycle
    unsigned threads = 8;
    unsigned rollouts = 1;
    unsigned max_over = 2;    // mises candidates : jusqu'à la plus petite mise du dieu + max_over
    std::string bot;
    std::string policy;    // qui complète l'enchère (vide : `--bot`)
    std::string turn_bot;  // qui joue le cycle d'actions pour B (vide : pas de B)
    std::filesystem::path net;
    std::filesystem::path maps = MAPS_DIR;
    std::filesystem::path out;
    std::uint64_t seed = 1;
};

bool parse(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string flag = argv[i];
        if (flag == "--measure") {
            o.measure = true;
            continue;
        }
        if (flag == "--trace") {
            set_auction_trace(true);
            continue;
        }
        if (flag == "--only-bot") {
            o.only_bot = true;
            continue;
        }
        if (i + 1 >= argc) return false;
        const std::string v = argv[++i];
        if (flag == "--log") o.log = v;
        else if (flag == "--export") o.export_dir = v;
        else if (flag == "--position") o.positions.emplace_back(v);
        else if (flag == "--bot") o.bot = v;
        else if (flag == "--policy") o.policy = v;
        else if (flag == "--turn-bot") o.turn_bot = v;
        else if (flag == "--net") o.net = v;
        else if (flag == "--maps") o.maps = v;
        else if (flag == "--out") o.out = v;
        else if (flag == "--players") o.players = static_cast<unsigned>(std::stoul(v));
        else if (flag == "--games") o.games = static_cast<unsigned>(std::stoul(v));
        else if (flag == "--per-game") o.per_game = static_cast<unsigned>(std::stoul(v));
        else if (flag == "--max-cycle") o.max_cycle = static_cast<unsigned>(std::stoul(v));
        else if (flag == "--threads") o.threads = static_cast<unsigned>(std::stoul(v));
        else if (flag == "--max-over") o.max_over = static_cast<unsigned>(std::stoul(v));
        else if (flag == "--rollouts") o.rollouts = static_cast<unsigned>(std::stoul(v));
        else if (flag == "--seed") o.seed = std::stoull(v);
        else if (flag == "--steps") {
            std::stringstream stream(v);
            for (std::string item; std::getline(stream, item, ',');) o.steps.push_back(std::stoul(item));
        } else return false;
    }
    return !o.bot.empty() && !o.net.empty() && (o.measure || !o.log.empty() || !o.positions.empty());
}

double seconds_since(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

std::string bid_text(const PlaceBid& bid) {
    return std::string(to_string(bid.god)) + ":" + std::to_string(bid.amount);
}

struct Candidate {
    PlaceBid bid;
    double a = 0;  // jugement au début des actions
    double b = 0;  // jugement au début du cycle suivant
};

struct Result {
    unsigned legal = 0;
    PlaceBid now{};
    double t_now = 0, t_auction = 0, t_cycle = 0;
    unsigned auction_bids = 0, cycle_actions = 0;
    std::vector<Candidate> candidates;
    [[nodiscard]] const Candidate* best(bool b) const {
        const Candidate* top = nullptr;
        for (const Candidate& c : candidates)
            if (top == nullptr || (b ? c.b > top->b : c.a > top->a)) top = &c;
        return top;
    }
};

class Lab {
public:
    Lab(const Board& board, const Options& o, std::shared_ptr<const ValueNet> net)
        : board_(board), options_(o), net_(std::move(net)) {
        for (unsigned seat = 0; seat < kMaxPlayers; ++seat) {
            now_.push_back(make_bot(o.bot));
            policy_.push_back(make_bot(o.policy.empty() ? o.bot : o.policy));
            if (!o.turn_bot.empty()) turn_.push_back(make_bot(o.turn_bot));
        }
    }

    [[nodiscard]] double judge(const State& state, PlayerId player) const {
        if (state.phase == Phase::finished) {
            const int winners = std::popcount(static_cast<unsigned>(state.winners));
            return ((state.winners >> (player - 1U)) & 1U) != 0 && winners > 0 ? 1.0 / winners : 0.0;
        }
        encode(board_, state, player, features_);
        return net_->predict(features_);
    }

    Result study(const State& state, std::uint64_t seed) {
        Result result;
        const PlayerId me = current_player(state);
        Pcg32Rng thinking(seed);
        legal_actions(board_, state, *list_);
        std::array<unsigned, 8> lowest;
        lowest.fill(1000);
        for (const Action& action : *list_) {
            const PlaceBid bid = action.get<PlaceBid>();
            lowest[static_cast<std::size_t>(bid.god)] = std::min<unsigned>(lowest[static_cast<std::size_t>(bid.god)], bid.amount);
            ++result.legal;
        }
        std::vector<Action> candidates;
        for (const Action& action : *list_) {
            const PlaceBid bid = action.get<PlaceBid>();
            if (bid.amount <= lowest[static_cast<std::size_t>(bid.god)] + options_.max_over) candidates.push_back(action);
        }
        auto start = std::chrono::steady_clock::now();
        result.now = now_[me - 1U]->choose(board_, state, thinking).get<PlaceBid>();
        result.t_now = seconds_since(start);

        NullSink sink;
        if (options_.only_bot) candidates.clear();
        for (const Action& first : candidates) {
            Candidate candidate{first.get<PlaceBid>(), 0, 0};
            for (unsigned r = 0; r < options_.rollouts; ++r) {
                Pcg32Rng dice(seed * 7919ULL + r * 104729ULL + 17);
                State s = state;
                shuffle(dice, s.creature_draw.span());
                shuffle(dice, s.gods_hidden.span());
                start = std::chrono::steady_clock::now();
                bool ok = apply(board_, s, first, dice, sink) == ErrorCode::ok;
                for (unsigned guard = 0; ok && s.phase == Phase::offerings && guard < 200; ++guard) {
                    const Action action = policy_[current_player(s) - 1U]->choose(board_, s, thinking);
                    ok = apply(board_, s, action, dice, sink) == ErrorCode::ok;
                    ++result.auction_bids;
                }
                result.t_auction += seconds_since(start);
                candidate.a += judge(s, me);
                if (!turn_.empty()) {
                    start = std::chrono::steady_clock::now();
                    for (unsigned guard = 0; ok && s.phase == Phase::actions && guard < 3000; ++guard) {
                        const Action action = turn_[current_player(s) - 1U]->choose(board_, s, thinking);
                        ok = apply(board_, s, action, dice, sink) == ErrorCode::ok;
                        ++result.cycle_actions;
                    }
                    result.t_cycle += seconds_since(start);
                    candidate.b += judge(s, me);
                }
            }
            candidate.a /= options_.rollouts;
            candidate.b /= options_.rollouts;
            result.candidates.push_back(candidate);
        }
        return result;
    }

    [[nodiscard]] std::string describe(const State& state) const {
        std::ostringstream out;
        out << "cycle " << state.cycle << ", au tour du joueur " << unsigned{current_player(state)} << " ; ordre :";
        for (const PlayerId p : state.turn_order) out << " " << unsigned{p};
        out << " ; dieux (tête de file d'abord) :";
        for (const God god : state.gods_visible) out << " " << to_string(god);
        out << " ; piste :";
        for (const Creature creature : state.creature_track) out << " " << to_string(creature);
        out << "\n  or :";
        for (PlayerId p = 1; p <= state.player_count; ++p) out << " J" << unsigned{p} << "=" << state.player(p).gold;
        out << " ; mises :";
        for (std::size_t g = 0; g < state.bids.size(); ++g)
            if (state.bids[g].player != 0)
                out << " " << to_string(static_cast<God>(g)) << "=J" << unsigned{state.bids[g].player} << ":"
                    << unsigned{state.bids[g].amount};
        out << " ; Apollon :";
        for (const PlayerId p : state.apollo_order) out << " J" << unsigned{p};
        if (state.displaced.player != 0) out << " ; délogé : J" << unsigned{state.displaced.player};
        return out.str();
    }

private:
    const Board& board_;
    const Options& options_;
    std::shared_ptr<const ValueNet> net_;
    std::vector<std::unique_ptr<Bot>> now_, policy_, turn_;
    std::unique_ptr<ActionList> list_ = std::make_unique<ActionList>();
    mutable Features features_{};
};

void print_result(std::ostream& out, const Result& r, bool with_b) {
    out << "  mise du bot actuel : " << bid_text(r.now) << " (" << r.t_now << " s) ; " << r.legal << " mises légales, "
        << r.candidates.size() << " candidates\n";
    if (r.candidates.empty()) return;
    out << "  candidate\tA (début des actions)" << (with_b ? "\tB (cycle suivant)" : "") << "\n";
    for (const Candidate& c : r.candidates) {
        out << "  " << bid_text(c.bid) << "\t" << 100.0 * c.a << " %";
        if (with_b) out << "\t" << 100.0 * c.b << " %";
        out << "\n";
    }
    out << "  choix A : " << bid_text(r.best(false)->bid) << " (" << r.t_auction << " s, " << r.auction_bids
        << " mises simulées)";
    if (with_b)
        out << " ; choix B : " << bid_text(r.best(true)->bid) << " (" << r.t_auction + r.t_cycle << " s, " << r.cycle_actions
            << " actions simulées)";
    out << "\n";
}

int run_log(const Options& o, std::shared_ptr<const ValueNet> net) {
    std::ifstream in(o.log);
    if (!in) return std::fprintf(stderr, "impossible d'ouvrir %s\n", o.log.string().c_str()), 1;
    auto game = parse_game_log(in);
    if (!game) return std::fprintf(stderr, "journal : %s\n", game.error().c_str()), 1;
    auto board = load_board(o.maps / (std::to_string(game->players) + "p.json"));
    if (!board) return std::fprintf(stderr, "carte : %s\n", board.error().c_str()), 1;
    board->rules = game->rules;
    auto replay = replay_game(*board, *game);
    if (!replay) return std::fprintf(stderr, "relecture : %s\n", replay.error().c_str()), 1;
    Lab lab(*board, o, net);
    std::ostringstream out;
    for (const std::size_t index : o.steps) {
        if (index >= replay->steps.size() || replay->steps[index].state.phase != Phase::offerings) {
            out << "étape " << index << " : pas une position d'offrandes\n";
            continue;
        }
        const ReplayStep& step = replay->steps[index];
        if (!o.export_dir.empty()) {
            std::filesystem::create_directories(o.export_dir);
            const nlohmann::json position = {{"players", game->players},
                                             {"rules", rules_to_json(game->rules)},
                                             {"played", action_to_json(*board, step.action)},
                                             {"state", snapshot(*board, step.state)}};
            std::ofstream(o.export_dir / (game->room.substr(0, game->room.find('-')) + "-" + std::to_string(index) + ".json"),
                          std::ios::binary)
                << position.dump(1) << '\n';
        }
        out << "étape " << index << " : " << lab.describe(step.state) << "\n  joué dans la partie : "
            << bid_text(step.action.get<PlaceBid>()) << "\n";
        print_result(out, lab.study(step.state, o.seed + index), !o.turn_bot.empty());
    }
    if (o.out.empty()) std::fputs(out.str().c_str(), stdout);
    else std::ofstream(o.out, std::ios::binary) << out.str();
    return 0;
}

int run_positions(const Options& o, std::shared_ptr<const ValueNet> net) {
    std::ostringstream out;
    for (const std::filesystem::path& file : o.positions) {
        std::ifstream in(file);
        if (!in) return std::fprintf(stderr, "impossible d'ouvrir %s\n", file.string().c_str()), 1;
        const nlohmann::json position = nlohmann::json::parse(in, nullptr, false);
        if (position.is_discarded()) return std::fprintf(stderr, "%s : JSON invalide\n", file.string().c_str()), 1;
        auto board = load_board(o.maps / (std::to_string(position.at("players").get<unsigned>()) + "p.json"));
        if (!board) return std::fprintf(stderr, "carte : %s\n", board.error().c_str()), 1;
        auto rules = rules_from_json(position.at("rules"));
        if (!rules) return std::fprintf(stderr, "règles : %s\n", rules.error().c_str()), 1;
        board->rules = *rules;
        auto state = state_from_snapshot(*board, position.at("state"));
        if (!state) return std::fprintf(stderr, "%s : %s\n", file.string().c_str(), state.error().c_str()), 1;
        Lab lab(*board, o, net);
        out << file.filename().string() << " : " << lab.describe(*state) << "\n  joué dans la partie : "
            << position.at("played").dump() << "\n";
        print_result(out, lab.study(*state, o.seed), !o.turn_bot.empty());
    }
    if (o.out.empty()) std::fputs(out.str().c_str(), stdout);
    else std::ofstream(o.out, std::ios::binary) << out.str();
    return 0;
}

int run_measure(const Options& o, std::shared_ptr<const ValueNet> net) {
    auto board = load_board(o.maps / (std::to_string(o.players) + "p.json"));
    if (!board) return std::fprintf(stderr, "carte : %s\n", board.error().c_str()), 1;
    std::mutex lock;
    std::vector<std::string> lines;
    double t_now = 0, t_a = 0, t_b = 0, legal = 0, candidates = 0, same_a = 0, same_b = 0;
    unsigned count = 0;
    std::atomic<unsigned> next{0};
    std::vector<std::thread> workers;
    for (unsigned t = 0; t < o.threads; ++t) {
        workers.emplace_back([&] {
            Lab lab(*board, o, net);
            for (unsigned game = next++; game < o.games; game = next++) {
                // Une partie du bot actuel, jusqu'au cycle `max_cycle` ; des positions d'offrandes au hasard.
                std::vector<std::unique_ptr<Bot>> bots;
                for (unsigned i = 0; i < o.players; ++i) bots.push_back(make_bot(o.bot));
                const std::uint64_t seed = o.seed * 1000003ULL + game;
                Pcg32Rng rng(seed), thinking(seed ^ 0x9e3779b97f4a7c15ULL), pick(seed + 99);
                NullSink sink;
                State state = *new_game(*board, rng, sink);
                std::vector<State> kept;
                unsigned seen = 0;
                for (unsigned step = 0; step < 20000 && state.phase != Phase::finished && state.cycle <= o.max_cycle; ++step) {
                    if (state.phase == Phase::offerings) {
                        // échantillonnage en réservoir : `per_game` positions au hasard parmi celles vues
                        ++seen;
                        if (kept.size() < o.per_game) kept.push_back(state);
                        else if (const unsigned slot = pick.below(seen); slot < o.per_game) kept[slot] = state;
                    }
                    const Action action = bots[current_player(state) - 1U]->choose(*board, state, thinking);
                    if (apply(*board, state, action, rng, sink) != ErrorCode::ok) break;
                }
                for (std::size_t k = 0; k < kept.size(); ++k) {
                    const Result r = lab.study(kept[k], seed + k);
                    std::ostringstream line;
                    line << o.players << '\t' << game << '\t' << kept[k].cycle << '\t' << r.legal << '\t' << r.candidates.size()
                         << '\t' << r.t_now << '\t' << r.t_auction << '\t' << r.t_auction + r.t_cycle << '\t' << r.auction_bids
                         << '\t' << r.cycle_actions << '\t' << bid_text(r.now) << '\t' << bid_text(r.best(false)->bid) << '\t'
                         << (o.turn_bot.empty() ? std::string("-") : bid_text(r.best(true)->bid));
                    const std::lock_guard guard(lock);
                    lines.push_back(line.str());
                    ++count;
                    t_now += r.t_now;
                    t_a += r.t_auction;
                    t_b += r.t_auction + r.t_cycle;
                    legal += r.legal;
                    candidates += static_cast<double>(r.candidates.size());
                    same_a += r.best(false)->bid.god == r.now.god ? 1 : 0;
                    same_b += !o.turn_bot.empty() && r.best(true)->bid.god == r.now.god ? 1 : 0;
                    std::fprintf(stderr, "%s\n", line.str().c_str());
                }
            }
        });
    }
    for (std::thread& worker : workers) worker.join();
    std::ostringstream out;
    out << "joueurs\tpartie\tcycle\tlegales\tcandidates\tt_bot\tt_A\tt_B\tmises_sim\tactions_sim\tbot\tA\tB\n";
    for (const std::string& line : lines) out << line << '\n';
    if (count > 0) {
        out << "# " << o.players << " joueurs, " << count << " positions : mises légales " << legal / count << ", candidates "
            << candidates / count << " ; temps moyen par décision : bot actuel " << t_now / count << " s, A " << t_a / count
            << " s, B " << t_b / count << " s ; même dieu que le bot : A " << 100.0 * same_a / count << " %, B "
            << 100.0 * same_b / count << " %\n";
    }
    if (o.out.empty()) std::fputs(out.str().c_str(), stdout);
    else std::ofstream(o.out, std::ios::binary) << out.str();
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    Options o;
    try {
        if (!parse(argc, argv, o)) throw std::invalid_argument("options");
    } catch (const std::exception&) {
        std::fprintf(stderr,
                     "usage : iraklia-bidlab (--log partie.jsonl --steps 64,65 | --measure --players N --games G)\n"
                     "        --bot NOM --net réseau.bin [--policy NOM] [--turn-bot NOM] [--rollouts R] [--threads T]\n"
                     "        [--per-game K] [--max-cycle C] [--seed S] [--out fichier]\n");
        return 2;
    }
    auto net = ValueNet::load(o.net);
    if (!net) return std::fprintf(stderr, "réseau : %s\n", net.error().c_str()), 1;
    if (!make_bot(o.bot) || (!o.policy.empty() && !make_bot(o.policy)) || (!o.turn_bot.empty() && !make_bot(o.turn_bot)))
        return std::fprintf(stderr, "bot invalide\n"), 1;
    return o.measure ? run_measure(o, *net) : !o.positions.empty() ? run_positions(o, *net) : run_log(o, *net);
}
