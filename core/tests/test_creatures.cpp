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
                                         {"effect", {{"_", "SylphEffect"}, {"moves", nlohmann::json::array()}}}})
                    .has_value());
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

namespace {
std::optional<Effect> decode(const Board& board, const nlohmann::json& effect) {
    const auto action = action_from_json(board, {{"_", "BuyCreature"}, {"player", 1}, {"slot", 0}, {"effect", effect}});
    if (!action) return std::nullopt;
    return action->get<BuyCreature>().effect;
}
}  // namespace

TEST_CASE("décodage des effets simples") {
    const Board board = load_map(5);
    using nlohmann::json;
    const Hex sea = board.sea[3];
    const Hex land = board.islands[1].tiles[0];  // une case de terre

    const auto siren = decode(board, {{"_", "SirenEffect"}, {"target", json::array({sea.x, sea.y})}, {"take_from", nullptr}});
    REQUIRE(siren);
    CHECK(siren->get<SirenEffect>().target == 3);
    CHECK(siren->get<SirenEffect>().take_from == kNoSea);
    const auto taken = decode(board, {{"_", "SirenEffect"}, {"target", json::array({sea.x, sea.y})},
                                      {"take_from", json::array({sea.x, sea.y})}});
    CHECK(taken->get<SirenEffect>().take_from == 3);
    // une case donnée qui n'est pas de la mer ne se confond pas avec « aucune »
    const auto bad = decode(board, {{"_", "SirenEffect"}, {"target", json::array({sea.x, sea.y})},
                                    {"take_from", json::array({land.x, land.y})}});
    CHECK(bad->get<SirenEffect>().take_from == kBadSea);
    const auto off = decode(board, {{"_", "SirenEffect"}, {"target", json::array({land.x, land.y})}});
    CHECK(off->get<SirenEffect>().target == kNoSea);

    const auto pegasus = decode(board, {{"_", "PegasusEffect"}, {"origin", 6}, {"destination", 7}, {"count", 2}});
    CHECK(pegasus->get<PegasusEffect>().destination == 7);
    CHECK(decode(board, {{"_", "GiantEffect"}, {"island", 6}, {"slot", 1}})->get<GiantEffect>().slot == 1);
    CHECK(decode(board, {{"_", "HarpyEffect"}, {"island", 6}})->get<HarpyEffect>().island == 6);
    CHECK(decode(board, {{"_", "GriffinEffect"}, {"target", 4}})->get<GriffinEffect>().target == 4);
    CHECK(decode(board, {{"_", "DryadEffect"}, {"target", 2}})->get<DryadEffect>().target == 2);

    const auto satyr = decode(board, {{"_", "SatyrEffect"}, {"target", 2}, {"metropolis_island", nullptr}});
    CHECK(satyr->get<SatyrEffect>().metropolis_island == 0);
    CHECK(decode(board, {{"_", "SatyrEffect"}, {"target", 2}, {"metropolis_island", 7}})
              ->get<SatyrEffect>().metropolis_island == 7);

    const auto cyclops = decode(board, {{"_", "CyclopsEffect"}, {"island", 6}, {"slot", 1}, {"building", "temple"},
                                        {"metropolis_island", 7}, {"remove", json::array({json::array({6, 0})})}});
    const auto c = cyclops->get<CyclopsEffect>();
    CHECK(c.building == Building::temple);
    CHECK(c.metropolis_island == 7);
    REQUIRE(c.remove.size() == 1);
    CHECK(c.remove[0].island == 6);
    CHECK_FALSE(decode(board, {{"_", "CyclopsEffect"}, {"island", 6}, {"slot", 1}, {"building", "forum"}}));

    const auto sphinx = decode(board, {{"_", "SphinxEffect"}, {"fleets", json::array({json::array({sea.x, sea.y})})},
                                       {"troops", json::array({6, 7})}, {"priests", 2}, {"philosophers", 1}});
    const auto sold = sphinx->get<SphinxEffect>();
    CHECK(sold.fleets.size() == 1);
    CHECK(sold.troops.size() == 2);
    CHECK(sold.priests == 2);
    CHECK(sold.philosophers == 1);
    // plus de pions que la capacité : refusé au décodage plutôt que tronqué
    CHECK_FALSE(decode(board, {{"_", "SphinxEffect"}, {"fleets", json::array()},
                               {"troops", json::array({1, 2, 3, 4, 5, 6, 7, 8, 9})}}));
}

TEST_CASE("les textes des effets de créatures sont ceux de Python") {
    const Board board = load_map(5);
    const auto detail = [&](Creature creature, std::array<std::uint16_t, 3> values) {
        return event_to_json(board, Event::make(CreatureEffect{1, creature, values}))["detail"];
    };
    const Hex cell = board.sea[3];
    CHECK(detail(Creature::siren, {3, 0, 0}) ==
          "flotte prise en Hex(x=" + std::to_string(cell.x) + ", y=" + std::to_string(cell.y) + ")");
    CHECK(detail(Creature::giant, {6, 0, 0}) == "bâtiment détruit sur l'île 6");
    CHECK(detail(Creature::sphinx, {3, 0, 0}) == "3 pion(s) revendus");
    CHECK(detail(Creature::harpy, {7, 0, 0}) == "troupe retirée de 7");
    CHECK(detail(Creature::griffin, {5, 2, 11}) == "5 PO volés au joueur 2 (fortune : 11 PO)");
    CHECK(detail(Creature::satyr, {2, 0, 0}) == "Philosophe volé au joueur 2");
    CHECK(detail(Creature::dryad, {2, 0, 0}) == "Prêtre volé au joueur 2");
}
