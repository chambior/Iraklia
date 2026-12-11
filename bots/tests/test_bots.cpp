// Les bots et l'arène : les parties vont à leur terme, sont reproductibles, et l'évaluation
// donne un sens aux scores.

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <fstream>
#include <map>
#include <filesystem>
#include <memory>
#include <vector>

#include "iraklia/bots/arena.hpp"
#include "iraklia/bots/evaluation.hpp"
#include "iraklia/bots/offerings.hpp"
#include "iraklia/engine.hpp"
#include "iraklia/json_io.hpp"
#include "iraklia/legal.hpp"
#include "iraklia/queries.hpp"
#include "iraklia/sink.hpp"

using namespace iraklia;
using namespace iraklia::bots;

namespace {

Board board_for(unsigned players) {
    auto board = load_board(std::filesystem::path(MAPS_DIR) / (std::to_string(players) + "p.json"));
    REQUIRE(board.has_value());
    return *board;
}

std::vector<std::unique_ptr<Bot>> seats(unsigned players, std::string_view first, std::string_view others) {
    std::vector<std::unique_ptr<Bot>> out;
    for (unsigned i = 0; i < players; ++i) out.push_back(make_bot(i == 0 ? first : others));
    return out;
}

}  // namespace

TEST_CASE("les bots connus se fabriquent, les autres non", "[bots]") {
    for (const std::string_view name : bot_names()) {
        const auto bot = make_bot(name);
        REQUIRE(bot);
        REQUIRE(bot->name() == name);
    }
    REQUIRE(make_bot("inconnu") == nullptr);
    REQUIRE(make_bot("beam:3:2"));
    REQUIRE(make_bot("beam:3:2:4"));
    REQUIRE(make_bot("beam:3:2:0"));
    REQUIRE(make_bot("look"));
    for (const char* bad : {"beam:", "beam:3", "beam:0:2", "beam:3:0", "beam:a:b", "beam:3:2x", "beam:3:2:4:1", "beam:3:2:", "beam:3:2:x"}) {
        INFO(bad);
        REQUIRE(make_bot(bad) == nullptr);
    }
}

TEST_CASE("les poids se sauvent et se relisent, et un bot peut les prendre d'un fichier", "[bots][evaluation]") {
    Weights weights;
    for (std::size_t i = 0; i < Weights::kCount; ++i) weights.at(i) = 1.0 + 0.25 * static_cast<double>(i);
    const auto file = std::filesystem::temp_directory_path() / "iraklia-test-weights.json";
    REQUIRE(save_weights(file, weights).has_value());
    const auto loaded = load_weights(file);
    REQUIRE(loaded.has_value());
    for (std::size_t i = 0; i < Weights::kCount; ++i) REQUIRE(loaded->at(i) == weights.at(i));
    REQUIRE(make_bot("heuristic@" + file.string()));
    REQUIRE(make_bot("beam:2:2@" + file.string()));

    {  // un poids absent garde sa valeur par défaut
        std::ofstream(file) << R"({"island": 9.5})";
        const auto partial = load_weights(file);
        REQUIRE(partial.has_value());
        REQUIRE(partial->island == 9.5);
        REQUIRE(partial->metropolis == Weights{}.metropolis);
    }
    {  // fichier invalide, poids non numérique, fichier absent
        std::ofstream(file) << "pas du json";
        REQUIRE_FALSE(load_weights(file).has_value());
        std::ofstream(file) << R"({"island": "beaucoup"})";
        REQUIRE_FALSE(load_weights(file).has_value());
        REQUIRE(make_bot("heuristic@" + file.string()) == nullptr);
    }
    std::filesystem::remove(file);
    REQUIRE_FALSE(load_weights(file).has_value());
    REQUIRE(make_bot("random@" + file.string()) == nullptr);
    REQUIRE_FALSE(save_weights(std::filesystem::temp_directory_path() / "dossier-inexistant" / "w.json", weights).has_value());
}

