// Port of the setup and offerings tests from server/tests/test_engine.py.

#include "helpers.hpp"
#include "iraklia/cycle.hpp"

using namespace testing_helpers;

namespace {

Game start_two(std::uint64_t seed = 3) { return start(2, seed); }

std::vector<PlayerId> turn_order(const State& state) {
    return {state.turn_order.begin(), state.turn_order.end()};
}

}  // namespace

// --- setup -----------------------------------------------------------------------------------

TEST_CASE("new game") {
    const auto game = start();
    const State& state = game.state;
    CHECK(state.cycle == 1);
    CHECK(state.phase == Phase::offerings);
    CHECK(sorted(turn_order(state)) == std::vector<PlayerId>{1, 2, 3, 4, 5});
    for (PlayerId p = 1; p <= 5; ++p) CHECK(state.player(p).gold == 7);  // 5 gold + 2 gold of income
    CHECK(sorted(gods_of(state)) == sorted(std::vector<God>(kMainGods.begin(), kMainGods.end())));
    CHECK(std::ranges::count_if(state.creature_track, [](Creature c) { return c != Creature::none; }) == 1);
    CHECK(state.creature_draw.size() == 16);
}

TEST_CASE("game creation is deterministic") {
    const auto a = start(5, 42);
    const auto b = start(5, 42);
    CHECK(a.state == b.state);
    CHECK_FALSE(a.state == start(5, 43).state);
}

TEST_CASE("starting islands belong to their players") {
    const auto game = start();
    std::vector<PlayerId> owned;
    for (const IslandId id : game.board.island_ids) {
        if (game.state.island_owner[id] != 0) owned.push_back(game.state.island_owner[id]);
    }
    CHECK(sorted(owned) == std::vector<PlayerId>{1, 1, 2, 2, 3, 3, 4, 4, 5, 5});
    CHECK(std::ranges::count_if(game.state.troops, [](UnitStack s) { return !s.empty(); }) == 10);
}

TEST_CASE("the board has at least two players") {
    Pcg32Rng rng(0);
    NullSink sink;
    auto board = make_board({{0, 0}}, {});
    board.players = 1;
    const auto created = new_game(board, rng, sink);
    REQUIRE_FALSE(created.has_value());
    CHECK(created.error() == ErrorCode::too_few_players);
}

// --- offerings -------------------------------------------------------------------------------

TEST_CASE("only the player whose turn it is may bid") {
    auto game = start();
    const PlayerId wrong = game.state.turn_order[0] == 1 ? 2 : 1;
    CHECK(game.bid(wrong, gods_of(game.state)[0], 1) == ErrorCode::wrong_player);
}

TEST_CASE("offerings rules") {
    auto game = start();
    const PlayerId second = game.state.turn_order[1];
    const God god = gods_of(game.state)[0];
    CHECK(game.bid_next(god, 0) == ErrorCode::bid_too_small);
    CHECK(game.bid_next(god, 8) == ErrorCode::bid_unaffordable);  // more than the 7 gold
    CHECK(game.bid_next(God::apollo, 3) == ErrorCode::apollo_is_free);
    REQUIRE(game.bid_next(god, 3) == ErrorCode::ok);
    CHECK(game.bid(second, god, 3) == ErrorCode::bid_not_raised);
    REQUIRE(game.bid(second, god, 4) == ErrorCode::ok);
    CHECK(game.state.bids[static_cast<std::size_t>(god)] == Bid{second, 4});
}

TEST_CASE("an unknown or hidden god is rejected") {
    auto game = start();
    const auto visible = gods_of(game.state);
    game.state.gods_visible = {visible[0], visible[1]};
    const God hidden = visible[2];
    CHECK(game.bid_next(hidden, 1) == ErrorCode::god_unavailable);
}

