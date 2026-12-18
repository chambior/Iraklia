// Recruter et construire : cas que les traces de Python ne peuvent pas porter (combats pas encore
// portés, Kraken) et décodage JSON. Les règles elles-mêmes sont vérifiées par game_traces.json.

#include "helpers.hpp"
#include "iraklia/queries.hpp"

using namespace testing_helpers;

namespace {

/// Phase d'actions : `player` joue `god` (un seul pion), avec de quoi payer.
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

/// Une case de mer libre voisine d'une île du joueur.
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

TEST_CASE("recruter des flottes sur une mer occupée par un adversaire ouvre un combat") {
    auto game = acting(1, God::poseidon);
    const SeaIndex sea = shore_of(game, 1);
    game.state.fleets[sea] = UnitStack(2, 1);
    const auto gold = game.state.player(1).gold;
    REQUIRE(game.apply(Action::make(RecruitFleets{1, {sea, sea}})) == ErrorCode::ok);
    CHECK(game.state.player(1).gold == gold - 1);  // 2 flottes : 0 + 1 PO
    CHECK(game.state.turn.recruited == 2);
    CHECK(game.find<Recruited>()->count == 2);
    const auto started = game.find<BattleStarted>();
    REQUIRE(started.has_value());
    CHECK(started->where == sea);
    CHECK(started->attackers == 2);
    CHECK(started->defender == 2);
    CHECK(game.count<AssaultResolved>() >= 1);  // le premier assaut se joue aussitôt
    // deux cases attaquées à la fois : refusé
    auto other_game = acting(1, God::poseidon);
    other_game.state.fleets[sea] = UnitStack(2, 1);
    other_game.state.fleets[sea + 1] = UnitStack(2, 1);
    const State before = other_game.state;
    CHECK(other_game.apply(Action::make(RecruitFleets{1, {sea, SeaIndex(sea + 1)}})) != ErrorCode::ok);
    CHECK(other_game.state == before);
}

TEST_CASE("aucune flotte ne peut accoster sur le Kraken ni hors de la mer") {
    auto game = acting(1, God::poseidon);
    const SeaIndex sea = shore_of(game, 1);
    game.state.kraken = sea;
    CHECK(game.apply(Action::make(RecruitFleets{1, {sea}})) == ErrorCode::forbidden_sea);
    CHECK(game.apply(Action::make(RecruitFleets{1, {kNoSea}})) == ErrorCode::not_a_sea);
    CHECK(game.state.fleets[sea].empty());
}

TEST_CASE("un joueur ne recrute que ce que son dieu permet, et jamais pendant un combat") {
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

TEST_CASE("le prix des unités augmente à chaque unité recrutée dans le tour") {
    auto game = acting(1, God::zeus);
    game.state.player(1).gold = 4;
    REQUIRE(game.apply(Action::make(RecruitPriests{1, 1})) == ErrorCode::ok);  // la 1re est gratuite
    CHECK(game.state.player(1).gold == 4);
    CHECK(game.find<Recruited>()->cost == 0);
    game.state.player(1).gold = 3;
    CHECK(game.apply(Action::make(RecruitPriests{1, 1})) == ErrorCode::not_enough_gold);  // la 2e coûte 4
    game.state.player(1).gold = 4;
    REQUIRE(game.apply(Action::make(RecruitPriests{1, 1})) == ErrorCode::ok);
    CHECK(game.state.player(1).gold == 0);
    CHECK(game.state.player(1).priests == 2);
    CHECK(game.state.turn.recruited == 2);
    CHECK(game.apply(Action::make(RecruitPriests{1, 1})) == ErrorCode::bad_unit_count);  // au plus 2 Prêtres par tour
}

TEST_CASE("construire coûte 2 PO et consigne l'événement") {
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

TEST_CASE("décodage des actions de recrutement et de construction") {
    const Board board = load_map(5);
    const Hex shore = board.sea[3];
    const auto fleets = action_from_json(
        board, {{"_", "RecruitFleets"}, {"player", 2}, {"seas", {{shore.x, shore.y}, {-99, -99}}}});
    REQUIRE(fleets.has_value());
    const auto decoded = fleets->get<RecruitFleets>();
    CHECK(decoded.seas == SmallVec<SeaIndex, 4>{3, kNoSea});  // une case hors mer devient kNoSea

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

TEST_CASE("événements de recrutement et de construction au format du protocole") {
    const Board board = load_map(5);
    CHECK(event_to_json(board, Event::make(Recruited{2, Unit::philosopher, 1, 4})) ==
          nlohmann::json{{"_", "Recruited"}, {"player", 2}, {"unit", "philosopher"}, {"count", 1}, {"cost", 4}});
    CHECK(event_to_json(board, Event::make(Built{3, 5, 1, Building::temple, 2})) ==
          nlohmann::json{{"_", "Built"}, {"player", 3}, {"island", 5}, {"slot", 1}, {"building", "temple"}, {"cost", 2}});
    CHECK(event_to_json(board, Event::make(MetropolisCreated{3, 5})) ==
          nlohmann::json{{"_", "MetropolisCreated"}, {"player", 3}, {"island", 5}});
}

// --- déplacements : codes d'erreur exacts et parcours du plateau ---------------------------------
// Plateau en ligne : mer (0,0)..(4,0) (indices 0 à 4), île 1 en (0,1) (voisine de la case 0) et
// île 2 en (4,1) (voisine des cases 3 et 4).

TEST_CASE("les masques de voisinage du plateau") {
    const Line line(God::poseidon);
    CHECK(line.board.sea_near[1] == 0b00101);   // voisines de la case 1 : 0 et 2
    CHECK(line.board.sea_near[0] == 0b00010);
    CHECK(line.board.sea_islands[0] == 0b010);  // l'île 1 touche la case 0
    CHECK(line.board.sea_islands[3] == 0b100);
    CHECK(line.board.sea_islands[2] == 0);
    CHECK(line.board.island_shore[1] == 0b00001);
    CHECK(line.board.island_shore[2] == 0b11000);
}

TEST_CASE("une armée n'atteint une île que par une chaîne continue de flottes amies") {
    Line line(God::ares);
    line.state.fleets[0] = UnitStack(1, 1);
    CHECK(reachable_islands(line.board, line.state, 1, 1) == 0);
    for (const SeaIndex cell : std::array<SeaIndex, 2>{1, 3}) line.state.fleets[cell] = UnitStack(1, 1);  // trou en 2
    CHECK(reachable_islands(line.board, line.state, 1, 1) == 0);
    line.state.fleets[2] = UnitStack(2, 1);  // flotte adverse : ne prolonge pas la chaîne
    CHECK(reachable_islands(line.board, line.state, 1, 1) == 0);
    line.state.fleets[2] = UnitStack(1, 1);
    CHECK(reachable_islands(line.board, line.state, 1, 1) == 0b100);
    CHECK(reachable_islands(line.board, line.state, 1, 2) == 0b010);  // et dans l'autre sens
    CHECK(reachable_islands(line.board, line.state, 2, 1) == 0);      // les flottes sont à l'autre joueur
}

TEST_CASE("déplacer des flottes : chaque refus a son code") {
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

    line.state.fleets[2] = UnitStack(2, 1);  // flotte adverse en 2
    CHECK(go(0, 1, {{1, 0, 0}, {2, 0, 0}, {3, 0, 0}}) == ErrorCode::enemy_in_the_way);
    CHECK(go(0, 1, {{1, 0, 0}, {2, 1, 0}}) == ErrorCode::bad_drop);  // rien à ramasser au combat

    line.state.player(1).gold = 0;
    CHECK(go(0, 1, {{1, 0, 0}}) == ErrorCode::not_enough_gold);
    line.state.player(1).gold = 1;
    CHECK(go(0, 2, {{1, 0, 1}}) == ErrorCode::ok);
    CHECK(line.state.player(1).gold == 0);
    CHECK(line.state.fleets[0] == UnitStack(1, 1));
    CHECK(line.state.fleets[1] == UnitStack(1, 2));  // 1 laissée + 1 qui s'arrête en 1
}

TEST_CASE("déplacer des troupes : refus, prise d'île, dernière île") {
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

    // île 2 : dernière île du joueur 2, sans Métropole ; l'attaquant n'a pas de quoi gagner
    CHECK(go(1, 2, 1) == ErrorCode::last_island);
    // l'attaquant a assez de Métropoles : la conquête gagne la partie, elle est permise
    line.state.buildings[1][0] = Building::metropolis;
    line.state.buildings[2][0] = Building::metropolis;  // 1 + 1 >= 2 (5 joueurs : seuil 2)
    line.state.player_count = 5;
    CHECK(go(1, 2, 1) == ErrorCode::ok);
    CHECK(line.state.island_owner[2] == 1);
    CHECK(line.state.troops[2] == UnitStack(1, 1));
    CHECK(line.state.troops[1] == UnitStack(1, 2));
    CHECK(line.state.player(1).gold == 9);

}

namespace {
/// Îles 1 et 2 à 4 emplacements, île 3 à 1 emplacement ; le joueur 1 joue Arès, flottes sur toute la mer,
/// 3 troupes sur l'île 1. L'île 2, sans troupes, est la dernière du joueur 2.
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

TEST_CASE("dernière île : la Métropole due pour les 4 types compte (docs/derniere-ile.md §4)") {
    for (const bool corrected : {true, false}) {
        CAPTURE(corrected);
        Rules rules{};
        rules.last_island_proof = corrected;
        auto line = last_island_line(rules);
        line.state.player_count = 3;  // il faut 2 Métropoles
        line.state.island_owner[3] = 1;
        line.state.buildings[3][0] = Building::metropolis;
        line.state.buildings[1][0] = Building::temple;
        line.state.buildings[1][1] = Building::fortress;
        line.state.buildings[2][0] = Building::port;
        const auto go = [&] { return line.apply(Action::make(MoveTroops{1, 1, 2, 1})); };

        CHECK(go() == ErrorCode::last_island);  // 3 types seulement : 1 Métropole
        line.state.buildings[2][1] = Building::university;
        if (!corrected) {
            CHECK(go() == ErrorCode::last_island);  // 1.0.3 : la Métropole due était oubliée
            continue;
        }
        CHECK(go() == ErrorCode::ok);
        CHECK(line.state.island_owner[2] == 1);
        CHECK(line.state.pending_metropolis == 1);
    }
}

TEST_CASE("dernière île : la Métropole due ne compte que s'il reste une île pour la recevoir") {
    auto line = last_island_line(Rules{});  // 2 joueurs : il faut 3 Métropoles
    line.state.buildings[1][0] = Building::metropolis;
    line.state.buildings[1][2] = Building::temple;
    line.state.buildings[1][3] = Building::port;
    line.state.buildings[2][0] = Building::metropolis;
    line.state.buildings[2][2] = Building::fortress;
    line.state.buildings[2][3] = Building::university;
    const auto go = [&] { return line.apply(Action::make(MoveTroops{1, 1, 2, 1})); };

    CHECK(go() == ErrorCode::last_island);  // 1 + 1 prise ; les 4 types, mais toutes ses îles ont une Métropole
    line.state.island_owner[3] = 1;         // une île libre : 1 + 1 + 1 due
    CHECK(go() == ErrorCode::ok);
    CHECK(line.state.pending_metropolis == 1);
}

TEST_CASE("réserves de l'édition de l'auteur : 18 Prêtres et 17 Philosophes en tout") {
    auto zeus = acting(1, God::zeus);
    zeus.board.rules.priests = 18;  // variante « matériel limité » (sans limite par défaut depuis la 1.0.9)
    zeus.state.player(2).priests = 17;
    REQUIRE(zeus.apply(Action::make(RecruitPriests{1, 1})) == ErrorCode::ok);  // le 18e
    CHECK(zeus.apply(Action::make(RecruitPriests{1, 1})) == ErrorCode::priest_pool_empty);

    auto athena = acting(1, God::athena);
    athena.board.rules.philosophers = 17;
    athena.state.player(2).philosophers = 16;
    REQUIRE(athena.apply(Action::make(RecruitPhilosophers{1, 1, {}})) == ErrorCode::ok);  // le 17e
    CHECK(athena.apply(Action::make(RecruitPhilosophers{1, 1, {}})) == ErrorCode::philosopher_pool_empty);
}

TEST_CASE("1.0.9 : Prêtres sans limite par défaut") {
    auto zeus = acting(1, God::zeus);
    zeus.state.player(2).priests = 30;
    CHECK(zeus.apply(Action::make(RecruitPriests{1, 1})) == ErrorCode::ok);
}