// Battles played by hand with forced dice (line board from helpers.hpp). The full sequence
// is compared with Python through game_traces.json; these tests read the rules one by one.

#include "helpers.hpp"

using namespace testing_helpers;

namespace {

Action move(SeaIndex origin, std::uint8_t count, SeaIndex to) {
    return Action::make(MoveFleets{1, origin, count, {{to, 0, 0}}});
}

Action retreat_to(PlayerId player, SeaIndex sea) { return Action::make(Retreat{player, sea, 0}); }

}  // namespace

TEST_CASE("the attacker wins: it occupies the hex") {
    Line line(God::poseidon);
    FixedDice dice({3, 0});  // attacker 3, defender 0
    line.rng = &dice;
    line.state.fleets[1] = UnitStack(1, 2);
    line.state.fleets[2] = UnitStack(2, 1);
    REQUIRE(line.apply(move(1, 2, 2)) == ErrorCode::ok);

    const auto assault = line.find<AssaultResolved>();
    REQUIRE(assault.has_value());
    CHECK(assault->attacker_roll == 3);
    CHECK(assault->defender_roll == 0);
    CHECK(assault->attackers_left == 2);
    CHECK(assault->defenders_left == 0);
    CHECK(assault->attackers_before == 2);
    CHECK(assault->defenders_before == 1);
    const auto ended = line.find<BattleEnded>();
    REQUIRE(ended.has_value());
    CHECK(ended->winner == 1);
    CHECK(ended->how == EndedBy::elimination);
    CHECK(line.state.battle.kind == BattleKind::none);
    CHECK(line.state.fleets[2] == UnitStack(1, 2));
    CHECK(line.state.fleets[1].empty());
    CHECK(line.state.player(1).gold == 9);
    CHECK(dice.exhausted());
}

TEST_CASE("tie: each side loses a unit, and if everyone is gone, the hex stays empty") {
    Line line(God::poseidon);
    FixedDice dice({1, 1});  // 1 + 1 against 1 + 1
    line.rng = &dice;
    line.state.fleets[1] = UnitStack(1, 1);
    line.state.fleets[2] = UnitStack(2, 1);
    REQUIRE(line.apply(move(1, 1, 2)) == ErrorCode::ok);
    CHECK(line.find<BattleEnded>()->winner == 0);
    CHECK(line.state.fleets[2].empty());
    CHECK(line.state.battle.kind == BattleKind::none);
}

TEST_CASE("the defender holds: the attacker is wiped out and loses") {
    Line line(God::poseidon);
    FixedDice dice({0, 3});
    line.rng = &dice;
    line.state.fleets[1] = UnitStack(1, 1);
    line.state.fleets[2] = UnitStack(2, 2);
    REQUIRE(line.apply(move(1, 1, 2)) == ErrorCode::ok);
    CHECK(line.find<BattleEnded>()->winner == 2);
    CHECK(line.state.fleets[2] == UnitStack(2, 2));  // the defender lost nothing
}

TEST_CASE("the defender's neighbouring Ports and Metropolises strengthen the sea defence") {
    for (const Building building : {Building::port, Building::metropolis}) {
        Line line(God::poseidon);
        FixedDice dice({0, 0});
        line.rng = &dice;
        line.state.buildings[2][0] = building;
        line.state.fleets[4] = UnitStack(1, 1);
        line.state.fleets[3] = UnitStack(2, 1);  // hex next to island 2, which belongs to player 2
        REQUIRE(line.apply(move(4, 1, 3)) == ErrorCode::ok);
        CHECK(line.find<AssaultResolved>()->defense_bonus == 1);
        CHECK(line.state.fleets[3] == UnitStack(2, 1));  // 1 against 1 + 1: only the attacker loses
        CHECK(line.find<BattleEnded>()->winner == 2);
    }
}

