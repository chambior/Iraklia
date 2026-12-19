// Metropolis by conquest: taking an island that brings together the 4 building types sets
// `State::pending_metropolis`; the player must then found their Metropolis (`FoundMetropolis`),
// choosing the island and the buildings removed, before any other action.

#include "helpers.hpp"
#include "iraklia/legal.hpp"
#include "iraklia/queries.hpp"

using namespace testing_helpers;
using nlohmann::json;

namespace {

/// Line board: sea (0,0)..(8,0) (indices 0 to 8); island 1 (2 hexes, next to seas 0 and 1),
/// island 2 (2 hexes, seas 2 to 4), island 3 (1 hex, seas 5 and 6), island 4 (1 hex, seas 7 and 8).
/// Player 1 (god `god`) has a Port and a Fortress on island 1, 3 troops and fleets that link
/// island 1 to island 2. Player 2 has island 2 (Temple, University), island 3 and island 4.
struct Conquest {
    Board board = make_board({{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}, {7, 0}, {8, 0}},
                             {{1, {{0, 1}, {1, 1}}}, {2, {{3, 1}, {4, 1}}}, {3, {{6, 1}}}, {4, {{8, 1}}}});
    State state;
    Pcg32Rng default_rng{1};
    Rng* rng = &default_rng;
    EventLog log;

    explicit Conquest(God god) {
        state.player_count = 2;
        state.phase = Phase::actions;
        state.action_order.push_back({1, god});
        state.action_order.push_back({2, God::apollo});
        state.players[0].gold = 10;
        state.island_owner[1] = 1;
        state.island_owner[2] = 2;
        state.island_owner[3] = 2;
        state.island_owner[4] = 2;
        state.buildings[1][0] = Building::port;
        state.buildings[1][1] = Building::fortress;
        state.buildings[2][0] = Building::temple;
        state.buildings[2][1] = Building::university;
        state.troops[1] = UnitStack(1, 3);
        state.fleets[1] = UnitStack(1, 1);
        state.fleets[2] = UnitStack(1, 1);  // next to island 2
    }
    ErrorCode apply(const Action& action) {
        log.events.clear();
        return iraklia::apply(board, state, action, *rng, log);
    }
    template <class P>
    [[nodiscard]] std::optional<P> find() const {
        for (const Event& e : log.events) {
            if (e.is<P>()) return e.get<P>();
        }
        return std::nullopt;
    }
    /// A rejected action changes nothing: neither the state nor the events.
    void refused(const Action& action, ErrorCode expected) {
        const State before = state;
        CHECK(apply(action) == expected);
        CHECK(state == before);
        CHECK(log.events.empty());
    }
};

Action found(PlayerId player, IslandId island, SmallVec<SlotRef, 4> remove = {}) {
    return Action::make(FoundMetropolis{player, island, remove});
}

/// The legal moves of the player who must decide.
std::vector<Action> legal(const Conquest& c) {
    auto list = std::make_unique<ActionList>();
    legal_actions(c.board, c.state, *list);
    return {list->begin(), list->end()};
}

}  // namespace

