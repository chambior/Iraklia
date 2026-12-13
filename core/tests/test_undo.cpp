// Annulation du tour (docs/annulation.md) : chaque coup est classé réversible, irréversible (il a
// révélé une information ou fait décider un autre joueur), fin de tour, ou hors d'un tour de dieu.

#include "helpers.hpp"
#include "iraklia/undo.hpp"

using namespace testing_helpers;

namespace {

/// Le joueur 1 joue `god` dans une partie à 5 (seul dans l'ordre d'action), riche, piste choisie.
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
    // Une petite pioche sans les cartes que les tests posent sur la piste ou dans la défausse : un
    // remélange ne dépasse pas la taille du paquet.
    game.state.creature_draw.clear();
    game.state.creature_draw.push_back(Creature::kraken);
    game.state.creature_draw.push_back(Creature::satyr);
    return game;
}

/// Joue `action` et classe le coup ; le coup doit être légal.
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

/// Plateau en ligne, joueur 1 sur Arès, chaîne de flottes de l'île 1 à l'île 2 (combats à terre).
Line land_line() {
    Line line(God::ares);
    line.state.player_count = 5;
    for (SeaIndex cell = 0; cell < 4; ++cell) line.state.fleets[cell] = UnitStack(1, 1);
    line.state.troops[1] = UnitStack(1, 3);
    line.state.buildings[1][0] = Building::metropolis;  // conquête de la dernière île permise
    line.state.buildings[2][0] = Building::metropolis;
    return line;
}

}  // namespace

TEST_CASE("annulation : les coups ordinaires d'un dieu sont réversibles") {
    auto game = turn_game(God::ares);
    const IslandId mine = island_of(game, 1);
    CHECK(play(game, Action::make(RecruitTroops{1, {mine}}), 1) == UndoStep::reversible);
    CHECK(play(game, Action::make(Build{1, mine, 1, 0, {}}), 1) == UndoStep::reversible);
}

TEST_CASE("annulation : la fin du tour du dieu termine tout (dieu suivant)") {
    auto game = turn_game(God::ares);
    CHECK(play(game, Action::make(EndTurn{1, 0}), 1) == UndoStep::turn_over);
    CHECK(game.state.action_cursor == 1);
}

TEST_CASE("annulation : rien à annuler pendant les enchères") {
    auto game = start();
    const PlayerId first = game.state.turn_order[0];
    CHECK(play(game, Action::make(PlaceBid{first, God::apollo, 0}), first) == UndoStep::outside);
}

TEST_CASE("annulation : un combat (dés) est irréversible") {
    auto line = land_line();
    FixedDice dice({3, 0});
    line.rng = &dice;
    line.state.troops[2] = UnitStack(2, 1);
    CHECK(play(line, Action::make(MoveTroops{1, 1, 2, 3}), 1) == UndoStep::irreversible);
    CHECK(dice.exhausted());
}

TEST_CASE("annulation : prendre une île vide, sans dé, reste réversible") {
    auto line = land_line();
    CHECK(play(line, Action::make(MoveTroops{1, 1, 2, 2}), 1) == UndoStep::reversible);
    CHECK(line.state.island_owner[2] == 1);
}

TEST_CASE("annulation : la décision d'un autre joueur (retraite ou tenir bon) est irréversible") {
    Line line(God::poseidon);
    FixedDice dice({0, 0, 3, 0});
    line.rng = &dice;
    line.state.fleets[1] = UnitStack(1, 2);
    line.state.fleets[2] = UnitStack(2, 3);
    REQUIRE(line.apply(Action::make(MoveFleets{1, 1, 2, {{2, 0, 0}}})) == ErrorCode::ok);
    REQUIRE(line.state.battle.deciding == 2);
    CHECK(play(line, Action::make(Stand{2}), 2) == UndoStep::irreversible);  // le défenseur a décidé
    REQUIRE(line.state.battle.deciding == 1);
    CHECK(play(line, Action::make(Stand{1}), 1) == UndoStep::irreversible);  // en plein combat
}

TEST_CASE("annulation : Pégase qui ouvre un combat est irréversible, sur une île vide il ne l'est pas") {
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

TEST_CASE("annulation : le Griffon révèle l'or, même copié par la Chimère") {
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

TEST_CASE("annulation : la carte retournée par Zeus est irréversible") {
    auto game = turn_game(God::zeus, {Creature::siren, Creature::none, Creature::none});
    REQUIRE_FALSE(game.state.creature_draw.empty());
    CHECK(play(game, Action::make(ReplaceCreature{1, 0}), 1) == UndoStep::irreversible);
    REQUIRE(game.find<TrackReplaced>()->drawn != Creature::none);
}

TEST_CASE("annulation : Zeus pioche vide, la carte remélangée est retournée : irréversible aussi") {
    auto game = turn_game(God::zeus, {Creature::siren, Creature::none, Creature::none});
    game.state.creature_draw.clear();  // la défausse (la carte remplacée) repart dans la pioche
    CHECK(play(game, Action::make(ReplaceCreature{1, 0}), 1) == UndoStep::irreversible);
}

TEST_CASE("annulation : le remélange de la Chimère ne révèle rien, il reste réversible") {
    auto game = turn_game(God::ares, {Creature::chimera, Creature::none, Creature::none});
    game.state.creature_discard.push_back(Creature::fates);
    const auto copy = ChimeraEffect{Creature::fates, BasicEffect::make(FatesEffect{})};
    const auto draw_before = game.state.creature_draw.size();
    CHECK(play(game, Action::make(BuyCreature{1, 0, Effect::make(copy)}), 1) == UndoStep::reversible);
    CHECK(game.state.creature_draw.size() > draw_before);  // la défausse est bien repartie dans la pioche
}

TEST_CASE("annulation : le Sphinx est réversible") {
    auto game = turn_game(God::ares, {Creature::sphinx, Creature::none, Creature::none});
    game.state.player(1).priests = 2;
    CHECK(play(game, Action::make(BuyCreature{1, 0, Effect::make(SphinxEffect{{}, {}, 1, 0})}), 1) ==
          UndoStep::reversible);
    CHECK(game.state.player(1).priests == 1);
}

TEST_CASE("annulation : noms des classes (JSON et serveur)") {
    CHECK(to_string(UndoStep::outside) == "outside");
    CHECK(to_string(UndoStep::reversible) == "reversible");
    CHECK(to_string(UndoStep::irreversible) == "irreversible");
    CHECK(to_string(UndoStep::turn_over) == "turn_over");
}