TEST_CASE("les poids réglés par auto-jeu battent ceux écrits à la main", "[bots]") {
    // mesuré : ≈ 79 % à 2 joueurs (tuned-v3 contre tuned-v1) ; on joue 300 parties, sièges alternés
    const Board board = board_for(2);
    const std::string tuned = "heuristic@" + (std::filesystem::path(WEIGHTS_DIR) / "tuned-v3.json").string();
    const std::string reference = "heuristic@" + (std::filesystem::path(WEIGHTS_DIR) / "tuned-v1.json").string();
    REQUIRE(make_bot(tuned));
    unsigned wins = 0;
    constexpr unsigned kGames = 300;
    for (std::uint64_t seed = 1; seed <= kGames; ++seed) {
        const bool first = seed % 2 == 0;
        std::vector<std::unique_ptr<Bot>> bots;
        bots.push_back(make_bot(first ? tuned : reference));
        bots.push_back(make_bot(first ? reference : tuned));
        const GameResult result = play_game(board, bots, seed, 20000);
        REQUIRE(result.finished);
        if ((result.winners & (first ? 1U : 2U)) != 0) ++wins;
    }
    REQUIRE(wins * 100 >= kGames * 53);
}

TEST_CASE("chaque bot mène des parties à leur terme à 2, 3, 4 et 5 joueurs", "[bots]") {
    for (unsigned players = 2; players <= 5; ++players) {
        const Board board = board_for(players);
        for (const std::string_view name : bot_names()) {
            const auto bots = seats(players, name, name);
            for (std::uint64_t seed = 1; seed <= 12; ++seed) {
                const GameResult result = play_game(board, bots, seed, 20000);
                INFO(name << ", " << players << " joueurs, graine " << seed);
                REQUIRE_FALSE(result.failed);
                REQUIRE(result.finished);
                REQUIRE(result.winners != 0);
                REQUIRE(result.winners < (1U << players));
            }
        }
    }
}

TEST_CASE("une partie dépend de sa graine et d'elle seule", "[bots]") {
    const Board board = board_for(4);
    const auto bots = seats(4, "heuristic", "random");
    const GameResult first = play_game(board, bots, 7, 20000);
    const GameResult again = play_game(board, bots, 7, 20000);
    REQUIRE(first.winners == again.winners);
    REQUIRE(first.actions == again.actions);
    REQUIRE(first.cycles == again.cycles);
    bool differs = false;
    for (std::uint64_t seed = 8; seed < 20 && !differs; ++seed) {
        const GameResult other = play_game(board, bots, seed, 20000);
        differs = other.actions != first.actions || other.winners != first.winners;
    }
    REQUIRE(differs);
}

TEST_CASE("la limite d'actions arrête une partie sans la déclarer finie", "[bots]") {
    const Board board = board_for(3);
    const auto bots = seats(3, "random", "random");
    const GameResult result = play_game(board, bots, 1, 10);
    REQUIRE_FALSE(result.finished);
    REQUIRE_FALSE(result.failed);
    REQUIRE(result.actions == 10);
}

TEST_CASE("l'heuristique bat nettement le hasard", "[bots]") {
    // À 2 joueurs le hasard gagne ~4 % des parties : 60 % de victoires sur 100 parties laisse une
    // marge énorme, un échec ici veut dire que l'évaluation ou le bot est cassé.
    const Board board = board_for(2);
    unsigned wins = 0;
    for (std::uint64_t seed = 1; seed <= 100; ++seed) {
        std::vector<std::unique_ptr<Bot>> bots;
        const bool first = seed % 2 == 0;  // on alterne les sièges
        bots.push_back(make_bot(first ? "heuristic" : "random"));
        bots.push_back(make_bot(first ? "random" : "heuristic"));
        const GameResult result = play_game(board, bots, seed, 20000);
        REQUIRE(result.finished);
        const unsigned heuristic_bit = first ? 1U : 2U;
        if ((result.winners & heuristic_bit) != 0) ++wins;
    }
    REQUIRE(wins >= 60);
}