TEST_CASE("after each assault, the defender then the attacker may retreat") {
    Line line(God::poseidon);
    FixedDice dice({0, 0, 3, 0});
    line.rng = &dice;
    line.state.fleets[1] = UnitStack(1, 2);
    line.state.fleets[2] = UnitStack(2, 3);
    REQUIRE(line.apply(move(1, 2, 2)) == ErrorCode::ok);
    // 2 + 0 against 3 + 0: the attacker loses a fleet; the defender is asked first
    CHECK(line.state.battle.attackers == 1);
    CHECK(line.state.battle.deciding == 2);
    const auto offer = line.find<RetreatOffered>();
    REQUIRE(offer.has_value());
    CHECK(offer->player == 2);
    CHECK(offer->options == SmallVec<std::uint8_t, 15>{3, 1});  // in neighbour order

    // while the battle awaits a decision, nothing else is allowed
    CHECK(line.apply(Action::make(EndTurn{1, 0})) == ErrorCode::battle_in_progress);
    CHECK(line.apply(Action::make(Stand{1})) == ErrorCode::not_deciding);
    CHECK(line.apply(retreat_to(1, 3)) == ErrorCode::not_deciding);
    CHECK(line.apply(retreat_to(2, 0)) == ErrorCode::bad_retreat);          // not adjacent
    CHECK(line.apply(retreat_to(2, kNoSea)) == ErrorCode::bad_retreat);
    CHECK(line.apply(Action::make(Retreat{2, kNoSea, 1})) == ErrorCode::bad_retreat);  // an island, at sea

    REQUIRE(line.apply(Action::make(Stand{2})) == ErrorCode::ok);  // the attacker's turn to decide
    CHECK(line.state.battle.deciding == 1);
    CHECK(line.find<RetreatOffered>()->player == 1);
    REQUIRE(line.apply(Action::make(Stand{1})) == ErrorCode::ok);  // nobody retreats: assault
    CHECK(line.find<AssaultResolved>()->attacker_roll == 3);
    CHECK(line.state.battle.deciding == 2);  // 1 + 3 against 3 + 0: the defender loses a fleet
    CHECK(line.state.fleets[2] == UnitStack(2, 2));

    // the defender retreats: the attacker takes the hex
    REQUIRE(line.apply(retreat_to(2, 3)) == ErrorCode::ok);
    CHECK(line.find<Retreated>()->to == 3);
    CHECK(line.find<BattleEnded>()->how == EndedBy::retreat);
    CHECK(line.find<BattleEnded>()->winner == 1);
    CHECK(line.state.fleets[3] == UnitStack(2, 2));
    CHECK(line.state.fleets[2] == UnitStack(1, 1));
    CHECK(line.state.battle.kind == BattleKind::none);
    CHECK(dice.exhausted());
    CHECK(line.apply(Action::make(Stand{2})) == ErrorCode::no_battle);
}

TEST_CASE("an attacker that retreats leaves the hex to the defender") {
    Line line(God::poseidon);
    FixedDice dice({0, 0});
    line.rng = &dice;
    line.state.fleets[1] = UnitStack(1, 2);
    line.state.fleets[2] = UnitStack(2, 3);
    REQUIRE(line.apply(move(1, 2, 2)) == ErrorCode::ok);
    REQUIRE(line.apply(Action::make(Stand{2})) == ErrorCode::ok);
    REQUIRE(line.apply(retreat_to(1, 1)) == ErrorCode::ok);  // the survivor goes back to 1
    CHECK(line.state.fleets[1] == UnitStack(1, 1));
    CHECK(line.state.fleets[2] == UnitStack(2, 3));
    CHECK(line.find<BattleEnded>()->winner == 2);
}

TEST_CASE("no retreat onto the Kraken or an enemy fleet") {
    Line line(God::poseidon);
    FixedDice dice({0, 0});
    line.rng = &dice;
    line.state.fleets[1] = UnitStack(1, 2);
    line.state.fleets[2] = UnitStack(2, 3);
    line.state.fleets[3] = UnitStack(1, 1);  // hex 3 belongs to player 1: the defender cannot fall back there
    REQUIRE(line.apply(move(1, 2, 2)) == ErrorCode::ok);
    CHECK(line.state.battle.deciding == 2);
    CHECK(line.find<RetreatOffered>()->options == SmallVec<std::uint8_t, 15>{1});
    CHECK(line.apply(retreat_to(2, 3)) == ErrorCode::bad_retreat);
}

