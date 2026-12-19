// Recruiting and building: cases the Python traces cannot carry (battles not yet ported,
// Kraken) and JSON decoding. The rules themselves are checked by game_traces.json.

#include "helpers.hpp"
#include "iraklia/queries.hpp"

using namespace testing_helpers;

namespace {

/// Actions phase: `player` plays `god` (a single pawn), with enough to pay.
Game acting(PlayerId player, God god, int players = 5) {
    auto game = start(players);
    game.state.phase = Phase::actions;
    game.state.turn_order.clear();
    game.state.action_order.clear();
    game.state.action_order.push_back({player, god});
    game.state.action_order.push_back({static_cast<PlayerId>(player % players + 1), God::apollo});
    game.state.action_cursor = 0;
    game.state.player(player).gold = 100;
    return game;
}

/// A free sea hex next to one of the player's islands.
SeaIndex shore_of(const Game& game, PlayerId player) {
    for (SeaIndex sea = 0; sea < game.board.sea.size(); ++sea) {
        if (!game.state.fleets[sea].empty()) continue;
        for (const Hex& n : game.board.sea[sea].neighbors()) {
            const IslandId island = game.board.island_at(n);
            if (island != 0 && game.state.island_owner[island] == player) return sea;
        }
    }
    FAIL("pas de rivage");
    return 0;
}

}  // namespace

TEST_CASE("recruiting fleets on a sea held by an opponent starts a battle") {
    auto game = acting(1, God::poseidon);
    const SeaIndex sea = shore_of(game, 1);
    game.state.fleets[sea] = UnitStack(2, 1);
    const auto gold = game.state.player(1).gold;
    REQUIRE(game.apply(Action::make(RecruitFleets{1, {sea, sea}})) == ErrorCode::ok);
    CHECK(game.state.player(1).gold == gold - 1);  // 2 fleets: 0 + 1 gold
    CHECK(game.state.turn.recruited == 2);
    CHECK(game.find<Recruited>()->count == 2);
    const auto started = game.find<BattleStarted>();
    REQUIRE(started.has_value());
    CHECK(started->where == sea);
    CHECK(started->attackers == 2);
    CHECK(started->defender == 2);
    CHECK(game.count<AssaultResolved>() >= 1);  // the first assault is played at once
    // two hexes attacked at once: rejected
    auto other_game = acting(1, God::poseidon);
    other_game.state.fleets[sea] = UnitStack(2, 1);
    other_game.state.fleets[sea + 1] = UnitStack(2, 1);
    const State before = other_game.state;
    CHECK(other_game.apply(Action::make(RecruitFleets{1, {sea, SeaIndex(sea + 1)}})) != ErrorCode::ok);
    CHECK(other_game.state == before);
}

TEST_CASE("no fleet can be placed on the Kraken or off the sea") {
    auto game = acting(1, God::poseidon);
    const SeaIndex sea = shore_of(game, 1);
    game.state.kraken = sea;
    CHECK(game.apply(Action::make(RecruitFleets{1, {sea}})) == ErrorCode::forbidden_sea);
    CHECK(game.apply(Action::make(RecruitFleets{1, {kNoSea}})) == ErrorCode::not_a_sea);
    CHECK(game.state.fleets[sea].empty());
}

TEST_CASE("a player recruits only what their god allows, and never during a battle") {
    auto game = acting(1, God::ares);
    const SeaIndex sea = shore_of(game, 1);
    CHECK(game.apply(Action::make(RecruitFleets{1, {sea}})) == ErrorCode::wrong_god);
    CHECK(game.apply(Action::make(RecruitPriests{1, 1})) == ErrorCode::wrong_god);
    CHECK(game.apply(Action::make(RecruitPhilosophers{1, 1, {}})) == ErrorCode::wrong_god);
    CHECK(game.apply(Action::make(RecruitTroops{2, {}})) == ErrorCode::wrong_player);
    CHECK(game.apply(Action::make(RecruitTroops{1, {}})) == ErrorCode::bad_unit_count);
    game.state.battle.kind = BattleKind::land;
    CHECK(game.apply(Action::make(RecruitTroops{1, {1}})) == ErrorCode::battle_in_progress);

    auto apollo = acting(1, God::apollo);
    CHECK(apollo.apply(Action::make(Build{1, 1, 0, 0, {}})) == ErrorCode::wrong_god);

    auto offerings = start();
    CHECK(offerings.apply(Action::make(RecruitPriests{1, 1})) == ErrorCode::not_actions_phase);
}

