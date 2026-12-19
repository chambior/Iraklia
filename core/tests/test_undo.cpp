// Turn undo (docs/annulation.md): each move is classified as reversible, irreversible (it revealed
// information or made another player decide), end of turn, or outside a god's turn.

#include "helpers.hpp"
#include "iraklia/undo.hpp"

using namespace testing_helpers;

namespace {

/// Player 1 plays `god` in a 5-player game (alone in the action order), rich, with a chosen track.
Game turn_game(God god, std::array<Creature, 3> track = {Creature::none, Creature::none, Creature::none}) {
    auto game = start();
    game.state.phase = Phase::actions;
    game.state.turn_order.clear();
    game.state.action_order.clear();
    game.state.action_order.push_back({1, god});
    game.state.action_order.push_back({2, God::apollo});
    game.state.action_cursor = 0;
    game.state.player(1).gold = 20;
    game.state.player(2).gold = 9;
    game.state.creature_track = track;
    game.state.creature_discard.clear();
    game.state.figurines.clear();
    // A small draw pile without the cards the tests put on the track or in the discard pile: a
    // reshuffle does not exceed the deck size.
    game.state.creature_draw.clear();
    game.state.creature_draw.push_back(Creature::kraken);
    game.state.creature_draw.push_back(Creature::satyr);
    return game;
}

/// Plays `action` and classifies the move; the move must be legal.
template <class G>
UndoStep play(G& game, const Action& action, PlayerId player) {
    const State before = game.state;
    REQUIRE(game.apply(action) == ErrorCode::ok);
    return undo_step(before, player, game.log.events, game.state);
}

IslandId island_of(const Game& game, PlayerId player) {
    for (const IslandId island : game.board.island_ids) {
        if (game.state.island_owner[island] == player) return island;
    }
    FAIL("le joueur n'a pas d'île");
    return 0;
}

/// Line board, player 1 on Ares, chain of fleets from island 1 to island 2 (land battles).
Line land_line() {
    Line line(God::ares);
    line.state.player_count = 5;
    for (SeaIndex cell = 0; cell < 4; ++cell) line.state.fleets[cell] = UnitStack(1, 1);
    line.state.troops[1] = UnitStack(1, 3);
    line.state.buildings[1][0] = Building::metropolis;  // conquering the last island is allowed
    line.state.buildings[2][0] = Building::metropolis;
    return line;
}

}  // namespace

TEST_CASE("undo: a god's ordinary moves are reversible") {
    auto game = turn_game(God::ares);
    const IslandId mine = island_of(game, 1);
    CHECK(play(game, Action::make(RecruitTroops{1, {mine}}), 1) == UndoStep::reversible);
    CHECK(play(game, Action::make(Build{1, mine, 1, 0, {}}), 1) == UndoStep::reversible);
}

TEST_CASE("undo: ending the god's turn closes everything (next god)") {
    auto game = turn_game(God::ares);
    CHECK(play(game, Action::make(EndTurn{1, 0}), 1) == UndoStep::turn_over);
    CHECK(game.state.action_cursor == 1);
}

TEST_CASE("undo: nothing to undo during bidding") {
    auto game = start();
    const PlayerId first = game.state.turn_order[0];
    CHECK(play(game, Action::make(PlaceBid{first, God::apollo, 0}), first) == UndoStep::outside);
}

TEST_CASE("undo: a battle (dice) is irreversible") {
    auto line = land_line();
    FixedDice dice({3, 0});
    line.rng = &dice;
    line.state.troops[2] = UnitStack(2, 1);
    CHECK(play(line, Action::make(MoveTroops{1, 1, 2, 3}), 1) == UndoStep::irreversible);
    CHECK(dice.exhausted());
}

TEST_CASE("undo: taking an empty island, without dice, stays reversible") {
    auto line = land_line();
    CHECK(play(line, Action::make(MoveTroops{1, 1, 2, 2}), 1) == UndoStep::reversible);
    CHECK(line.state.island_owner[2] == 1);
}