TEST_CASE("la recherche en faisceau bat l'heuristique à un coup", "[bots]") {
    // mesuré : ≈ 61 % de victoires à 2 joueurs ; le seuil laisse de la marge au bruit
    const Board board = board_for(2);
    unsigned wins = 0;
    constexpr unsigned kGames = 300;
    for (std::uint64_t seed = 1; seed <= kGames; ++seed) {
        const bool first = seed % 2 == 0;
        std::vector<std::unique_ptr<Bot>> bots;
        bots.push_back(make_bot(first ? "beam" : "heuristic"));
        bots.push_back(make_bot(first ? "heuristic" : "beam"));
        const GameResult result = play_game(board, bots, seed, 20000);
        REQUIRE(result.finished);
        if ((result.winners & (first ? 1U : 2U)) != 0) ++wins;
    }
    REQUIRE(wins * 100 >= kGames * 52);
}

TEST_CASE("l'évaluation : début de partie symétrique, victoire hors de portée", "[bots][evaluation]") {
    const Board board = board_for(4);
    Pcg32Rng rng(3);
    NullSink sink;
    auto created = new_game(board, rng, sink);
    REQUIRE(created.has_value());
    State state = *created;

    const Evaluation start = evaluate(board, state);
    for (unsigned player = 1; player <= 4; ++player) {
        REQUIRE(start.score[player - 1U] > 0);
        REQUIRE(start.score[player - 1U] < kWinScore);
    }
    // l'avantage est un écart : la somme des avantages sur les joueurs vaut zéro
    double total = 0;
    for (PlayerId player = 1; player <= 4; ++player) total += advantage(start, player, 4);
    REQUIRE(std::abs(total) < 1e-9);

    // une partie finie : les vainqueurs passent devant tout le monde
    state.phase = Phase::finished;
    state.winners = 0b0100;
    const Evaluation end = evaluate(board, state);
    REQUIRE(end.score[2] >= kWinScore);
    for (const unsigned other : {0U, 1U, 3U}) REQUIRE(end.score[other] < kWinScore);
    REQUIRE(advantage(end, 3, 4) > advantage(end, 1, 4));
}

TEST_CASE("les offrandes : ce que chaque dieu permet, à soi et aux autres", "[bots][offerings]") {
    const Board board = board_for(4);
    Pcg32Rng rng(5);
    NullSink sink;
    auto created = new_game(board, rng, sink);
    REQUIRE(created.has_value());
    const State start = *created;
    const Weights weights;

    // au début, aucun dieu ne donne de Métropole
    for (const God god : {God::apollo, God::poseidon, God::ares, God::zeus, God::athena}) {
        REQUIRE(metropolises_with(board, start, 1, god) == 0);
    }

    // 3 types de bâtiments (Port, Forteresse, Temple) et 5 PO : l'Université manquante, donc Athéna
    State state = start;
    state.player(1).gold = 5;
    std::size_t placed = 0;
    for (const IslandId island : board.island_ids) {
        if (placed == 3) break;
        state.island_owner[island] = 1;
        state.buildings[island][0] = placed == 0 ? Building::port : placed == 1 ? Building::fortress : Building::temple;
        ++placed;
    }
    REQUIRE(metropolises_with(board, state, 1, God::athena) == 1);
    REQUIRE(metropolises_with(board, state, 1, God::zeus) == 0);   // le Temple, elle l'a déjà
    REQUIRE(metropolises_with(board, state, 2, God::athena) == 0);
    state.player(1).gold = 1;  // construire coûte 2 PO
    REQUIRE(metropolises_with(board, state, 1, God::athena) == 0);

    // le 4e Philosophe : gratuit avec Athéna s'il y en a déjà 3 ; 4 PO pour en prendre 2
    state = start;
    state.player(1).philosophers = 3;
    REQUIRE(metropolises_with(board, state, 1, God::athena) == 1);
    state.player(1).philosophers = 2;
    state.player(1).gold = 3;
    REQUIRE(metropolises_with(board, state, 1, God::athena) == 0);
    state.player(1).gold = 4;
    REQUIRE(metropolises_with(board, state, 1, God::athena) == 1);

    // Athéna vaut bien plus quand elle donne une Métropole, et on la prive aussi à l'adversaire
    State ready = start;
    ready.player(1).philosophers = 3;
    const double with = god_value(board, ready, 1, God::athena, weights);
    const double without = god_value(board, start, 1, God::athena, weights);
    REQUIRE(with > without + weights.metropolis * 0.9);
    const double denied = god_value(board, ready, 2, God::athena, weights);  // le joueur 2 en prive le joueur 1
    REQUIRE(denied > god_value(board, start, 2, God::athena, weights) + 0.4 * weights.metropolis);

    // une mise coûte : à valeur égale, la moins chère passe devant ; Apollon est gratuit
    const PlaceBid cheap{.player = 1, .god = God::zeus, .amount = 1};
    const PlaceBid dear{.player = 1, .god = God::zeus, .amount = 5};
    REQUIRE(bid_score(board, start, cheap, weights) != bid_score(board, start, dear, weights));
    const PlaceBid apollo{.player = 1, .god = God::apollo, .amount = 0};
    REQUIRE(bid_score(board, start, apollo, weights) == god_value(board, start, 1, God::apollo, weights));
}