TEST_CASE("unit prices rise with each unit recruited in the turn") {
    auto game = acting(1, God::zeus);
    game.state.player(1).gold = 4;
    REQUIRE(game.apply(Action::make(RecruitPriests{1, 1})) == ErrorCode::ok);  // the 1st is free
    CHECK(game.state.player(1).gold == 4);
    CHECK(game.find<Recruited>()->cost == 0);
    game.state.player(1).gold = 3;
    CHECK(game.apply(Action::make(RecruitPriests{1, 1})) == ErrorCode::not_enough_gold);  // the 2nd costs 4
    game.state.player(1).gold = 4;
    REQUIRE(game.apply(Action::make(RecruitPriests{1, 1})) == ErrorCode::ok);
    CHECK(game.state.player(1).gold == 0);
    CHECK(game.state.player(1).priests == 2);
    CHECK(game.state.turn.recruited == 2);
    CHECK(game.apply(Action::make(RecruitPriests{1, 1})) == ErrorCode::bad_unit_count);  // at most 2 Priests per turn
}

TEST_CASE("building costs 2 gold and records the event") {
    auto game = acting(1, God::athena);
    IslandId island = 0;
    for (const IslandId id : game.board.island_ids) {
        if (game.state.island_owner[id] == 1) island = id;
    }
    const auto gold = game.state.player(1).gold;
    REQUIRE(game.apply(Action::make(Build{1, island, 0, 0, {}})) == ErrorCode::ok);
    CHECK(game.state.player(1).gold == gold - 2);
    CHECK(game.state.buildings[island][0] == Building::university);
    const auto built = game.find<Built>();
    REQUIRE(built.has_value());
    CHECK(built->building == Building::university);
    CHECK(game.apply(Action::make(Build{1, island, 0, 0, {}})) == ErrorCode::slot_not_free);
    CHECK(game.apply(Action::make(Build{1, island, 9, 0, {}})) == ErrorCode::slot_not_free);
    CHECK(game.apply(Action::make(Build{1, 0, 0, 0, {}})) == ErrorCode::not_your_island);
    CHECK(game.apply(Action::make(Build{1, 99, 0, 0, {}})) == ErrorCode::not_your_island);
    game.state.player(1).gold = 1;
    CHECK(game.apply(Action::make(Build{1, island, 1, 0, {}})) == ErrorCode::not_enough_gold);
}

TEST_CASE("decoding recruit and build actions") {
    const Board board = load_map(5);
    const Hex shore = board.sea[3];
    const auto fleets = action_from_json(
        board, {{"_", "RecruitFleets"}, {"player", 2}, {"seas", {{shore.x, shore.y}, {-99, -99}}}});
    REQUIRE(fleets.has_value());
    const auto decoded = fleets->get<RecruitFleets>();
    CHECK(decoded.seas == SmallVec<SeaIndex, 4>{3, kNoSea});  // a hex off the sea becomes kNoSea

    CHECK_FALSE(action_from_json(board, {{"_", "RecruitFleets"}, {"player", 2},
                                         {"seas", {{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}}}}).has_value());
    CHECK(action_from_json(board, {{"_", "RecruitTroops"}, {"player", 1}, {"islands", {6, 7}}}).value() ==
          Action::make(RecruitTroops{1, {6, 7}}));
    CHECK_FALSE(action_from_json(board, {{"_", "RecruitTroops"}, {"player", 1}, {"islands", {1, 2, 3, 4, 5}}})
                    .has_value());
    CHECK(action_from_json(board, {{"_", "RecruitPriests"}, {"player", 1}}).value() ==
          Action::make(RecruitPriests{1, 1}));
    CHECK(action_from_json(board, {{"_", "RecruitPhilosophers"}, {"player", 1}, {"count", 2},
                                   {"metropolis_islands", {6}}}).value() ==
          Action::make(RecruitPhilosophers{1, 2, {6}}));
    CHECK_FALSE(action_from_json(board, {{"_", "RecruitPhilosophers"}, {"player", 1},
                                         {"metropolis_islands", {6, 7, 8}}}).has_value());
    CHECK(action_from_json(board, {{"_", "Build"}, {"player", 1}, {"island", 6}, {"slot", 1},
                                   {"metropolis_island", nullptr}, {"remove", nlohmann::json::array()}}).value() ==
          Action::make(Build{1, 6, 1, 0, {}}));
    CHECK(action_from_json(board, {{"_", "Build"}, {"player", 1}, {"island", 6}, {"slot", 1},
                                   {"metropolis_island", 7}, {"remove", {{6, 0}, {6, 1}, {7, 0}, {7, 1}}}}).value() ==
          Action::make(Build{1, 6, 1, 7, {{6, 0}, {6, 1}, {7, 0}, {7, 1}}}));
    CHECK_FALSE(action_from_json(board, {{"_", "Build"}, {"player", 1}, {"island", 6}, {"slot", 1},
                                         {"remove", {{6, 0}, {6, 1}, {7, 0}, {7, 1}, {7, 1}}}}).has_value());
}

