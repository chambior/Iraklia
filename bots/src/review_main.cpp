// Relit une partie jouée sur le serveur et compare les coups des joueurs à ceux d'un bot.
//
//   iraklia-review partie.jsonl --seats 1,3 --out rapport.md
//
// Pour chaque tour d'un siège étudié (une suite de coups du même joueur), le bot rejoue le tour
// depuis la même position et avec les mêmes dés ; le réseau de valeur estime la part de victoire du
// joueur à la fin du tour humain et à la fin du tour du bot. Les plus gros écarts sont les moments à
// regarder : soit le bot se trompe (il lui manque un principe), soit le joueur.

#include <algorithm>
#include <bit>
#include <span>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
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

struct Options {
    std::filesystem::path log;
    std::string bot = "look@bots/weights/tuned-v3.json#bots/weights/value-v3.bin";
    std::filesystem::path net = "bots/weights/value-v3.bin";
    std::vector<PlayerId> seats;  // vide : tous les humains
    std::filesystem::path maps = MAPS_DIR;
    std::filesystem::path out;  // vide : sortie standard
    std::filesystem::path bids;  // non vide : chaque mise d'un siège de bot, jouée et rejouée (TSV)
    std::vector<PlayerId> bot_seats;  // sièges des bots pour `--bids` (vide : ceux que le journal marque)
    std::uint64_t seed = 1;     // hasard de réflexion du bot
    unsigned top = 15;
};

bool parse(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string flag = argv[i];
        if (flag == "--help" || flag == "-h") return false;
        if (!flag.starts_with("--")) {
            options.log = flag;
            continue;
        }
        if (i + 1 >= argc) return false;
        const char* text = argv[++i];
        if (flag == "--bot") options.bot = text;
        else if (flag == "--net") options.net = text;
        else if (flag == "--maps") options.maps = text;
        else if (flag == "--out") options.out = text;
        else if (flag == "--bids") options.bids = text;
        else if (flag == "--seed") options.seed = std::strtoull(text, nullptr, 10);
        else if (flag == "--top") options.top = static_cast<unsigned>(std::strtoul(text, nullptr, 10));
        else if (flag == "--bot-seats") {
            std::stringstream stream(text);
            for (std::string item; std::getline(stream, item, ',');)
                options.bot_seats.push_back(static_cast<PlayerId>(std::strtoul(item.c_str(), nullptr, 10)));
        } else if (flag == "--seats") {
            std::stringstream stream(text);
            for (std::string item; std::getline(stream, item, ',');)
                options.seats.push_back(static_cast<PlayerId>(std::strtoul(item.c_str(), nullptr, 10)));
        } else return false;
    }
    return !options.log.empty();
}

std::string show(const Board& board, const Action& action) {
    nlohmann::json json = action_to_json(board, action);
    json.erase("player");
    return json.dump();
}

std::string kind_of(const Board& board, const Action& action) {
    return action_to_json(board, action).value("_", "?");
}

struct Turn {
    std::size_t first = 0;  // indices dans Replay::steps
    std::size_t last = 0;
    PlayerId player = 0;
    std::uint16_t cycle = 0;
    std::vector<Action> human;
    std::vector<Action> bot;
    double human_value = 0;
    double bot_value = 0;
};

class Judge {
public:
    explicit Judge(std::shared_ptr<const ValueNet> net) : net_(std::move(net)) {}
    /// Part de victoire estimée de `player` (exacte si la partie est finie).
    double operator()(const Board& board, const State& state, PlayerId player) const {
        if (state.phase == Phase::finished) {
            const int winners = std::popcount(static_cast<unsigned>(state.winners));
            return ((state.winners >> (player - 1U)) & 1U) != 0 && winners > 0 ? 1.0 / winners : 0.0;
        }
        encode(board, state, player, features_);
        return net_->predict(features_);
    }

private:
    std::shared_ptr<const ValueNet> net_;
    mutable Features features_{};
};

std::string percent(double value) {
    char text[16];
    std::snprintf(text, sizeof text, "%.0f %%", 100.0 * value);
    return text;
}

