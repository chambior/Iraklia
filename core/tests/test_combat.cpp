// Combats joués à la main avec des dés imposés (plateau en ligne de helpers.hpp). Le déroulé
// complet est comparé à Python par game_traces.json ; ces tests lisent les règles une par une.

#include "helpers.hpp"

using namespace testing_helpers;

namespace {

Action move(SeaIndex origin, std::uint8_t count, SeaIndex to) {
    return Action::make(MoveFleets{1, origin, count, {{to, 0, 0}}});
}

Action retreat_to(PlayerId player, SeaIndex sea) { return Action::make(Retreat{player, sea, 0}); }

}  // namespace

TEST_CASE("l'attaquant l'emporte : il occupe la case") {
    Line line(God::poseidon);
    FixedDice dice({3, 0});  // attaquant 3, défenseur 0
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

TEST_CASE("égalité : chaque camp perd une unité, et si tout le monde disparaît, la case reste vide") {
    Line line(God::poseidon);
    FixedDice dice({1, 1});  // 1 + 1 contre 1 + 1
    line.rng = &dice;
    line.state.fleets[1] = UnitStack(1, 1);
    line.state.fleets[2] = UnitStack(2, 1);
    REQUIRE(line.apply(move(1, 1, 2)) == ErrorCode::ok);
    CHECK(line.find<BattleEnded>()->winner == 0);
    CHECK(line.state.fleets[2].empty());
    CHECK(line.state.battle.kind == BattleKind::none);
}

TEST_CASE("le défenseur tient : l'attaquant est anéanti et perd") {
    Line line(God::poseidon);
    FixedDice dice({0, 3});
    line.rng = &dice;
    line.state.fleets[1] = UnitStack(1, 1);
    line.state.fleets[2] = UnitStack(2, 2);
    REQUIRE(line.apply(move(1, 1, 2)) == ErrorCode::ok);
    CHECK(line.find<BattleEnded>()->winner == 2);
    CHECK(line.state.fleets[2] == UnitStack(2, 2));  // le défenseur n'a rien perdu
}

TEST_CASE("les Ports et Métropoles voisins du défenseur renforcent la défense navale") {
    for (const Building building : {Building::port, Building::metropolis}) {
        Line line(God::poseidon);
        FixedDice dice({0, 0});
        line.rng = &dice;
        line.state.buildings[2][0] = building;
        line.state.fleets[4] = UnitStack(1, 1);
        line.state.fleets[3] = UnitStack(2, 1);  // case voisine de l'île 2, qui est au joueur 2
        REQUIRE(line.apply(move(4, 1, 3)) == ErrorCode::ok);
        CHECK(line.find<AssaultResolved>()->defense_bonus == 1);
        CHECK(line.state.fleets[3] == UnitStack(2, 1));  // 1 contre 1 + 1 : l'attaquant perd seul
        CHECK(line.find<BattleEnded>()->winner == 2);
    }
}

TEST_CASE("après chaque assaut, le défenseur puis l'attaquant peuvent battre en retraite") {
    Line line(God::poseidon);
    FixedDice dice({0, 0, 3, 0});
    line.rng = &dice;
    line.state.fleets[1] = UnitStack(1, 2);
    line.state.fleets[2] = UnitStack(2, 3);
    REQUIRE(line.apply(move(1, 2, 2)) == ErrorCode::ok);
    // 2 + 0 contre 3 + 0 : l'attaquant perd une flotte ; le défenseur est interrogé d'abord
    CHECK(line.state.battle.attackers == 1);
    CHECK(line.state.battle.deciding == 2);
    const auto offer = line.find<RetreatOffered>();
    REQUIRE(offer.has_value());
    CHECK(offer->player == 2);
    CHECK(offer->options == SmallVec<std::uint8_t, 15>{3, 1});  // dans l'ordre des voisines

    // tant que le combat attend une décision, rien d'autre n'est permis
    CHECK(line.apply(Action::make(EndTurn{1, 0})) == ErrorCode::battle_in_progress);
    CHECK(line.apply(Action::make(Stand{1})) == ErrorCode::not_deciding);
    CHECK(line.apply(retreat_to(1, 3)) == ErrorCode::not_deciding);
    CHECK(line.apply(retreat_to(2, 0)) == ErrorCode::bad_retreat);          // pas voisine
    CHECK(line.apply(retreat_to(2, kNoSea)) == ErrorCode::bad_retreat);
    CHECK(line.apply(Action::make(Retreat{2, kNoSea, 1})) == ErrorCode::bad_retreat);  // une île, en mer

    REQUIRE(line.apply(Action::make(Stand{2})) == ErrorCode::ok);  // le tour passe à l'attaquant
    CHECK(line.state.battle.deciding == 1);
    CHECK(line.find<RetreatOffered>()->player == 1);
    REQUIRE(line.apply(Action::make(Stand{1})) == ErrorCode::ok);  // personne ne recule : assaut
    CHECK(line.find<AssaultResolved>()->attacker_roll == 3);
    CHECK(line.state.battle.deciding == 2);  // 1 + 3 contre 3 + 0 : le défenseur perd une flotte
    CHECK(line.state.fleets[2] == UnitStack(2, 2));

    // le défenseur bat en retraite : l'attaquant prend la case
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

TEST_CASE("l'attaquant qui bat en retraite laisse la case au défenseur") {
    Line line(God::poseidon);
    FixedDice dice({0, 0});
    line.rng = &dice;
    line.state.fleets[1] = UnitStack(1, 2);
    line.state.fleets[2] = UnitStack(2, 3);
    REQUIRE(line.apply(move(1, 2, 2)) == ErrorCode::ok);
    REQUIRE(line.apply(Action::make(Stand{2})) == ErrorCode::ok);
    REQUIRE(line.apply(retreat_to(1, 1)) == ErrorCode::ok);  // le survivant rentre en 1
    CHECK(line.state.fleets[1] == UnitStack(1, 1));
    CHECK(line.state.fleets[2] == UnitStack(2, 3));
    CHECK(line.find<BattleEnded>()->winner == 2);
}

TEST_CASE("on ne bat pas en retraite sur le Kraken ni sur une flotte adverse") {
    Line line(God::poseidon);
    FixedDice dice({0, 0});
    line.rng = &dice;
    line.state.fleets[1] = UnitStack(1, 2);
    line.state.fleets[2] = UnitStack(2, 3);
    line.state.fleets[3] = UnitStack(1, 1);  // la case 3 est au joueur 1 : le défenseur ne peut pas s'y replier
    REQUIRE(line.apply(move(1, 2, 2)) == ErrorCode::ok);
    CHECK(line.state.battle.deciding == 2);
    CHECK(line.find<RetreatOffered>()->options == SmallVec<std::uint8_t, 15>{1});
    CHECK(line.apply(retreat_to(2, 3)) == ErrorCode::bad_retreat);
}

TEST_CASE("attaquer une île : Métropole et Forteresse la défendent, le vainqueur la prend") {
    Line line(God::ares);
    FixedDice dice({3, 0});
    line.rng = &dice;
    line.state.player_count = 5;
    for (SeaIndex cell = 0; cell < 4; ++cell) line.state.fleets[cell] = UnitStack(1, 1);
    line.state.troops[1] = UnitStack(1, 3);
    line.state.troops[2] = UnitStack(2, 1);
    line.state.buildings[1][0] = Building::metropolis;  // l'attaquant en a une : la conquête est permise
    line.state.buildings[2][0] = Building::metropolis;  // ... et la dernière île du défenseur en a une
    REQUIRE(line.apply(Action::make(MoveTroops{1, 1, 2, 3})) == ErrorCode::ok);
    CHECK(line.find<BattleStarted>()->where_kind == BattleKind::land);
    CHECK(line.find<AssaultResolved>()->defense_bonus == 1);  // 3 + 3 contre 1 + 0 + 1
    CHECK(line.find<BattleEnded>()->winner == 1);
    CHECK(line.state.island_owner[2] == 1);  // les bâtiments suivent l'île
    CHECK(line.state.troops[2] == UnitStack(1, 3));
    CHECK(line.state.troops[1].empty());
    CHECK(line.state.battle.kind == BattleKind::none);
}

TEST_CASE("si tout le monde disparaît à terre, le défenseur garde l'île sans troupes") {
    Line line(God::ares);
    FixedDice dice({1, 0});
    line.rng = &dice;
    line.state.player_count = 5;
    for (SeaIndex cell = 0; cell < 4; ++cell) line.state.fleets[cell] = UnitStack(1, 1);
    line.state.troops[1] = UnitStack(1, 1);
    line.state.troops[2] = UnitStack(2, 1);
    line.state.buildings[1][0] = Building::metropolis;
    line.state.buildings[2][0] = Building::metropolis;
    // 1 + 1 contre 1 + 0 + 1 : égalité, chaque camp perd son unique unité
    REQUIRE(line.apply(Action::make(MoveTroops{1, 1, 2, 1})) == ErrorCode::ok);
    CHECK(line.find<BattleEnded>()->winner == 0);
    CHECK(line.state.island_owner[2] == 2);
    CHECK(line.state.troops[2].empty());
    CHECK(line.state.troops[1].empty());
    CHECK(line.state.battle.kind == BattleKind::none);
}

TEST_CASE("seuls les Ports des îles du défenseur comptent, pas ceux d'un autre propriétaire") {
    Line line(God::poseidon);
    FixedDice dice({0, 0});
    line.rng = &dice;
    line.state.island_owner[2] = 1;  // l'île voisine est à l'attaquant, avec un Port
    line.state.buildings[2][0] = Building::port;
    line.state.fleets[4] = UnitStack(1, 1);
    line.state.fleets[3] = UnitStack(2, 1);
    REQUIRE(line.apply(move(4, 1, 3)) == ErrorCode::ok);
    CHECK(line.find<AssaultResolved>()->defense_bonus == 0);
}

TEST_CASE("le Kraken interdit aussi la retraite") {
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