TEST_CASE("landing on an island that completes the 4 types: Metropolis to found, at the player's choice") {
    Conquest c(God::ares);
    REQUIRE(c.apply(Action::make(MoveTroops{1, 1, 2, 1})) == ErrorCode::ok);
    CHECK(c.find<IslandCaptured>().has_value());
    CHECK(c.state.island_owner[2] == 1);
    CHECK(c.state.pending_metropolis == 1);
    CHECK_FALSE(c.find<MetropolisCreated>().has_value());  // nothing is chosen for the player
    CHECK(current_player(c.state) == 1);

    // until it is founded, no other action is accepted, and nothing changes
    c.refused(Action::make(EndTurn{1, 0}), ErrorCode::metropolis_pending);
    c.refused(Action::make(RecruitTroops{1, {1}}), ErrorCode::metropolis_pending);
    c.refused(Action::make(MoveTroops{1, 1, 2, 1}), ErrorCode::metropolis_pending);
    c.refused(Action::make(EndTurn{2, 0}), ErrorCode::metropolis_pending);
    c.refused(found(2, 3), ErrorCode::wrong_player);
    c.refused(found(1, 0), ErrorCode::metropolis_island_needed);
    c.refused(found(1, 3), ErrorCode::not_your_island);
    c.refused(found(1, 2, {SlotRef{1, 0}}), ErrorCode::bad_removal);

    // only Metropolis choices are offered: one per island of the player
    const auto moves = legal(c);
    REQUIRE(moves.size() == 2);
    CHECK(moves[0] == found(1, 1));
    CHECK(moves[1] == found(1, 2));

    REQUIRE(c.apply(found(1, 2)) == ErrorCode::ok);
    const auto created = c.find<MetropolisCreated>();
    REQUIRE(created.has_value());
    CHECK(created->player == 1);
    CHECK(created->island == 2);
    CHECK(c.state.pending_metropolis == 0);
    CHECK(c.state.buildings[2][0] == Building::metropolis);
    CHECK(c.state.buildings[2][1] == Building::none);
    CHECK(c.state.buildings[1][0] == Building::none);  // Port and Fortress removed
    CHECK(c.state.buildings[1][1] == Building::none);
    CHECK(metropolis_count(c.board, c.state, 1) == 1);

    c.refused(found(1, 2), ErrorCode::no_metropolis_pending);
    CHECK(c.apply(Action::make(EndTurn{1, 0})) == ErrorCode::ok);
}

TEST_CASE("a battle won by elimination sets up the attacker's Metropolis") {
    Conquest c(God::ares);
    FixedDice dice({3, 0});  // 2 + 3 against 1 + 0
    c.rng = &dice;
    c.state.troops[2] = UnitStack(2, 1);
    REQUIRE(c.apply(Action::make(MoveTroops{1, 1, 2, 2})) == ErrorCode::ok);
    CHECK(c.find<BattleEnded>()->winner == 1);
    CHECK(c.state.island_owner[2] == 1);
    CHECK(c.state.pending_metropolis == 1);
    CHECK(dice.exhausted());
    REQUIRE(c.apply(found(1, 1)) == ErrorCode::ok);
    CHECK(c.state.buildings[1][0] == Building::metropolis);
    CHECK(c.state.buildings[2][0] == Building::none);
    CHECK(c.state.buildings[2][1] == Building::none);
}

TEST_CASE("a battle ending in the defender's retreat sets up the attacker's Metropolis") {
    Conquest c(God::ares);
    FixedDice dice({0, 0});  // 2 + 0 against 3 + 0: the attacker loses a troop
    c.rng = &dice;
    c.state.troops[2] = UnitStack(2, 3);
    c.state.fleets[4] = UnitStack(2, 1);  // the defender can fall back to island 3
    c.state.fleets[5] = UnitStack(2, 1);
    REQUIRE(c.apply(Action::make(MoveTroops{1, 1, 2, 2})) == ErrorCode::ok);
    REQUIRE(c.state.battle.deciding == 2);
    CHECK(c.state.pending_metropolis == 0);  // not during the battle

    REQUIRE(c.apply(Action::make(Retreat{2, kNoSea, 3})) == ErrorCode::ok);
    CHECK(c.find<BattleEnded>()->how == EndedBy::retreat);
    CHECK(c.state.island_owner[2] == 1);
    CHECK(c.state.troops[3] == UnitStack(2, 3));
    CHECK(c.state.pending_metropolis == 1);
    CHECK(dice.exhausted());
    c.refused(Action::make(EndTurn{1, 0}), ErrorCode::metropolis_pending);
    REQUIRE(c.apply(found(1, 2)) == ErrorCode::ok);
    CHECK(c.state.pending_metropolis == 0);
}

TEST_CASE("an attacker that retreats takes nothing: no Metropolis") {
    Conquest c(God::ares);
    FixedDice dice({0, 0});
    c.rng = &dice;
    c.state.troops[2] = UnitStack(2, 3);
    REQUIRE(c.apply(Action::make(MoveTroops{1, 1, 2, 2})) == ErrorCode::ok);
    REQUIRE(c.state.battle.deciding == 1);  // the defender has nowhere to go
    REQUIRE(c.apply(Action::make(Retreat{1, kNoSea, 1})) == ErrorCode::ok);
    CHECK(c.state.island_owner[2] == 2);
    CHECK(c.state.pending_metropolis == 0);
}