TEST_CASE("undo: another player's decision (retreat or stand) is irreversible") {
    Line line(God::poseidon);
    FixedDice dice({0, 0, 3, 0});
    line.rng = &dice;
    line.state.fleets[1] = UnitStack(1, 2);
    line.state.fleets[2] = UnitStack(2, 3);
    REQUIRE(line.apply(Action::make(MoveFleets{1, 1, 2, {{2, 0, 0}}})) == ErrorCode::ok);
    REQUIRE(line.state.battle.deciding == 2);
    CHECK(play(line, Action::make(Stand{2}), 2) == UndoStep::irreversible);  // the defender has decided
    REQUIRE(line.state.battle.deciding == 1);
    CHECK(play(line, Action::make(Stand{1}), 1) == UndoStep::irreversible);  // in the middle of a battle
}

TEST_CASE("undo: Pegasus starting a battle is irreversible, on an empty island it is not") {
    for (const bool defended : {true, false}) {
        auto line = land_line();
        FixedDice dice({3, 0});
        line.rng = &dice;
        line.state.players[0].gold = 10;
        line.state.creature_track = {Creature::pegasus, Creature::none, Creature::none};
        if (defended) line.state.troops[2] = UnitStack(2, 1);
        const auto pegasus = Action::make(BuyCreature{1, 0, Effect::make(PegasusEffect{1, 2, 2})});
        CHECK(play(line, pegasus, 1) == (defended ? UndoStep::irreversible : UndoStep::reversible));
    }
}

TEST_CASE("undo: the Griffin reveals gold, even when copied by the Chimera") {
    {
        auto game = turn_game(God::ares, {Creature::griffin, Creature::none, Creature::none});
        CHECK(play(game, Action::make(BuyCreature{1, 0, Effect::make(GriffinEffect{2})}), 1) == UndoStep::irreversible);
    }
    {
        auto game = turn_game(God::ares, {Creature::chimera, Creature::none, Creature::none});
        game.state.creature_discard.push_back(Creature::griffin);
        const auto copy = ChimeraEffect{Creature::griffin, BasicEffect::make(GriffinEffect{2})};
        CHECK(play(game, Action::make(BuyCreature{1, 0, Effect::make(copy)}), 1) == UndoStep::irreversible);
    }
}

TEST_CASE("undo: the card turned over by Zeus is irreversible") {
    auto game = turn_game(God::zeus, {Creature::siren, Creature::none, Creature::none});
    REQUIRE_FALSE(game.state.creature_draw.empty());
    CHECK(play(game, Action::make(ReplaceCreature{1, 0}), 1) == UndoStep::irreversible);
    REQUIRE(game.find<TrackReplaced>()->drawn != Creature::none);
}

TEST_CASE("undo: Zeus with an empty draw pile turns over the reshuffled card: also irreversible") {
    auto game = turn_game(God::zeus, {Creature::siren, Creature::none, Creature::none});
    game.state.creature_draw.clear();  // the discard pile (the replaced card) goes back into the draw pile
    CHECK(play(game, Action::make(ReplaceCreature{1, 0}), 1) == UndoStep::irreversible);
}

TEST_CASE("undo: the Chimera's reshuffle reveals nothing, it stays reversible") {
    auto game = turn_game(God::ares, {Creature::chimera, Creature::none, Creature::none});
    game.state.creature_discard.push_back(Creature::fates);
    const auto copy = ChimeraEffect{Creature::fates, BasicEffect::make(FatesEffect{})};
    const auto draw_before = game.state.creature_draw.size();
    CHECK(play(game, Action::make(BuyCreature{1, 0, Effect::make(copy)}), 1) == UndoStep::reversible);
    CHECK(game.state.creature_draw.size() > draw_before);  // the discard pile did go back into the draw pile
}

TEST_CASE("undo: the Sphinx is reversible") {
    auto game = turn_game(God::ares, {Creature::sphinx, Creature::none, Creature::none});
    game.state.player(1).priests = 2;
    CHECK(play(game, Action::make(BuyCreature{1, 0, Effect::make(SphinxEffect{{}, {}, 1, 0})}), 1) ==
          UndoStep::reversible);
    CHECK(game.state.player(1).priests == 1);
}

TEST_CASE("undo: class names (JSON and server)") {
    CHECK(to_string(UndoStep::outside) == "outside");
    CHECK(to_string(UndoStep::reversible) == "reversible");
    CHECK(to_string(UndoStep::irreversible) == "irreversible");
    CHECK(to_string(UndoStep::turn_over) == "turn_over");
}