TEST_CASE("attacking an island: Metropolis and Fortress defend it, the winner takes it") {
    Line line(God::ares);
    FixedDice dice({3, 0});
    line.rng = &dice;
    line.state.player_count = 5;
    for (SeaIndex cell = 0; cell < 4; ++cell) line.state.fleets[cell] = UnitStack(1, 1);
    line.state.troops[1] = UnitStack(1, 3);
    line.state.troops[2] = UnitStack(2, 1);
    line.state.buildings[1][0] = Building::metropolis;  // the attacker has one: conquest is allowed
    line.state.buildings[2][0] = Building::metropolis;  // ... and the defender's last island has one
    REQUIRE(line.apply(Action::make(MoveTroops{1, 1, 2, 3})) == ErrorCode::ok);
    CHECK(line.find<BattleStarted>()->where_kind == BattleKind::land);
    CHECK(line.find<AssaultResolved>()->defense_bonus == 1);  // 3 + 3 against 1 + 0 + 1
    CHECK(line.find<BattleEnded>()->winner == 1);
    CHECK(line.state.island_owner[2] == 1);  // buildings go with the island
    CHECK(line.state.troops[2] == UnitStack(1, 3));
    CHECK(line.state.troops[1].empty());
    CHECK(line.state.battle.kind == BattleKind::none);
}

TEST_CASE("if everyone is gone on land, the defender keeps the island without troops") {
    Line line(God::ares);
    FixedDice dice({1, 0});
    line.rng = &dice;
    line.state.player_count = 5;
    for (SeaIndex cell = 0; cell < 4; ++cell) line.state.fleets[cell] = UnitStack(1, 1);
    line.state.troops[1] = UnitStack(1, 1);
    line.state.troops[2] = UnitStack(2, 1);
    line.state.buildings[1][0] = Building::metropolis;
    line.state.buildings[2][0] = Building::metropolis;
    // 1 + 1 against 1 + 0 + 1: tie, each side loses its only unit
    REQUIRE(line.apply(Action::make(MoveTroops{1, 1, 2, 1})) == ErrorCode::ok);
    CHECK(line.find<BattleEnded>()->winner == 0);
    CHECK(line.state.island_owner[2] == 2);
    CHECK(line.state.troops[2].empty());
    CHECK(line.state.troops[1].empty());
    CHECK(line.state.battle.kind == BattleKind::none);
}

TEST_CASE("only Ports on the defender's islands count, not another owner's") {
    Line line(God::poseidon);
    FixedDice dice({0, 0});
    line.rng = &dice;
    line.state.island_owner[2] = 1;  // the neighbouring island belongs to the attacker, with a Port
    line.state.buildings[2][0] = Building::port;
    line.state.fleets[4] = UnitStack(1, 1);
    line.state.fleets[3] = UnitStack(2, 1);
    REQUIRE(line.apply(move(4, 1, 3)) == ErrorCode::ok);
    CHECK(line.find<AssaultResolved>()->defense_bonus == 0);
}

TEST_CASE("the Kraken also blocks retreat") {
    Line line(God::poseidon);
    FixedDice dice({0, 0});
    line.rng = &dice;
    line.state.fleets[1] = UnitStack(1, 2);
    line.state.fleets[2] = UnitStack(2, 3);
    line.state.kraken = 3;
    REQUIRE(line.apply(move(1, 2, 2)) == ErrorCode::ok);
    CHECK(line.find<RetreatOffered>()->options == SmallVec<std::uint8_t, 15>{1});
    CHECK(line.apply(retreat_to(2, 3)) == ErrorCode::bad_retreat);
}