std::string join(const Board& board, const std::vector<Action>& actions) {
    std::string out;
    for (const Action& action : actions) {
        if (!out.empty()) out += "<br>";
        out += "`" + show(board, action) + "`";
    }
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parse(argc, argv, options)) {
        std::fprintf(stderr,
                     "usage : iraklia-review partie.jsonl [--seats 1,3] [--bot nom] [--net réseau.bin] "
                     "[--out rapport.md] [--top 15] [--maps dossier] [--seed n] [--bids mises.tsv] [--bot-seats 1,2]\n");
        return 2;
    }
    std::ifstream in(options.log);
    if (!in) {
        std::fprintf(stderr, "impossible d'ouvrir %s\n", options.log.string().c_str());
        return 1;
    }
    auto game = parse_game_log(in);
    if (!game) {
        std::fprintf(stderr, "journal : %s\n", game.error().c_str());
        return 1;
    }
    auto board = load_board(options.maps / (std::to_string(game->players) + "p.json"));
    if (!board) {
        std::fprintf(stderr, "carte : %s\n", board.error().c_str());
        return 1;
    }
    board->rules = game->rules;  // le bot réfléchit avec les règles de la partie
    auto replay = replay_game(*board, *game);
    if (!replay) {
        std::fprintf(stderr, "relecture : %s\n", replay.error().c_str());
        return 1;
    }
    auto net = ValueNet::load(options.net);
    if (!net) {
        std::fprintf(stderr, "réseau : %s\n", net.error().c_str());
        return 1;
    }
    // Un bot à recherche sans réseau dans son nom juge avec `--net`, comme le bot qui a joué la partie
    // (sinon il jugerait à la main et ne retrouverait pas ses propres coups : 25 % des mises au lieu de 70 %).
    if (options.bot.find('#') == std::string::npos &&
        (options.bot.starts_with("look") || options.bot.starts_with("beam") || options.bot.starts_with("plan"))) {
        options.bot += "#" + options.net.generic_string();
    }
    auto bot = make_bot(options.bot);
    if (!bot) {
        std::fprintf(stderr, "bot inconnu : %s\n", options.bot.c_str());
        return 1;
    }
    if (options.seats.empty())
        for (PlayerId seat = 1; seat <= game->players; ++seat)
            if (!game->bots[seat - 1U]) options.seats.push_back(seat);
    const auto studied = [&](PlayerId player) {
        return std::ranges::find(options.seats, player) != options.seats.end();
    };
    const Judge judge(*net);
    const auto& steps = replay->steps;
    const auto state_after = [&](std::size_t index) -> const State& {
        return index + 1 < steps.size() ? steps[index + 1].state : replay->final_state;
    };
    Pcg32Rng thinking(options.seed);
    NullSink sink;

    // Accord coup par coup : le bot aurait-il joué exactement la même action ?
    std::map<std::string, std::pair<unsigned, unsigned>> agreement;  // type -> (même coup, coups)
    std::map<PlayerId, std::pair<unsigned, unsigned>> agreement_by_seat;
    for (const ReplayStep& step : steps) {
        const PlayerId player = current_player(step.state);
        if (!studied(player)) continue;
        const bool same = bot->choose(*board, step.state, thinking) == step.action;
        auto& kind = agreement[kind_of(*board, step.action)];
        auto& seat = agreement_by_seat[player];
        kind.first += same ? 1U : 0U;
        ++kind.second;
        seat.first += same ? 1U : 0U;
        ++seat.second;
    }

    // Mises des sièges de bots : le dieu joué et celui du bot rejoué, avec qui le tenait (h : un humain).
    if (!options.bids.empty()) {
        std::ofstream tsv(options.bids);
        tsv << "seq\tcycle\tjoueur\tjoue\tjoue_tenu_par\tbot\tbot_tenu_par\n";
        const auto is_bot = [&](PlayerId seat) {
            return options.bot_seats.empty() ? game->bots[seat - 1U] : std::ranges::find(options.bot_seats, seat) != options.bot_seats.end();
        };
        const auto describe = [&](const State& state, const Action& action, std::string& holder) {
            const PlaceBid bid = action.get<PlaceBid>();
            const PlayerId held = state.bids[static_cast<std::size_t>(bid.god)].player;
            holder = held == 0 ? "-" : (is_bot(held) ? "b" : "h");
            return std::string(to_string(bid.god)) + ":" + std::to_string(bid.amount);
        };
        for (std::size_t i = 0; i < steps.size(); ++i) {
            const ReplayStep& step = steps[i];
            if (step.action.kind() != ActionKind::place_bid) continue;
            const PlayerId player = current_player(step.state);
            if (!is_bot(player)) continue;
            const Action chosen = bot->choose(*board, step.state, thinking);
            if (chosen.kind() != ActionKind::place_bid) continue;
            std::string played_holder, bot_holder;
            const std::string played = describe(step.state, step.action, played_holder);
            const std::string mine = describe(step.state, chosen, bot_holder);
            tsv << i << '\t' << step.state.cycle << '\t' << unsigned{player} << '\t' << played << '\t' << played_holder << '\t'
                << mine << '\t' << bot_holder << '\n';
        }
    }

    // Tours : le bot rejoue chaque tour humain depuis la même position, avec les mêmes dés.
    std::vector<Turn> turns;
    for (std::size_t i = 0; i < steps.size();) {
        const PlayerId player = current_player(steps[i].state);
        std::size_t j = i;
        while (j + 1 < steps.size() && current_player(steps[j + 1].state) == player) ++j;
        if (studied(player)) {
            Turn turn{i, j, player, steps[i].state.cycle, {}, {}, 0, 0};
            for (std::size_t k = i; k <= j; ++k) turn.human.push_back(steps[k].action);
            turn.human_value = judge(*board, state_after(j), player);
            State state = steps[i].state;
            Pcg32Rng dice = steps[i].rng;
            while (state.phase != Phase::finished && current_player(state) == player && turn.bot.size() < 200) {
                const Action action = bot->choose(*board, state, thinking);
                if (apply(*board, state, action, dice, sink) != ErrorCode::ok) break;
                turn.bot.push_back(action);
            }
            turn.bot_value = judge(*board, state, player);
            turns.push_back(std::move(turn));
        }
        i = j + 1;
    }

    std::ostringstream out;
    out << "# Relecture de " << game->room << " (" << game->players << " joueurs)\n\n";
    out << "Joueurs : ";
    for (unsigned seat = 1; seat <= game->players; ++seat)
        out << (seat > 1 ? ", " : "") << seat << ". " << game->names[seat - 1U];
    out << ". Vainqueur(s) : ";
    for (unsigned seat = 1; seat <= game->players; ++seat)
        if ((replay->final_state.winners >> (seat - 1U)) & 1U) out << game->names[seat - 1U] << " ";
    out << "\n\nBot : `" << options.bot << "` ; réseau d'estimation : `" << options.net.generic_string()
        << "`. " << steps.size() << " actions rejouées, événements identiques au journal";
    if (replay->undone > 0) out << " (" << replay->undone << " coups annulés en cours de tour, non comptés)";
    out << ".\n\n";

    out << "## Part de victoire estimée au début de chaque cycle\n\n";
    out << "Estimation du réseau pour chaque joueur, ramenée à 100 % au total.\n\n| cycle |";
    for (unsigned seat = 1; seat <= game->players; ++seat) out << " " << game->names[seat - 1U] << " |";
    out << "\n|---|";
    for (unsigned seat = 1; seat <= game->players; ++seat) out << "---|";
    out << "\n";
    std::uint16_t shown = 0;
    for (const ReplayStep& step : steps) {
        if (step.state.cycle == shown) continue;
        shown = step.state.cycle;
        std::vector<double> values;
        double total = 0;
        for (PlayerId seat = 1; seat <= game->players; ++seat) {
            values.push_back(judge(*board, step.state, seat));
            total += values.back();
        }
        out << "| " << shown << " |";
        for (const double value : values) out << " " << percent(total > 0 ? value / total : 0) << " |";
        out << "\n";
    }

    out << "\n## Accord coup par coup\n\nLe bot, dans la position exacte, aurait-il joué la même action ?\n\n";
    out << "| siège | même coup | coups |\n|---|---|---|\n";
    for (const auto& [seat, count] : agreement_by_seat)
        out << "| " << game->names[seat - 1U] << " | " << count.first << " (" << percent(double(count.first) / count.second)
            << ") | " << count.second << " |\n";
    out << "\n| type de coup | même coup | coups |\n|---|---|---|\n";
    for (const auto& [kind, count] : agreement)
        out << "| " << kind << " | " << count.first << " (" << percent(double(count.first) / count.second) << ") | "
            << count.second << " |\n";

    std::vector<const Turn*> sorted;
    for (const Turn& turn : turns) sorted.push_back(&turn);
    std::ranges::sort(sorted, [](const Turn* a, const Turn* b) {
        return a->bot_value - a->human_value > b->bot_value - b->human_value;
    });
    const auto table = [&](std::span<const Turn* const> rows) {
        out << "| cycle | joueur | coups joués | coups du bot | fin de tour : joueur | fin de tour : bot |\n";
        out << "|---|---|---|---|---|---|\n";
        for (const Turn* turn : rows)
            out << "| " << turn->cycle << " | " << game->names[turn->player - 1U] << " | " << join(*board, turn->human)
                << " | " << join(*board, turn->bot) << " | " << percent(turn->human_value) << " | "
                << percent(turn->bot_value) << " |\n";
    };
    const std::size_t top = std::min<std::size_t>(options.top, sorted.size());
    out << "\n## Les tours où le bot préfère nettement son plan\n\n"
           "Part de victoire estimée par le réseau à la fin du tour, si on joue le tour du joueur ou celui "
           "du bot (mêmes dés). Le réseau se trompe aussi : à examiner, pas à croire.\n\n";
    table(std::span(sorted).first(top));
    out << "\n## Les tours où le joueur fait nettement mieux que le bot\n\n";
    std::vector<const Turn*> reversed(sorted.rbegin(), sorted.rend());
    table(std::span(reversed).first(top));

    out << "\n## Tous les tours étudiés\n\n";
    std::vector<const Turn*> all;
    for (const Turn& turn : turns) all.push_back(&turn);
    table(all);

    if (!game->rejections.empty()) {
        out << "\n## Coups refusés par le moteur\n\n| seq | joueur | coup | raison |\n|---|---|---|---|\n";
        for (const LoggedRejection& rejection : game->rejections) {
            nlohmann::json action = rejection.action;
            action.erase("player");
            out << "| " << rejection.seq << " | " << game->names[rejection.player - 1U] << " | `" << action.dump()
                << "` | " << rejection.reason << " |\n";
        }
    }

    if (options.out.empty()) {
        std::fputs(out.str().c_str(), stdout);
    } else {
        std::ofstream file(options.out, std::ios::binary);
        file << out.str();
        std::fprintf(stderr, "rapport écrit dans %s (%zu tours étudiés)\n", options.out.string().c_str(), turns.size());
    }
    return 0;
}
