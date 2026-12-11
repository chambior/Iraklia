// Recruter et construire : cas que les traces de Python ne peuvent pas porter (combats pas encore
// portés, Kraken) et décodage JSON. Les règles elles-mêmes sont vérifiées par game_traces.json.

#include "helpers.hpp"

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

TEST_CASE("recruter une flotte sur une mer occupée par un adversaire attend le jalon des combats") {
    auto game = acting(1, God::poseidon);
    const SeaIndex sea = shore_of(game, 1);
    game.state.fleets[sea] = UnitStack(2, 1);
    const State before = game.state;
    CHECK(game.apply(Action::make(RecruitFleets{1, {sea}})) == ErrorCode::not_implemented);
    CHECK(game.state == before);
    // deux cases attaquées à la fois : refusé pour de bon
    const SeaIndex other = shore_of(game, 1) == sea ? SeaIndex(sea + 1) : shore_of(game, 1);
    CHECK(game.apply(Action::make(RecruitFleets{1, {sea, other}})) != ErrorCode::ok);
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
    CHECK(event_to_json(Event::make(Recruited{2, Unit::philosopher, 1, 4})) ==
          nlohmann::json{{"_", "Recruited"}, {"player", 2}, {"unit", "philosopher"}, {"count", 1}, {"cost", 4}});
    CHECK(event_to_json(Event::make(Built{3, 5, 1, Building::temple, 2})) ==
          nlohmann::json{{"_", "Built"}, {"player", 3}, {"island", 5}, {"slot", 1}, {"building", "temple"}, {"cost", 2}});
    CHECK(event_to_json(Event::make(MetropolisCreated{3, 5})) ==
          nlohmann::json{{"_", "MetropolisCreated"}, {"player", 3}, {"island", 5}});
}