TEST_CASE("recruit and build events in the protocol format") {
    const Board board = load_map(5);
    CHECK(event_to_json(board, Event::make(Recruited{2, Unit::philosopher, 1, 4})) ==
          nlohmann::json{{"_", "Recruited"}, {"player", 2}, {"unit", "philosopher"}, {"count", 1}, {"cost", 4}});
    CHECK(event_to_json(board, Event::make(Built{3, 5, 1, Building::temple, 2})) ==
          nlohmann::json{{"_", "Built"}, {"player", 3}, {"island", 5}, {"slot", 1}, {"building", "temple"}, {"cost", 2}});
    CHECK(event_to_json(board, Event::make(MetropolisCreated{3, 5})) ==
          nlohmann::json{{"_", "MetropolisCreated"}, {"player", 3}, {"island", 5}});
}

// --- movement: exact error codes and board traversal ----------------------------------------------
// Line board: sea (0,0)..(4,0) (indices 0 to 4), island 1 at (0,1) (next to hex 0) and
// island 2 at (4,1) (next to hexes 3 and 4).

TEST_CASE("the board's neighbourhood masks") {
    const Line line(God::poseidon);
    CHECK(line.board.sea_near[1] == 0b00101);   // neighbours of hex 1: 0 and 2
    CHECK(line.board.sea_near[0] == 0b00010);
    CHECK(line.board.sea_islands[0] == 0b010);  // island 1 touches hex 0
    CHECK(line.board.sea_islands[3] == 0b100);
    CHECK(line.board.sea_islands[2] == 0);
    CHECK(line.board.island_shore[1] == 0b00001);
    CHECK(line.board.island_shore[2] == 0b11000);
}

TEST_CASE("an army reaches an island only through an unbroken chain of friendly fleets") {
    Line line(God::ares);
    line.state.fleets[0] = UnitStack(1, 1);
    CHECK(reachable_islands(line.board, line.state, 1, 1) == 0);
    for (const SeaIndex cell : std::array<SeaIndex, 2>{1, 3}) line.state.fleets[cell] = UnitStack(1, 1);  // gap at 2
    CHECK(reachable_islands(line.board, line.state, 1, 1) == 0);
    line.state.fleets[2] = UnitStack(2, 1);  // enemy fleet: does not extend the chain
    CHECK(reachable_islands(line.board, line.state, 1, 1) == 0);
    line.state.fleets[2] = UnitStack(1, 1);
    CHECK(reachable_islands(line.board, line.state, 1, 1) == 0b100);
    CHECK(reachable_islands(line.board, line.state, 1, 2) == 0b010);  // and the other way
    CHECK(reachable_islands(line.board, line.state, 2, 1) == 0);      // the fleets belong to the other player
}