TEST_CASE("Pegasus taking an island that completes the 4 types: Metropolis to found") {
    Conquest c(God::zeus);
    c.state.creature_track = {Creature::pegasus, Creature::none, Creature::none};
    REQUIRE(c.apply(Action::make(BuyCreature{1, 0, Effect::make(PegasusEffect{1, 2, 1})})) == ErrorCode::ok);
    CHECK(c.state.island_owner[2] == 1);
    CHECK(c.state.pending_metropolis == 1);
    c.refused(Action::make(RecruitPriests{1, 1}), ErrorCode::metropolis_pending);
    REQUIRE(c.apply(found(1, 2)) == ErrorCode::ok);
    CHECK(c.state.buildings[2][0] == Building::metropolis);
}

TEST_CASE("several buildings of the same type: the player chooses which to remove") {
    Conquest c(God::ares);
    c.state.buildings[2][1] = Building::port;  // the conquered island: Temple and Port
    c.state.island_owner[3] = 1;                // the University is on island 3, owned by player 1
    c.state.buildings[3][0] = Building::university;
    REQUIRE(c.apply(Action::make(MoveTroops{1, 1, 2, 1})) == ErrorCode::ok);
    REQUIRE(c.state.pending_metropolis == 1);

    c.refused(found(1, 3), ErrorCode::ambiguous_removal);
    c.refused(found(1, 3, {SlotRef{2, 1}, SlotRef{1, 1}, SlotRef{2, 0}}), ErrorCode::bad_removal);
    c.refused(found(1, 3, {SlotRef{2, 1}, SlotRef{1, 0}, SlotRef{2, 0}, SlotRef{3, 0}}), ErrorCode::bad_removal);

    // 3 possible islands, 2 Ports to choose from
    const auto moves = legal(c);
    CHECK(moves.size() == 6);
    CHECK(std::ranges::all_of(moves, [](const Action& a) { return a.kind() == ActionKind::found_metropolis; }));

    // keep the Port on island 1, the Metropolis goes on island 3
    REQUIRE(c.apply(found(1, 3, {SlotRef{2, 1}, SlotRef{1, 1}, SlotRef{2, 0}, SlotRef{3, 0}})) == ErrorCode::ok);
    CHECK(c.state.buildings[1][0] == Building::port);
    CHECK(c.state.buildings[1][1] == Building::none);
    CHECK(c.state.buildings[2][0] == Building::none);
    CHECK(c.state.buildings[2][1] == Building::none);
    CHECK(c.state.buildings[3][0] == Building::metropolis);
    CHECK(c.state.pending_metropolis == 0);
}

TEST_CASE("only an island capture sets up the Metropolis, not a prepared position") {
    Conquest c(God::ares);
    c.state.island_owner[3] = 1;  // 4 types already together without conquest (impossible in a real game)
    c.state.buildings[3][0] = Building::temple;
    c.state.island_owner[4] = 1;
    c.state.buildings[4][0] = Building::university;
    REQUIRE(c.apply(Action::make(RecruitTroops{1, {1}})) == ErrorCode::ok);
    CHECK(c.state.pending_metropolis == 0);
}

TEST_CASE("FoundMetropolis: action JSON, snapshot and view") {
    Conquest c(God::ares);
    const json encoded = {{"_", "FoundMetropolis"}, {"player", 1}, {"metropolis_island", 2},
                          {"remove", json::array({json::array({1, 0}), json::array({1, 1}), json::array({2, 0}),
                                                  json::array({2, 1})})}};
    const auto decoded = action_from_json(c.board, encoded);
    REQUIRE(decoded.has_value());
    CHECK(*decoded == found(1, 2, {SlotRef{1, 0}, SlotRef{1, 1}, SlotRef{2, 0}, SlotRef{2, 1}}));
    CHECK(action_to_json(c.board, *decoded) == encoded);
    const auto bare = action_from_json(c.board, {{"_", "FoundMetropolis"}, {"player", 1}, {"metropolis_island", 2}});
    REQUIRE(bare.has_value());
    CHECK(*bare == found(1, 2));
    CHECK(action_to_json(c.board, *bare).at("remove") == json::array());

    // with no Metropolis due, the field is absent from the snapshot (frozen traces), but in the view
    CHECK_FALSE(snapshot(c.board, c.state).contains("pending_metropolis"));
    CHECK(state_view(c.board, c.state, 1).at("pending_metropolis") == 0);

    REQUIRE(c.apply(Action::make(MoveTroops{1, 1, 2, 1})) == ErrorCode::ok);
    const json snap = snapshot(c.board, c.state);
    CHECK(snap.at("pending_metropolis") == 1);
    CHECK(state_view(c.board, c.state, 2).at("pending_metropolis") == 1);
    const auto reloaded = state_from_snapshot(c.board, snap);
    REQUIRE(reloaded.has_value());
    CHECK(*reloaded == c.state);
    json without = snap;
    without.erase("pending_metropolis");
    CHECK(state_from_snapshot(c.board, without)->pending_metropolis == 0);
    json bad = snap;
    bad["pending_metropolis"] = 7;
    CHECK_FALSE(state_from_snapshot(c.board, bad).has_value());
}

