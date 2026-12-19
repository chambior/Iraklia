// Bots and the arena: games run to completion, are reproducible, and the evaluation gives
// the scores a meaning.

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <fstream>
#include <filesystem>
#include <memory>
#include <vector>

#include "iraklia/bots/arena.hpp"
#include "iraklia/bots/evaluation.hpp"
#include "iraklia/bots/offerings.hpp"
#include "iraklia/engine.hpp"
#include "iraklia/json_io.hpp"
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

TEST_CASE("known bots can be built, others cannot", "[bots]") {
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

TEST_CASE("weights are saved and read back, and a bot can take them from a file", "[bots][evaluation]") {
    Weights weights;
    for (std::size_t i = 0; i < Weights::kCount; ++i) weights.at(i) = 1.0 + 0.25 * static_cast<double>(i);
    const auto file = std::filesystem::temp_directory_path() / "iraklia-test-weights.json";
    REQUIRE(save_weights(file, weights).has_value());
    const auto loaded = load_weights(file);
    REQUIRE(loaded.has_value());
    for (std::size_t i = 0; i < Weights::kCount; ++i) REQUIRE(loaded->at(i) == weights.at(i));
    REQUIRE(make_bot("heuristic@" + file.string()));
    REQUIRE(make_bot("beam:2:2@" + file.string()));

    {  // a missing weight keeps its default value
        std::ofstream(file) << R"({"island": 9.5})";
        const auto partial = load_weights(file);
        REQUIRE(partial.has_value());
        REQUIRE(partial->island == 9.5);
        REQUIRE(partial->metropolis == Weights{}.metropolis);
    }
    {  // invalid file, non-numeric weight, missing file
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

TEST_CASE("self-play tuned weights beat the hand-written ones", "[bots]") {
    // measured: ≈ 79% with 2 players (tuned-v3 against tuned-v1); 300 games are played, alternating seats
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

TEST_CASE("each bot plays games to completion with 2, 3, 4 and 5 players", "[bots]") {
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

TEST_CASE("a game depends on its seed and on its seed only", "[bots]") {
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

TEST_CASE("the action limit stops a game without declaring it finished", "[bots]") {
    const Board board = board_for(3);
    const auto bots = seats(3, "random", "random");
    const GameResult result = play_game(board, bots, 1, 10);
    REQUIRE_FALSE(result.finished);
    REQUIRE_FALSE(result.failed);
    REQUIRE(result.actions == 10);
}

TEST_CASE("the heuristic clearly beats random", "[bots]") {
    // With 2 players random wins ~4% of games: 60% wins over 100 games leaves a huge margin,
    // so a failure here means the evaluation or the bot is broken.
    const Board board = board_for(2);
    unsigned wins = 0;
    for (std::uint64_t seed = 1; seed <= 100; ++seed) {
        std::vector<std::unique_ptr<Bot>> bots;
        const bool first = seed % 2 == 0;  // alternate the seats
        bots.push_back(make_bot(first ? "heuristic" : "random"));
        bots.push_back(make_bot(first ? "random" : "heuristic"));
        const GameResult result = play_game(board, bots, seed, 20000);
        REQUIRE(result.finished);
        const unsigned heuristic_bit = first ? 1U : 2U;
        if ((result.winners & heuristic_bit) != 0) ++wins;
    }
    REQUIRE(wins >= 60);
}

TEST_CASE("beam search beats the one-move heuristic", "[bots]") {
    // measured: ≈ 61% wins with 2 players; the threshold leaves room for noise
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

TEST_CASE("evaluation: symmetric game start, victory out of reach", "[bots][evaluation]") {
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
    // the advantage is a difference: the advantages sum to zero over the players
    double total = 0;
    for (PlayerId player = 1; player <= 4; ++player) total += advantage(start, player, 4);
    REQUIRE(std::abs(total) < 1e-9);

    // a finished game: the winners rank above everyone
    state.phase = Phase::finished;
    state.winners = 0b0100;
    const Evaluation end = evaluate(board, state);
    REQUIRE(end.score[2] >= kWinScore);
    for (const unsigned other : {0U, 1U, 3U}) REQUIRE(end.score[other] < kWinScore);
    REQUIRE(advantage(end, 3, 4) > advantage(end, 1, 4));
}

TEST_CASE("offerings: what each god allows, for oneself and for the others", "[bots][offerings]") {
    const Board board = board_for(4);
    Pcg32Rng rng(5);
    NullSink sink;
    auto created = new_game(board, rng, sink);
    REQUIRE(created.has_value());
    const State start = *created;
    const Weights weights;

    // at the start, no god gives a Metropolis
    for (const God god : {God::apollo, God::poseidon, God::ares, God::zeus, God::athena}) {
        REQUIRE(metropolises_with(board, start, 1, god) == 0);
    }

    // 3 building types (Port, Fortress, Temple) and 5 gold: the missing University, so Athena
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
    REQUIRE(metropolises_with(board, state, 1, God::zeus) == 0);   // the Temple is already owned
    REQUIRE(metropolises_with(board, state, 2, God::athena) == 0);
    state.player(1).gold = 1;  // building costs 2 gold
    REQUIRE(metropolises_with(board, state, 1, God::athena) == 0);

    // the 4th Philosopher: free with Athena if there are already 3; 4 gold to take 2
    state = start;
    state.player(1).philosophers = 3;
    REQUIRE(metropolises_with(board, state, 1, God::athena) == 1);
    state.player(1).philosophers = 2;
    state.player(1).gold = 3;
    REQUIRE(metropolises_with(board, state, 1, God::athena) == 0);
    state.player(1).gold = 4;
    REQUIRE(metropolises_with(board, state, 1, God::athena) == 1);

    // Athena is worth much more when she gives a Metropolis, and denying her to the opponent counts too
    State ready = start;
    ready.player(1).philosophers = 3;
    const double with = god_value(board, ready, 1, God::athena, weights);
    const double without = god_value(board, start, 1, God::athena, weights);
    REQUIRE(with > without + weights.metropolis * 0.9);
    const double denied = god_value(board, ready, 2, God::athena, weights);  // player 2 denies it to player 1
    REQUIRE(denied > god_value(board, start, 2, God::athena, weights) + 0.4 * weights.metropolis);

    // a bid costs: at equal value, the cheaper one wins; Apollo is free
    const PlaceBid cheap{.player = 1, .god = God::zeus, .amount = 1};
    const PlaceBid dear{.player = 1, .god = God::zeus, .amount = 5};
    REQUIRE(bid_score(board, start, cheap, weights) != bid_score(board, start, dear, weights));
    const PlaceBid apollo{.player = 1, .god = God::apollo, .amount = 0};
    REQUIRE(bid_score(board, start, apollo, weights) == god_value(board, start, 1, God::apollo, weights));
}

TEST_CASE("contextual bids beat the old ones", "[bots][offerings]") {
    // measured: ≈ 69% with 2 players with the tuned-v1 weights; the old bids = smart_bids at 0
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