TEST_CASE("moving fleets: each rejection has its code") {
    Line line(God::poseidon);
    line.state.fleets[0] = UnitStack(1, 3);
    const auto go = [&](SeaIndex origin, std::uint8_t count, SmallVec<FleetStep, 3> steps) {
        return line.apply(Action::make(MoveFleets{1, origin, count, steps}));
    };
    CHECK(go(0, 1, {}) == ErrorCode::bad_step_count);
    CHECK(go(1, 1, {{2, 0, 0}}) == ErrorCode::no_fleet_here);
    CHECK(go(kNoSea, 1, {{1, 0, 0}}) == ErrorCode::no_fleet_here);
    CHECK(go(0, 0, {{1, 0, 0}}) == ErrorCode::not_enough_units);
    CHECK(go(0, 4, {{1, 0, 0}}) == ErrorCode::not_enough_units);
    CHECK(go(0, 1, {{2, 0, 0}}) == ErrorCode::not_adjacent);
    CHECK(go(0, 1, {{kNoSea, 0, 0}}) == ErrorCode::not_a_sea);
    CHECK(go(0, 1, {{1, 1, 0}}) == ErrorCode::nothing_to_pick_up);
    CHECK(go(0, 1, {{1, 0, 2}}) == ErrorCode::bad_drop);
    CHECK(go(0, 1, {{1, 0, 1}, {2, 0, 0}}) == ErrorCode::group_empty);
    line.state.kraken = 1;
    CHECK(go(0, 1, {{1, 0, 0}}) == ErrorCode::forbidden_sea);
    line.state.kraken = kNoSea;

    line.state.fleets[2] = UnitStack(2, 1);  // enemy fleet at 2
    CHECK(go(0, 1, {{1, 0, 0}, {2, 0, 0}, {3, 0, 0}}) == ErrorCode::enemy_in_the_way);
    CHECK(go(0, 1, {{1, 0, 0}, {2, 1, 0}}) == ErrorCode::bad_drop);  // nothing to pick up at the battle

    line.state.player(1).gold = 0;
    CHECK(go(0, 1, {{1, 0, 0}}) == ErrorCode::not_enough_gold);
    line.state.player(1).gold = 1;
    CHECK(go(0, 2, {{1, 0, 1}}) == ErrorCode::ok);
    CHECK(line.state.player(1).gold == 0);
    CHECK(line.state.fleets[0] == UnitStack(1, 1));
    CHECK(line.state.fleets[1] == UnitStack(1, 2));  // 1 dropped + 1 stopping at 1
}

TEST_CASE("moving troops: rejections, island capture, last island") {
    Line line(God::ares);
    for (const SeaIndex cell : std::array<SeaIndex, 4>{0, 1, 2, 3}) line.state.fleets[cell] = UnitStack(1, 1);
    line.state.troops[1] = UnitStack(1, 3);
    const auto go = [&](IslandId from, IslandId to, std::uint8_t count) {
        return line.apply(Action::make(MoveTroops{1, from, to, count}));
    };
    CHECK(go(1, 1, 1) == ErrorCode::same_island);
    CHECK(go(2, 1, 1) == ErrorCode::no_troops_here);
    CHECK(go(1, 2, 0) == ErrorCode::not_enough_units);
    CHECK(go(1, 2, 4) == ErrorCode::not_enough_units);
    CHECK(go(1, 3, 1) == ErrorCode::unknown_island);
    CHECK(go(1, 0, 1) == ErrorCode::unknown_island);
    CHECK(go(1, 99, 1) == ErrorCode::unknown_island);

    // island 2: player 2's last island, without a Metropolis; the attacker cannot win
    CHECK(go(1, 2, 1) == ErrorCode::last_island);
    // the attacker has enough Metropolises: the conquest wins the game, so it is allowed
    line.state.buildings[1][0] = Building::metropolis;
    line.state.buildings[2][0] = Building::metropolis;  // 1 + 1 >= 2 (5 players: threshold 2)
    line.state.player_count = 5;
    CHECK(go(1, 2, 1) == ErrorCode::ok);
    CHECK(line.state.island_owner[2] == 1);
    CHECK(line.state.troops[2] == UnitStack(1, 1));
    CHECK(line.state.troops[1] == UnitStack(1, 2));
    CHECK(line.state.player(1).gold == 9);

}

