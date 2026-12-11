// Créatures : piste, achat, remplacement. Le détail des règles est comparé à Python par
// game_traces.json ; ici le décodage JSON, les événements et quelques cas à la main.

#include "helpers.hpp"
#include "iraklia/cycle.hpp"

using namespace testing_helpers;

TEST_CASE("décodage des achats et remplacements de créatures") {
    const Board board = load_map(5);
    const auto buy = action_from_json(
        board, {{"_", "BuyCreature"}, {"player", 3}, {"slot", 2}, {"effect", {{"_", "FatesEffect"}}}});
    REQUIRE(buy.has_value());
    CHECK(*buy == Action::make(BuyCreature{3, 2, Effect::make(FatesEffect{})}));
    CHECK(action_from_json(board, {{"_", "ReplaceCreature"}, {"player", 2}, {"slot", 1}}).value() ==
          Action::make(ReplaceCreature{2, 1}));
    // un effet pas encore porté est refusé au décodage, pas ignoré
    CHECK_FALSE(action_from_json(board, {{"_", "BuyCreature"}, {"player", 3}, {"slot", 0},
                                         {"effect", {{"_", "SirenEffect"}}}}).has_value());
    CHECK_FALSE(action_from_json(board, {{"_", "BuyCreature"}, {"player", 3}, {"slot", 0}}).has_value());
}

TEST_CASE("événements de créatures au format du protocole") {
    const Board board = load_map(5);
    CHECK(event_to_json(board, Event::make(CreatureBought{2, Creature::fates, 1, 3})) ==
          nlohmann::json{{"_", "CreatureBought"}, {"player", 2}, {"creature", "fates"}, {"slot", 1}, {"cost", 3}});
    CHECK(event_to_json(board, Event::make(CreatureEffect{2, Creature::fates, {7, 0, 0}})) ==
          nlohmann::json{{"_", "CreatureEffect"}, {"player", 2}, {"creature", "fates"}, {"detail", "revenus : 7 PO"}});
    CHECK(event_to_json(board, Event::make(TrackReplaced{1, 0, Creature::siren, Creature::sylph})) ==
          nlohmann::json{{"_", "TrackReplaced"}, {"player", 1}, {"slot", 0}, {"discarded", "siren"}, {"drawn", "sylph"}});
    CHECK(event_to_json(board, Event::make(TrackReplaced{1, 0, Creature::siren, Creature::none}))["drawn"].is_null());
}

TEST_CASE("les Parques rapportent les revenus du joueur, et la carte va à la défausse") {
    auto game = start();
    game.state.phase = Phase::actions;
    game.state.turn_order.clear();
    game.state.action_order.clear();
    game.state.action_order.push_back({1, God::ares});
    game.state.action_cursor = 0;
    game.state.player(1).gold = 10;
    game.state.creature_track = {Creature::siren, Creature::fates, Creature::none};
    game.state.creature_discard.clear();
    const auto gain = income(game.board, game.state, 1);

    REQUIRE(game.apply(Action::make(BuyCreature{1, 1, Effect::make(FatesEffect{})})) == ErrorCode::ok);
    CHECK(game.state.player(1).gold == 10 - 3 + gain);  // case 2 de la piste : 3 PO
    CHECK(game.state.creature_track[1] == Creature::none);
    CHECK(game.state.creature_discard.size() == 1);
    CHECK(game.state.creature_discard[0] == Creature::fates);
    CHECK(game.count<CreatureBought>() == 1);
    CHECK(game.find<CreatureEffect>()->values[0] == gain);

    CHECK(game.apply(Action::make(BuyCreature{1, 1, Effect::make(FatesEffect{})})) == ErrorCode::empty_track_slot);
    CHECK(game.apply(Action::make(BuyCreature{1, 0, Effect::make(FatesEffect{})})) == ErrorCode::effect_mismatch);
    CHECK(game.apply(Action::make(BuyCreature{1, 3, Effect::make(FatesEffect{})})) == ErrorCode::bad_track_slot);
    CHECK(game.apply(Action::make(ReplaceCreature{1, 0})) == ErrorCode::wrong_god);  // Arès, pas Zeus
}

TEST_CASE("Apollon n'appelle pas de créature") {
    auto game = start();
    game.state.phase = Phase::actions;
    game.state.turn_order.clear();
    game.state.action_order.clear();
    game.state.action_order.push_back({1, God::apollo});
    game.state.action_cursor = 0;
    game.state.creature_track = {Creature::fates, Creature::none, Creature::none};
    CHECK(game.apply(Action::make(BuyCreature{1, 0, Effect::make(FatesEffect{})})) == ErrorCode::wrong_god);
}

TEST_CASE("le tampon d'événements garde tout jusqu'à `flush`") {
    BufferSink<4> buffer;
    buffer.emit(Event::make(TurnEnded{1}));
    buffer.emit(Event::make(TurnEnded{2}));
    EventLog log;
    CHECK(log.events.empty());
    buffer.flush(log);
    REQUIRE(log.events.size() == 2);
    CHECK(log.events[1].get<TurnEnded>().player == 2);
}