TEST_CASE("les mises contextuelles battent les anciennes", "[bots][offerings]") {
    // mesuré : ≈ 69 % à 2 joueurs avec les poids tuned-v1 ; les anciennes mises = smart_bids à 0
    const Board board = board_for(2);
    const auto loaded = load_weights(std::filesystem::path(WEIGHTS_DIR) / "tuned-v1.json");
    REQUIRE(loaded.has_value());
    const Weights smart = *loaded;
    Weights old_bids = smart;
    old_bids.smart_bids = 0.0;
    unsigned wins = 0;
    constexpr unsigned kGames = 300;
    for (std::uint64_t seed = 1; seed <= kGames; ++seed) {
        const bool first = seed % 2 == 0;
        std::vector<std::unique_ptr<Bot>> bots;
        bots.push_back(make_heuristic_bot(first ? smart : old_bids));
        bots.push_back(make_heuristic_bot(first ? old_bids : smart));
        const GameResult result = play_game(board, bots, seed, 20000);
        REQUIRE(result.finished);
        if ((result.winners & (first ? 1U : 2U)) != 0) ++wins;
    }
    REQUIRE(wins * 100 >= kGames * 55);
}

// Diagnostic (caché, lancer avec « [.diag] ») : qui fait perdre les cornes en mer, et comment.
TEST_CASE("diagnostic : cornes en mer perdues", "[.diag]") {
    const Board board = board_for(4);
    const auto loaded = load_weights(std::filesystem::path(WEIGHTS_DIR) / "tuned-v3.json");
    REQUIRE(loaded.has_value());
    std::map<std::string, unsigned> lost;
    unsigned games = 0;
    for (std::uint64_t seed = 1; seed <= 200; ++seed, ++games) {
        std::vector<std::unique_ptr<Bot>> bots;
        for (int i = 0; i < 4; ++i) bots.push_back(make_heuristic_bot(*loaded));
        Pcg32Rng rng(seed), thinking(seed + 77);
        NullSink sink;
        State state = *new_game(board, rng, sink);
        for (int step = 0; step < 20000 && state.phase != Phase::finished; ++step) {
            const PlayerId player = current_player(state);
            const Action action = bots[player - 1U]->choose(board, state, thinking);
            std::array<unsigned, 6> before{};
            for (std::size_t c = 0; c < board.sea.size(); ++c)
                if (board.horns_at_sea[c] && state.fleets[c].owner() != 0) ++before[state.fleets[c].owner()];
            REQUIRE(apply(board, state, action, rng, sink) == ErrorCode::ok);
            std::array<unsigned, 6> after{};
            for (std::size_t c = 0; c < board.sea.size(); ++c)
                if (board.horns_at_sea[c] && state.fleets[c].owner() != 0) ++after[state.fleets[c].owner()];
            for (PlayerId p = 1; p <= 4; ++p) {
                if (after[p] >= before[p]) continue;
                std::string why = p == player ? "par soi : " : "par un autre : ";
                why += std::to_string(static_cast<int>(action.kind()));
                if (action.kind() == ActionKind::buy_creature) {
                    const auto buy = action.get<BuyCreature>();
                    why += " créature " + std::to_string(static_cast<int>(buy.effect.kind()));
                }
                if (action.kind() == ActionKind::move_fleets && p == player) {
                    const auto move = action.get<MoveFleets>();
                    why += move.count == state.fleets[move.origin].count() + move.count ? " (pile entière)" : " (partie)";
                }
                lost[why] += before[p] - after[p];
            }
        }
    }
    std::printf("cornes en mer perdues, %u parties à 4 joueurs (v3) :\n", games);
    for (const auto& [why, n] : lost) std::printf("  %-40s %u\n", why.c_str(), n);
    std::printf("types : move_fleets=%d buy_creature=%d recruit_fleets=%d retreat=%d stand=%d end_turn=%d\n",
                static_cast<int>(ActionKind::move_fleets), static_cast<int>(ActionKind::buy_creature),
                static_cast<int>(ActionKind::recruit_fleets), static_cast<int>(ActionKind::retreat),
                static_cast<int>(ActionKind::stand), static_cast<int>(ActionKind::end_turn));
}