namespace {
/// Islands 1 and 2 with 4 slots, island 3 with 1 slot; player 1 plays Ares, fleets over the whole sea,
/// 3 troops on island 1. Island 2, without troops, is player 2's last.
Line last_island_line(Rules rules) {
    Line line(God::ares);
    line.board = make_board({{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}},
                            {{1, {{0, 1}, {1, 1}, {0, 2}, {1, 2}}}, {2, {{3, 1}, {4, 1}, {3, 2}, {4, 2}}}, {3, {{2, 1}}}});
    line.board.rules = rules;
    for (const SeaIndex cell : std::array<SeaIndex, 5>{0, 1, 2, 3, 4}) line.state.fleets[cell] = UnitStack(1, 1);
    line.state.troops[1] = UnitStack(1, 3);
    return line;
}
}  // namespace

TEST_CASE("last island: the Metropolis due for the 4 types counts (docs/derniere-ile.md §4)") {
    for (const bool corrected : {true, false}) {
        CAPTURE(corrected);
        Rules rules{};
        rules.last_island_proof = corrected;
        auto line = last_island_line(rules);
        line.state.player_count = 3;  // 2 Metropolises needed
        line.state.island_owner[3] = 1;
        line.state.buildings[3][0] = Building::metropolis;
        line.state.buildings[1][0] = Building::temple;
        line.state.buildings[1][1] = Building::fortress;
        line.state.buildings[2][0] = Building::port;
        const auto go = [&] { return line.apply(Action::make(MoveTroops{1, 1, 2, 1})); };

        CHECK(go() == ErrorCode::last_island);  // only 3 types: 1 Metropolis
        line.state.buildings[2][1] = Building::university;
        if (!corrected) {
            CHECK(go() == ErrorCode::last_island);  // 1.0.3: the Metropolis due was overlooked
            continue;
        }
        CHECK(go() == ErrorCode::ok);
        CHECK(line.state.island_owner[2] == 1);
        CHECK(line.state.pending_metropolis == 1);
    }
}

TEST_CASE("last island: the Metropolis due counts only if an island is left to hold it") {
    auto line = last_island_line(Rules{});  // 2 players: 3 Metropolises needed
    line.state.buildings[1][0] = Building::metropolis;
    line.state.buildings[1][2] = Building::temple;
    line.state.buildings[1][3] = Building::port;
    line.state.buildings[2][0] = Building::metropolis;
    line.state.buildings[2][2] = Building::fortress;
    line.state.buildings[2][3] = Building::university;
    const auto go = [&] { return line.apply(Action::make(MoveTroops{1, 1, 2, 1})); };

    CHECK(go() == ErrorCode::last_island);  // 1 + 1 captured; the 4 types, but all their islands have a Metropolis
    line.state.island_owner[3] = 1;         // a free island: 1 + 1 + 1 due
    CHECK(go() == ErrorCode::ok);
    CHECK(line.state.pending_metropolis == 1);
}

TEST_CASE("author's edition supply: 18 Priests and 17 Philosophers in total") {
    auto zeus = acting(1, God::zeus);
    zeus.board.rules.priests = 18;  // `Matériel limité` (limited components) variant (unlimited by default since 1.0.9)
    zeus.state.player(2).priests = 17;
    REQUIRE(zeus.apply(Action::make(RecruitPriests{1, 1})) == ErrorCode::ok);  // the 18th
    CHECK(zeus.apply(Action::make(RecruitPriests{1, 1})) == ErrorCode::priest_pool_empty);

    auto athena = acting(1, God::athena);
    athena.board.rules.philosophers = 17;
    athena.state.player(2).philosophers = 16;
    REQUIRE(athena.apply(Action::make(RecruitPhilosophers{1, 1, {}})) == ErrorCode::ok);  // the 17th
    CHECK(athena.apply(Action::make(RecruitPhilosophers{1, 1, {}})) == ErrorCode::philosopher_pool_empty);
}

TEST_CASE("1.0.9: Priests unlimited by default") {
    auto zeus = acting(1, God::zeus);
    zeus.state.player(2).priests = 30;
    CHECK(zeus.apply(Action::make(RecruitPriests{1, 1})) == ErrorCode::ok);
}