// --- Lost Temples: discounts given back (1.0.4, docs/rules.md §6) --------------------------------

TEST_CASE("Temple lost to conquest: the former owner keeps the discount of their other Temples") {
    Conquest c(God::ares);
    c.state.buildings[3][0] = Building::temple;  // player 2 has 2 Temples (islands 2 and 3) and has used one
    c.state.player(2).temples_used = 1;
    CHECK(creature_cost(c.board, c.state, 2, 0) == 3);
    REQUIRE(c.apply(Action::make(MoveTroops{1, 1, 2, 1})) == ErrorCode::ok);
    CHECK(c.state.island_owner[2] == 1);
    CHECK(c.state.player(2).temples_used == 0);
    CHECK(creature_cost(c.board, c.state, 2, 0) == 3);  // they still have the Temple on island 3, unused
    CHECK(creature_cost(c.board, c.state, 1, 0) == 3);  // the captured Temple is recharged for player 1

    // Turning the 4 types into a Metropolis: the removed Temple is replaced, with no recharge.
    c.state.player(1).temples_used = 1;
    REQUIRE(c.apply(found(1, 1, {{1, 0}, {1, 1}, {2, 0}, {2, 1}})) == ErrorCode::ok);
    CHECK(c.state.player(1).temples_used == 1);
    CHECK(creature_cost(c.board, c.state, 1, 0) == 4);
}

TEST_CASE("Temple destroyed by the Giant: like a captured island") {
    Conquest c(God::ares);
    c.state.buildings[3][0] = Building::temple;
    c.state.player(2).temples_used = 1;
    c.state.creature_track = {Creature::giant, Creature::none, Creature::none};
    REQUIRE(c.apply(Action::make(BuyCreature{1, 0, Effect::make(GiantEffect{3, 0})})) == ErrorCode::ok);
    CHECK(c.state.buildings[3][0] == Building::none);
    CHECK(c.state.player(2).temples_used == 0);
    CHECK(creature_cost(c.board, c.state, 2, 0) == 3);  // the Temple on island 2 still works
}

TEST_CASE("Temple changed by the Cyclops: lost; a building changed into a Temple: gained") {
    Conquest c(God::ares);
    c.state.island_owner[3] = 1;
    c.state.island_owner[4] = 1;
    c.state.buildings[3][0] = Building::temple;
    c.state.buildings[4][0] = Building::temple;
    c.state.creature_track = {Creature::none, Creature::none, Creature::cyclops};  // 2-gold slot: 1 discount is enough
    REQUIRE(c.apply(Action::make(BuyCreature{1, 2, Effect::make(CyclopsEffect{3, 0, Building::port})})) == ErrorCode::ok);
    CHECK(c.state.player(1).temples_used == 0);           // 1 discount for the Cyclops, given back with the Temple
    CHECK(creature_cost(c.board, c.state, 1, 1) == 2);    // the Temple on island 4 still works

    c.state.player(1).temples_used = 1;
    c.state.creature_track = {Creature::none, Creature::none, Creature::cyclops};
    REQUIRE(c.apply(Action::make(BuyCreature{1, 2, Effect::make(CyclopsEffect{3, 0, Building::temple})})) == ErrorCode::ok);
    CHECK(c.find<CreatureBought>()->cost == 2);           // the discount was already used: full price
    CHECK(c.state.player(1).temples_used == 1);
    CHECK(creature_cost(c.board, c.state, 1, 1) == 2);    // the new Temple gives its own
}