TEST_CASE("the displaced player bids again at once on another god") {
    auto game = start();
    const PlayerId a = game.state.turn_order[0], b = game.state.turn_order[1], c = game.state.turn_order[2];
    const God g1 = gods_of(game.state)[0], g2 = gods_of(game.state)[1];
    REQUIRE(game.bid(a, g1, 5) == ErrorCode::ok);
    REQUIRE(game.bid(b, g1, 6) == ErrorCode::ok);  // b displaces a
    const auto displaced = game.find<BidDisplaced>();
    REQUIRE(displaced.has_value());
    CHECK(displaced->player == a);
    CHECK(displaced->god == g1);
    CHECK(game.state.displaced == Displaced{a, g1, 5});
    CHECK(game.bid(c, g2, 1) == ErrorCode::wrong_player);  // c does not go ahead of the displaced player
    CHECK(game.bid(a, g1, 9) == ErrorCode::must_bid_other_god);
    REQUIRE(game.bid(a, g2, 1) == ErrorCode::ok);
    CHECK(game.state.displaced.player == 0);
    CHECK(game.state.bid_cursor == 2);  // a does not use up a turn
}

TEST_CASE("chain of displacements") {
    auto game = start();
    const PlayerId a = game.state.turn_order[0], b = game.state.turn_order[1], c = game.state.turn_order[2];
    const God g1 = gods_of(game.state)[0], g2 = gods_of(game.state)[1];
    REQUIRE(game.bid(a, g1, 5) == ErrorCode::ok);
    REQUIRE(game.bid(b, g1, 6) == ErrorCode::ok);  // b displaces a
    REQUIRE(game.bid(a, g2, 1) == ErrorCode::ok);  // a on g2
    REQUIRE(game.bid(c, g2, 3) == ErrorCode::ok);  // c displaces a
    CHECK(game.find<BidDisplaced>()->player == a);
    REQUIRE(game.bid(a, g1, 7) == ErrorCode::ok);  // a goes back to g1 and displaces b
    CHECK(game.find<BidDisplaced>()->player == b);
    CHECK(game.state.displaced == Displaced{b, g1, 6});
}

TEST_CASE("Apollo is free and shared") {
    auto game = start();
    const auto order = turn_order(game.state);
    REQUIRE(game.bid_next(God::apollo) == ErrorCode::ok);
    REQUIRE(game.bid_next(God::apollo) == ErrorCode::ok);
    CHECK(turn_order(game.state) == order);
    CHECK(std::vector<PlayerId>(game.state.apollo_order.begin(), game.state.apollo_order.end()) ==
          std::vector<PlayerId>{order[0], order[1]});
    for (const Bid& bid : game.state.bids) CHECK(bid.player == 0);
}

TEST_CASE("the displaced player can always fall back on Apollo") {
    auto game = start();
    const PlayerId a = game.state.turn_order[0];
    const God g = gods_of(game.state)[0];
    REQUIRE(game.bid_next(g, 2) == ErrorCode::ok);
    REQUIRE(game.bid_next(g, 3) == ErrorCode::ok);
    REQUIRE(game.bid(a, God::apollo) == ErrorCode::ok);
    CHECK(game.state.displaced.player == 0);
    CHECK(game.state.apollo_order.size() == 1);
    CHECK(game.state.apollo_order[0] == a);
}

TEST_CASE("Priests make an offering affordable and cheaper") {
    auto game = start();
    const PlayerId first = game.state.turn_order[0];
    game.state.player(first).gold = 7;
    game.state.player(first).priests = 2;
    const God god = gods_of(game.state)[0];
    REQUIRE(game.bid(first, god, 9) == ErrorCode::ok);  // 9 − 2 Priests = 7 = all their gold
    CHECK(game.state.bids[static_cast<std::size_t>(god)].amount == 9);

    State again = game.state;  // without Priests, the same offering is unaffordable
    again.bids = {};
    again.bid_cursor = 0;
    for (auto& p : again.players) p.priests = 0;
    game.state = again;
    CHECK(game.bid(first, god, 9) == ErrorCode::bid_unaffordable);
}