// Diagnostic (caché) : à quelle fréquence les menaces de conquête existent, et les conquêtes de cités.
TEST_CASE("diagnostic : menaces de conquête", "[.diag2]") {
    const auto loaded = load_weights(std::filesystem::path(WEIGHTS_DIR) / "tuned-v3.json");
    REQUIRE(loaded.has_value());
    for (unsigned players : {2U, 4U}) {
        const Board board = board_for(players);
        unsigned states = 0, ares = 0, pegasus = 0, weaker = 0, big = 0, winning = 0, conquests = 0, cities = 0;
        for (std::uint64_t seed = 1; seed <= 200; ++seed) {
            std::vector<std::unique_ptr<Bot>> bots;
            for (unsigned i = 0; i < players; ++i) bots.push_back(make_heuristic_bot(*loaded));
            Pcg32Rng rng(seed), thinking(seed + 77);
            NullSink sink;
            State state = *new_game(board, rng, sink);
            for (int step = 0; step < 20000 && state.phase != Phase::finished; ++step) {
                const PlayerId player = current_player(state);
                if (state.phase == Phase::actions && state.battle.kind == BattleKind::none) {
                    const Threat t = conquest_threat(board, state, player);
                    ++states;
                    ares += t.via_ares;
                    pegasus += t.via_pegasus;
                    weaker += t.weaker_target;
                    big += t.biggest_army >= 4;
                    winning += t.winning;
                }
                std::array<unsigned, 6> before{};
                for (PlayerId p = 1; p <= players; ++p) before[p] = metropolis_count(board, state, p);
                const Action action = bots[player - 1U]->choose(board, state, thinking);
                REQUIRE(apply(board, state, action, rng, sink) == ErrorCode::ok);
                for (PlayerId p = 1; p <= players; ++p) {
                    const unsigned now = metropolis_count(board, state, p);
                    if (now > before[p]) cities += now - before[p];
                    if (p != player && now < before[p]) conquests += before[p] - now;
                }
            }
        }
        std::printf("%u joueurs, 200 parties : %u positions ; menace Arès %u, Pégase %u, cité plus faible %u, armée >= 4 : %u, "
                    "victoire %u ; Métropoles gagnées %u, dont prises à un autre %u\n",
                    players, states, ares, pegasus, weaker, big, winning, cities, conquests);
    }
}