TEST_CASE("closing the offerings pays and orders the actions") {
    auto game = start();
    const auto order = turn_order(game.state);
    const auto g = gods_of(game.state);
    const std::array<std::uint8_t, 3> amounts{2, 3, 4};
    for (std::size_t i = 0; i < 3; ++i) REQUIRE(game.bid(order[i], g[i], amounts[i]) == ErrorCode::ok);
    REQUIRE(game.bid(order[3], God::apollo) == ErrorCode::ok);
    CHECK(game.state.phase == Phase::offerings);
    REQUIRE(game.bid(order[4], God::apollo) == ErrorCode::ok);

    CHECK(game.state.phase == Phase::actions);
    const auto paid = game.find<OfferingsPaid>();
    REQUIRE(paid.has_value());
    REQUIRE(paid->payments.size() == 3);
    std::map<PlayerId, int> payments;
    for (const Payment& p : paid->payments) payments[p.player] = p.cost;
    CHECK(payments == std::map<PlayerId, int>{{order[0], 2}, {order[1], 3}, {order[2], 4}});
    const std::array<std::uint16_t, 5> expected{5, 4, 3, 7, 7};
    for (std::size_t i = 0; i < 5; ++i) CHECK(game.state.player(order[i]).gold == expected[i]);

    const std::vector<ActionSlot> slots(game.state.action_order.begin(), game.state.action_order.end());
    CHECK(slots == std::vector<ActionSlot>{{order[0], g[0]}, {order[1], g[1]}, {order[2], g[2]},
                                           {order[3], God::apollo}, {order[4], God::apollo}});
    CHECK(game.count<ActionsStarted>() == 1);
}

TEST_CASE("a god without an offering is skipped") {
    auto game = start();
    all_bid_apollo(game);
    CHECK(game.state.phase == Phase::actions);
    REQUIRE(game.state.action_order.size() == 5);
    for (const ActionSlot& slot : game.state.action_order) CHECK(slot.god == God::apollo);
}

TEST_CASE("no bidding outside the offerings phase") {
    auto game = start();
    all_bid_apollo(game);
    CHECK(game.bid(game.state.turn_order[0], God::apollo) == ErrorCode::not_offerings_phase);
}

TEST_CASE("a rejected action leaves the state unchanged") {
    auto game = start();
    const State before = game.state;
    CHECK(game.bid(game.state.turn_order[0], gods_of(game.state)[0], 99) != ErrorCode::ok);
    CHECK(game.bid_next(God::apollo, 3) != ErrorCode::ok);
    CHECK(game.state == before);
    CHECK(game.log.events.empty());
}

TEST_CASE("a finished game rejects every action") {
    auto game = start();
    game.state.phase = Phase::finished;
    CHECK(game.bid(1, God::apollo) == ErrorCode::game_finished);
}

// --- two players (rulebook p. 6) -------------------------------------------------------------

TEST_CASE("with two players each has two offering pawns") {
    const auto game = start_two();
    CHECK(sorted(turn_order(game.state)) == std::vector<PlayerId>{1, 1, 2, 2});
    CHECK(game.state.gods_visible.size() == 3);  // as with 4 players: one god face down
}

TEST_CASE("with two players all offerings must be affordable and a player can displace themselves") {
    auto game = start_two();
    for (auto& p : game.state.players) p.gold = 6;
    const PlayerId first = game.state.turn_order[game.state.bid_cursor];
    const auto g = gods_of(game.state);
    REQUIRE(game.bid_next(g[0], 4) == ErrorCode::ok);
    // a player cannot promise more than they own in total
    while (game.state.turn_order[game.state.bid_cursor] != first) {
        REQUIRE(game.bid_next(God::apollo) == ErrorCode::ok);
    }
    CHECK(game.bid(first, g[1], 3) == ErrorCode::bid_unaffordable);  // 4 + 3 > 6
    REQUIRE(game.bid(first, g[0], 5) == ErrorCode::ok);              // outbidding their own pawn
    CHECK(game.find<BidDisplaced>()->player == first);
    CHECK(game.state.displaced.player == first);
}

TEST_CASE("with two players each player pays only once") {
    auto game = start_two();
    const auto g = gods_of(game.state);
    std::map<PlayerId, int> gold;
    for (PlayerId p = 1; p <= 2; ++p) gold[p] = game.state.player(p).gold;
    REQUIRE(game.bid_next(g[0], 2) == ErrorCode::ok);
    REQUIRE(game.bid_next(g[1], 3) == ErrorCode::ok);
    while (game.state.phase == Phase::offerings) REQUIRE(game.bid_next(God::apollo) == ErrorCode::ok);
    CHECK(game.state.action_order.size() == 4);
    int spent = 0;
    for (PlayerId p = 1; p <= 2; ++p) spent += gold[p] - game.state.player(p).gold;
    CHECK(spent == 5);  // 2 + 3 gold, whichever the players
}
