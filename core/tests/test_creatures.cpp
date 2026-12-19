// Creatures: track, purchase, replacement. The rule details are compared with Python through
// game_traces.json; here JSON decoding, events and a few hand-made cases.

#include <bit>

#include "helpers.hpp"
#include "iraklia/cycle.hpp"
#include "iraklia/legal.hpp"
#include "iraklia/queries.hpp"

using namespace testing_helpers;

TEST_CASE("decoding creature purchases and replacements") {
    const Board board = load_map(5);
    const auto buy = action_from_json(
        board, {{"_", "BuyCreature"}, {"player", 3}, {"slot", 2}, {"effect", {{"_", "FatesEffect"}}}});
    REQUIRE(buy.has_value());
    CHECK(*buy == Action::make(BuyCreature{3, 2, Effect::make(FatesEffect{})}));
    CHECK(action_from_json(board, {{"_", "ReplaceCreature"}, {"player", 2}, {"slot", 1}}).value() ==
          Action::make(ReplaceCreature{2, 1}));
    // an unknown effect is rejected at decoding, not ignored
    CHECK_FALSE(action_from_json(board, {{"_", "BuyCreature"}, {"player", 3}, {"slot", 0},
                                         {"effect", {{"_", "DragonEffect"}}}})
                    .has_value());
    CHECK_FALSE(action_from_json(board, {{"_", "BuyCreature"}, {"player", 3}, {"slot", 0}}).has_value());
}

TEST_CASE("creature events in the protocol format") {
    const Board board = load_map(5);
    CHECK(event_to_json(board, Event::make(CreatureBought{2, Creature::fates, 1, 3})) ==
          nlohmann::json{{"_", "CreatureBought"}, {"player", 2}, {"creature", "fates"}, {"slot", 1}, {"cost", 3}});
    CHECK(event_to_json(board, Event::make(CreatureEffect{2, Creature::fates, {7, 0, 0}})) ==
          nlohmann::json{{"_", "CreatureEffect"}, {"player", 2}, {"creature", "fates"}, {"detail", "revenus : 7 PO"},
                         {"args", {{"gold", 7}}}});
    CHECK(event_to_json(board, Event::make(TrackReplaced{1, 0, Creature::siren, Creature::sylph})) ==
          nlohmann::json{{"_", "TrackReplaced"}, {"player", 1}, {"slot", 0}, {"discarded", "siren"}, {"drawn", "sylph"}});
    CHECK(event_to_json(board, Event::make(TrackReplaced{1, 0, Creature::siren, Creature::none}))["drawn"].is_null());
}

TEST_CASE("the Fates yield the player's income, and the card goes to the discard pile") {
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
    CHECK(game.state.player(1).gold == 10 - 3 + gain);  // track slot 2: 3 gold
    CHECK(game.state.creature_track[1] == Creature::none);
    CHECK(game.state.creature_discard.size() == 1);
    CHECK(game.state.creature_discard[0] == Creature::fates);
    CHECK(game.count<CreatureBought>() == 1);
    CHECK(game.find<CreatureEffect>()->values[0] == gain);

    CHECK(game.apply(Action::make(BuyCreature{1, 1, Effect::make(FatesEffect{})})) == ErrorCode::empty_track_slot);
    CHECK(game.apply(Action::make(BuyCreature{1, 0, Effect::make(FatesEffect{})})) == ErrorCode::effect_mismatch);
    CHECK(game.apply(Action::make(BuyCreature{1, 3, Effect::make(FatesEffect{})})) == ErrorCode::bad_track_slot);
    CHECK(game.apply(Action::make(ReplaceCreature{1, 0})) == ErrorCode::wrong_god);  // Ares, not Zeus
}

TEST_CASE("Apollo does not summon creatures") {
    auto game = start();
    game.state.phase = Phase::actions;
    game.state.turn_order.clear();
    game.state.action_order.clear();
    game.state.action_order.push_back({1, God::apollo});
    game.state.action_cursor = 0;
    game.state.creature_track = {Creature::fates, Creature::none, Creature::none};
    CHECK(game.apply(Action::make(BuyCreature{1, 0, Effect::make(FatesEffect{})})) == ErrorCode::wrong_god);
}

TEST_CASE("the event buffer keeps everything until `flush`") {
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

TEST_CASE("decoding simple effects") {
    const Board board = load_map(5);
    using nlohmann::json;
    const Hex sea = board.sea[3];
    const Hex land = board.islands[1].tiles[0];  // a land hex

    const auto siren = decode(board, {{"_", "SirenEffect"}, {"target", json::array({sea.x, sea.y})}, {"take_from", nullptr}});
    REQUIRE(siren);
    CHECK(siren->get<SirenEffect>().target == 3);
    CHECK(siren->get<SirenEffect>().take_from == kNoSea);
    const auto taken = decode(board, {{"_", "SirenEffect"}, {"target", json::array({sea.x, sea.y})},
                                      {"take_from", json::array({sea.x, sea.y})}});
    CHECK(taken->get<SirenEffect>().take_from == 3);
    // a given hex that is not sea is not confused with "none"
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
    // more pawns than the capacity: rejected at decoding rather than truncated
    CHECK_FALSE(decode(board, {{"_", "SphinxEffect"}, {"fleets", json::array()},
                               {"troops", json::array({1, 2, 3, 4, 5, 6, 7, 8, 9})}}));
}

TEST_CASE("creature effect texts match Python's") {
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

TEST_CASE("Zephyr: decoding, writing and the old trace format") {
    const Board board = load_map(5);
    using nlohmann::json;
    const auto cell = [&](std::size_t i) { return json::array({board.sea[i].x, board.sea[i].y}); };
    const auto hop = [&](std::size_t from, std::size_t to, unsigned count) {
        return json{{"from", cell(from)}, {"to", cell(to)}, {"count", count}};
    };

    const json data = {{"_", "SylphEffect"}, {"moves", json::array({hop(2, 3, 2), hop(3, 4, 1)})}};
    const auto decoded = decode(board, data);
    REQUIRE(decoded);
    const auto sylph = decoded->get<SylphEffect>();
    REQUIRE(sylph.moves.size() == 2);
    CHECK(sylph.moves[0] == SylphMove{2, 3, 2});
    CHECK(sylph.moves[1] == SylphMove{3, 4, 1});
    const json action = {{"_", "BuyCreature"}, {"player", 1}, {"slot", 0}, {"effect", data}};
    CHECK(action_to_json(board, action_from_json(board, action).value()) == action);  // is written back identically

    // ten moves pass, eleven do not
    json moves = json::array();
    for (int i = 0; i < 10; ++i) moves.push_back(hop(2, 3, 1));
    CHECK(decode(board, {{"_", "SylphEffect"}, {"moves", moves}}));
    moves.push_back(hop(3, 2, 1));
    CHECK_FALSE(decode(board, {{"_", "SylphEffect"}, {"moves", moves}}));

    // old format (frozen traces): a group that picks up and drops ships on the way becomes
    // a sequence of one-hex steps
    const auto leg = [&](PlayerId player, std::size_t origin, unsigned count, json steps) {
        return json{{"_", "MoveFleets"}, {"player", player}, {"origin", cell(origin)}, {"count", count}, {"steps", steps}};
    };
    const auto step = [&](std::size_t to, unsigned pickup = 0, unsigned drop = 0) {
        return json{{"_", "FleetStep"}, {"to", cell(to)}, {"pickup", pickup}, {"drop", drop}};
    };
    const auto legacy = decode(board, {{"_", "SylphEffect"},
                                       {"moves", json::array({leg(1, 2, 3, json::array({step(3, 2, 0), step(4, 0, 1)})),
                                                              leg(1, 4, 4, json::array({step(5)}))})}});
    REQUIRE(legacy);
    const auto converted = legacy->get<SylphEffect>().moves;
    REQUIRE(converted.size() == 3);
    CHECK(converted[0] == SylphMove{2, 3, 3});
    CHECK(converted[1] == SylphMove{3, 4, 5});  // 3 + 2 picked up
    CHECK(converted[2] == SylphMove{4, 5, 4});
    // the fleets are the buyer's; dropping more ships than you have gives a rejected step
    CHECK_FALSE(decode(board, {{"_", "SylphEffect"}, {"moves", json::array({leg(2, 2, 1, json::array({step(3)}))})}}));
    const auto too_many = decode(board, {{"_", "SylphEffect"}, {"moves", json::array({leg(1, 2, 1, json::array({step(3, 0, 2)}))})}});
    REQUIRE(too_many);
    CHECK(too_many->get<SylphEffect>().moves[0].count == 0);
}

namespace {

/// 5-player game where player 1 can summon the Zephyr (track slot 0); no fleet placed.
Game sylph_game() {
    auto game = start();
    game.state.phase = Phase::actions;
    game.state.turn_order.clear();
    game.state.action_order.clear();
    game.state.action_order.push_back({1, God::ares});
    game.state.action_cursor = 0;
    game.state.player(1).gold = 10;
    game.state.creature_track = {Creature::sylph, Creature::none, Creature::none};
    game.state.creature_discard.clear();
    game.state.figurines.clear();
    game.state.kraken = kNoSea;
    game.state.fleets = {};
    return game;
}

std::vector<SeaIndex> sea_neighbours(const Board& board, SeaIndex cell) {
    std::vector<SeaIndex> out;
    for (std::uint64_t bits = board.sea_near[cell]; bits != 0; bits &= bits - 1) {
        out.push_back(static_cast<SeaIndex>(std::countr_zero(bits)));
    }
    return out;
}

/// Three sea hexes a - b - c in a line (b next to a and c, c different from a).
std::array<SeaIndex, 3> sea_line(const Board& board) {
    for (SeaIndex a = 0; a < board.sea.size(); ++a) {
        for (const SeaIndex b : sea_neighbours(board, a)) {
            for (const SeaIndex c : sea_neighbours(board, b)) {
                if (c != a && ((board.sea_near[a] >> c) & 1U) == 0) return {a, b, c};
            }
        }
    }
    FAIL("pas de ligne de trois cases de mer");
    return {};
}

ErrorCode call_sylph(Game& game, std::initializer_list<SylphMove> moves) {
    SylphEffect effect;
    for (const SylphMove& move : moves) effect.moves.push_back(move);
    return game.apply(Action::make(BuyCreature{1, 0, Effect::make(effect)}));
}

}  // namespace

TEST_CASE("Zephyr: ten one-hex steps, shared among fleets, with the chosen number of ships") {
    auto game = sylph_game();
    const auto [a, b, c] = sea_line(game.board);
    game.state.fleets[a] = UnitStack(1, 3);

    // 1 ship leaves alone, then 2 more join it and all 3 go on: 4 steps
    REQUIRE(call_sylph(game, {{a, b, 1}, {a, b, 2}, {b, c, 3}, {c, b, 1}}) == ErrorCode::ok);
    CHECK(game.state.fleets[a].empty());
    CHECK(game.state.fleets[b] == UnitStack(1, 1));
    CHECK(game.state.fleets[c] == UnitStack(1, 2));
    CHECK(game.count<FleetsMoved>() == 4);
    CHECK(game.state.player(1).gold == 10 - game.find<CreatureBought>()->cost);  // the card's price, nothing more
}

TEST_CASE("Zephyr: at most ten steps, a step goes from a hex to its neighbour with ships present") {
    const auto ten = [](SeaIndex a, SeaIndex b, std::size_t n) {
        SylphEffect effect;
        for (std::size_t i = 0; i < n; ++i) effect.moves.push_back(i % 2 == 0 ? SylphMove{a, b, 1} : SylphMove{b, a, 1});
        return effect;
    };
    auto game = sylph_game();
    const auto [a, b, c] = sea_line(game.board);
    game.state.fleets[a] = UnitStack(1, 2);
    const State before = game.state;

    {  // 0 steps: optional in 1.0.4 (FAQ), rejected before
        auto old = game;
        old.board.rules.mandatory_effects = false;
        CHECK(call_sylph(old, {}) == ErrorCode::bad_step_count);
        auto now = game;
        CHECK(call_sylph(now, {}) == ErrorCode::ok);
        CHECK(now.state.fleets[a] == UnitStack(1, 2));
    }
    CHECK(call_sylph(game, {{a, c, 1}}) == ErrorCode::not_adjacent);
    CHECK(call_sylph(game, {{a, b, 3}}) == ErrorCode::not_enough_units);
    CHECK(call_sylph(game, {{a, b, 0}}) == ErrorCode::not_enough_units);
    CHECK(call_sylph(game, {{b, c, 1}}) == ErrorCode::no_fleet_here);
    CHECK(call_sylph(game, {{a, b, 1}, {b, c, 2}}) == ErrorCode::not_enough_units);  // only 1 ship reached b
    CHECK(game.state == before);  // a rejected call leaves nothing behind

    REQUIRE(game.apply(Action::make(BuyCreature{1, 0, Effect::make(ten(a, b, kSylphMoves))})) == ErrorCode::ok);
    CHECK(game.state.fleets[a] == UnitStack(1, 2));  // there and back: 10 steps, the ship is back
}

TEST_CASE("Zephyr: a battle can only come from the last step, and the Kraken blocks the way") {
    auto game = sylph_game();
    const auto [a, b, c] = sea_line(game.board);
    game.state.fleets[a] = UnitStack(1, 3);
    game.state.fleets[b] = UnitStack(2, 1);
    const State before = game.state;

    CHECK(call_sylph(game, {{a, b, 2}, {a, b, 1}}) == ErrorCode::sylph_battle_not_last);
    CHECK(game.state == before);

    game.state.kraken = b;
    CHECK(call_sylph(game, {{a, b, 1}}) == ErrorCode::forbidden_sea);
    game.state.kraken = kNoSea;

    REQUIRE(call_sylph(game, {{a, b, 2}}) == ErrorCode::ok);
    CHECK(game.state.fleets[a] == UnitStack(1, 1));
    const auto started = game.find<BattleStarted>();
    REQUIRE(started);
    CHECK(started->attacker == 1);
    CHECK(started->attackers == 2);
}

TEST_CASE("Zephyr: no crossing a Polyphemus shore (old rules: without stopping there)") {
    auto game = sylph_game();
    const Board& board = game.board;
    // an island, a hex s on its shore, and two hexes off the shore on either side of s
    for (IslandId island = 1; island < kMaxIslands; ++island) {
        const std::uint64_t shore = board.island_shore[island];
        if (shore == 0) continue;
        for (std::uint64_t bits = shore; bits != 0; bits &= bits - 1) {
            const auto s = static_cast<SeaIndex>(std::countr_zero(bits));
            std::vector<SeaIndex> outside;
            for (const SeaIndex n : sea_neighbours(board, s)) {
                if (((shore >> n) & 1U) == 0) outside.push_back(n);
            }
            if (outside.size() < 2) continue;
            const SeaIndex a = outside[0];
            const SeaIndex c = outside[1];
            game.state.figurines.push_back(Figurine{Creature::polyphemus, 2, island});
            game.state.fleets[a] = UnitStack(1, 1);
            CHECK(call_sylph(game, {{a, s, 1}}) == ErrorCode::forbidden_sea);
            CHECK(call_sylph(game, {{a, s, 1}, {s, c, 1}}) == ErrorCode::forbidden_sea);
            game.board.rules.polyphemus_blocks_passage = false;  // rules 1.0.2 and earlier
            CHECK(call_sylph(game, {{a, s, 1}}) == ErrorCode::forbidden_sea);
            REQUIRE(call_sylph(game, {{a, s, 1}, {s, c, 1}}) == ErrorCode::ok);
            CHECK(game.state.fleets[c] == UnitStack(1, 1));
            return;
        }
    }
    FAIL("pas de rivage traversable sur la carte à 5 joueurs");
}

TEST_CASE("Chimera: decoding and copying a card from the discard pile") {
    const Board board = load_map(5);
    using nlohmann::json;
    const auto chimera = decode(board, {{"_", "ChimeraEffect"}, {"pick", "giant"},
                                        {"effect", {{"_", "GiantEffect"}, {"island", 6}, {"slot", 0}}}});
    REQUIRE(chimera);
    CHECK(chimera->get<ChimeraEffect>().pick == Creature::giant);
    CHECK(chimera->get<ChimeraEffect>().effect.kind() == EffectKind::giant);
    CHECK(chimera->get<ChimeraEffect>().effect.get<GiantEffect>().island == 6);
    // no unknown creature, no Chimera inside the Chimera
    CHECK_FALSE(decode(board, {{"_", "ChimeraEffect"}, {"pick", "dragon"}, {"effect", {{"_", "FatesEffect"}}}}));
    CHECK_FALSE(decode(board, {{"_", "ChimeraEffect"}, {"pick", "fates"},
                               {"effect", {{"_", "ChimeraEffect"}, {"pick", "fates"}, {"effect", {{"_", "FatesEffect"}}}}}}));
}

TEST_CASE("the Chimera reshuffles draw pile, discard pile and itself") {
    auto game = start();
    game.state.phase = Phase::actions;
    game.state.action_order.clear();
    game.state.action_order.push_back({1, God::ares});
    game.state.action_cursor = 0;
    game.state.player(1).gold = 50;
    game.state.creature_track = {Creature::chimera, Creature::none, Creature::none};
    game.state.creature_draw = {Creature::satyr};
    game.state.creature_discard = {Creature::dryad, Creature::fates, Creature::griffin};
    const auto copy = [](Creature pick) {
        return Action::make(BuyCreature{1, 0, Effect::make(ChimeraEffect{pick, BasicEffect::make(FatesEffect{})})});
    };

    CHECK(game.apply(copy(Creature::chimera)) == ErrorCode::effect_mismatch);  // it does not copy itself
    CHECK(game.apply(copy(Creature::harpy)) == ErrorCode::not_in_discard);
    CHECK(game.apply(copy(Creature::dryad)) == ErrorCode::effect_mismatch);  // the Fates are not the Dryad
    CHECK(game.state.creature_discard.size() == 3);  // nothing moved

    REQUIRE(game.apply(copy(Creature::fates)) == ErrorCode::ok);
    CHECK(game.state.creature_discard.empty());
    CHECK(game.state.creature_draw.size() == 5);  // satyr, dryad, griffin, fates, chimera
    for (const Creature card : {Creature::satyr, Creature::dryad, Creature::griffin, Creature::fates, Creature::chimera}) {
        CHECK(game.state.creature_draw.contains(card));
    }
    CHECK(game.state.creature_track[0] == Creature::none);
    CHECK(game.apply(copy(Creature::fates)) == ErrorCode::empty_track_slot);
}

TEST_CASE("decoding figurines, Polyphemus and the Kraken") {
    const Board board = load_map(5);
    using nlohmann::json;
    const auto cell = [&](std::size_t i) { return json::array({board.sea[i].x, board.sea[i].y}); };
    const Hex land = board.islands[1].tiles[0];

    const auto minotaur = decode(board, {{"_", "FigurineEffect"}, {"creature", "minotaur"}, {"island", 6}});
    REQUIRE(minotaur);
    CHECK(minotaur->get<FigurineEffect>().creature == Creature::minotaur);
    CHECK(minotaur->get<FigurineEffect>().island == 6);
    CHECK_FALSE(decode(board, {{"_", "FigurineEffect"}, {"creature", "dragon"}, {"island", 6}}));

    const auto polyphemus = decode(board, {{"_", "PolyphemusEffect"}, {"island", 4},
                                           {"pushes", json::array({json::array({cell(3), cell(4)}),
                                                                   json::array({cell(5), nullptr}),
                                                                   json::array({cell(6), json::array({land.x, land.y})})})}});
    REQUIRE(polyphemus);
    const auto pushes = polyphemus->get<PolyphemusEffect>().pushes;
    REQUIRE(pushes.size() == 3);
    CHECK(pushes[0].origin == 3);
    CHECK(pushes[0].destination == 4);
    CHECK(pushes[1].destination == kNoSea);   // destroyed
    CHECK(pushes[2].destination == kBadSea);  // not sea: rejected later
    CHECK(decode(board, {{"_", "PolyphemusEffect"}, {"island", 4}})->get<PolyphemusEffect>().pushes.empty());
    json many = json::array();
    for (int i = 0; i < 13; ++i) many.push_back(json::array({cell(3), nullptr}));
    CHECK_FALSE(decode(board, {{"_", "PolyphemusEffect"}, {"island", 4}, {"pushes", many}}));

    const auto kraken = decode(board, {{"_", "KrakenEffect"}, {"start", cell(2)}, {"path", json::array({cell(3), cell(4)})}});
    REQUIRE(kraken);
    CHECK(kraken->get<KrakenEffect>().start == 2);
    CHECK(kraken->get<KrakenEffect>().path.size() == 2);
    CHECK(decode(board, {{"_", "KrakenEffect"}, {"start", cell(2)}})->get<KrakenEffect>().path.empty());
    CHECK(decode(board, {{"_", "KrakenEffect"}, {"start", json::array({land.x, land.y})}})->get<KrakenEffect>().start ==
          kBadSea);
    json long_path = json::array();
    for (int i = 0; i < 17; ++i) long_path.push_back(cell(3));
    CHECK_FALSE(decode(board, {{"_", "KrakenEffect"}, {"start", cell(2)}, {"path", long_path}}));
}

TEST_CASE("figurine and Kraken texts match Python's") {
    const Board board = load_map(5);
    const auto detail = [&](Creature creature, std::array<std::uint16_t, 3> values) {
        return event_to_json(board, Event::make(CreatureEffect{1, creature, values}))["detail"];
    };
    CHECK(detail(Creature::minotaur, {6, 0, 0}) == "figurine posée sur l'île 6");
    CHECK(detail(Creature::medusa, {7, 0, 0}) == "figurine posée sur l'île 7");
    CHECK(detail(Creature::chiron, {8, 0, 0}) == "figurine posée sur l'île 8");
    CHECK(detail(Creature::polyphemus, {4, 2, 0}) == "flottes repoussées de l'île 4, 2 détruite(s)");
    CHECK(detail(Creature::polyphemus, {4, 0, 1}) == "annulé par une autre figurine");
    const Hex cell = board.sea[3];
    CHECK(detail(Creature::kraken, {3, 5, 0}) ==
          "Kraken en Hex(x=" + std::to_string(cell.x) + ", y=" + std::to_string(cell.y) + "), 5 flotte(s) détruite(s)");
}

TEST_CASE("creature effect args name the values of the detail") {
    using nlohmann::json;
    const Board board = load_map(5);
    const auto args = [&](Creature creature, std::array<std::uint16_t, 3> values) {
        return event_to_json(board, Event::make(CreatureEffect{1, creature, values}))["args"];
    };
    const json hex = json::array({board.sea[3].x, board.sea[3].y});
    CHECK(args(Creature::fates, {7, 0, 0}) == json{{"gold", 7}});
    CHECK(args(Creature::siren, {3, 0, 0}) == json{{"hex", hex}});
    CHECK(args(Creature::giant, {6, 0, 0}) == json{{"island", 6}});
    CHECK(args(Creature::sphinx, {3, 0, 0}) == json{{"count", 3}});
    CHECK(args(Creature::harpy, {7, 0, 0}) == json{{"island", 7}});
    CHECK(args(Creature::griffin, {5, 2, 11}) == json{{"gold", 5}, {"player", 2}, {"fortune", 11}});
    CHECK(args(Creature::satyr, {2, 0, 0}) == json{{"player", 2}});
    CHECK(args(Creature::dryad, {4, 0, 0}) == json{{"player", 4}});
    CHECK(args(Creature::minotaur, {6, 0, 0}) == json{{"island", 6}});
    CHECK(args(Creature::medusa, {7, 0, 0}) == json{{"island", 7}});
    CHECK(args(Creature::chiron, {8, 0, 0}) == json{{"island", 8}});
    CHECK(args(Creature::polyphemus, {4, 2, 0}) == json{{"island", 4}, {"destroyed", 2}, {"cancelled", false}});
    CHECK(args(Creature::polyphemus, {4, 0, 1}) == json{{"island", 4}, {"destroyed", 0}, {"cancelled", true}});
    CHECK(args(Creature::kraken, {3, 5, 0}) == json{{"hex", hex}, {"destroyed", 5}});
}

TEST_CASE("queries on figurines and forbidden seas") {
    auto game = start();
    CHECK(figurine_on(game.state, Creature::medusa, 3) == nullptr);
    CHECK(minotaur_units(game.state, 3, 2) == 0);
    CHECK(forbidden_seas(game.board, game.state) == 0);

    game.state.figurines.push_back(Figurine{Creature::minotaur, 2, 3});
    game.state.figurines.push_back(Figurine{Creature::polyphemus, 1, 6});
    CHECK(figurine_on(game.state, Creature::minotaur, 3) != nullptr);
    CHECK(figurine_on(game.state, Creature::minotaur, 4) == nullptr);
    CHECK(figurine_on(game.state, Creature::medusa, 3) == nullptr);  // the creature matters too
    CHECK(minotaur_units(game.state, 3, 2) == 2);
    CHECK(minotaur_units(game.state, 3, 1) == 0);  // only for its owner
    CHECK(minotaur_units(game.state, 4, 2) == 0);  // only on its island
    CHECK(polyphemus_shore(game.board, game.state) == game.board.island_shore[6]);
    CHECK(forbidden_seas(game.board, game.state) == game.board.island_shore[6]);

    game.state.kraken = 5;
    CHECK(forbidden_seas(game.board, game.state) == (game.board.island_shore[6] | (std::uint64_t{1} << 5)));
    CHECK(polyphemus_shore(game.board, game.state) == game.board.island_shore[6]);  // the Kraken is not a shore
}

// --- mandatory effects and purchase without effect (rules 1.0.4, docs/derniere-ile.md §6.3) ----------

namespace {

Game effects_game(std::array<Creature, 3> track) {
    auto game = start();
    game.state.phase = Phase::actions;
    game.state.turn_order.clear();
    game.state.action_order.clear();
    game.state.action_order.push_back({1, God::ares});
    game.state.action_cursor = 0;
    game.state.player(1).gold = 20;
    game.state.creature_track = track;
    game.state.creature_discard.clear();
    game.state.figurines.clear();
    return game;
}

IslandId first_island_of(const Game& game, PlayerId player) {
    for (const IslandId island : game.board.island_ids) {
        if (game.state.island_owner[island] == player) return island;
    }
    FAIL("le joueur n'a pas d'île");
    return 0;
}

ErrorCode buy(Game& game, std::uint8_t slot, const Effect& effect) {
    return game.apply(Action::make(BuyCreature{1, slot, effect}));
}

}  // namespace

TEST_CASE("purchase without effect: protocol JSON") {
    const Board board = load_map(5);
    const nlohmann::json data = {{"_", "BuyCreature"}, {"player", 1}, {"slot", 0}, {"effect", {{"_", "NoEffect"}}}};
    const auto action = action_from_json(board, data);
    REQUIRE(action.has_value());
    CHECK(*action == Action::make(BuyCreature{1, 0, Effect::make(NoEffect{})}));
    CHECK(action_to_json(board, *action) == data);
    const nlohmann::json chimera = {{"_", "BuyCreature"}, {"player", 1}, {"slot", 0},
                                    {"effect", {{"_", "ChimeraEffect"}, {"pick", "dryad"}, {"effect", {{"_", "NoEffect"}}}}}};
    REQUIRE(action_from_json(board, chimera).has_value());
    CHECK(action_to_json(board, action_from_json(board, chimera).value()) == chimera);
}

TEST_CASE("purchase without effect only if the effect is impossible (Dryad, Pegasus)") {
    auto game = effects_game({Creature::dryad, Creature::pegasus, Creature::none});
    for (PlayerId id = 1; id <= game.state.player_count; ++id) game.state.player(id).priests = 0;

    game.state.player(2).priests = 1;
    CHECK(buy(game, 0, Effect::make(NoEffect{})) == ErrorCode::effect_required);  // an opponent has a Priest
    {
        auto old = game;
        old.board.rules = kRules_1_0_3;
        old.state.player(2).priests = 0;
        CHECK(buy(old, 0, Effect::make(NoEffect{})) == ErrorCode::effect_mismatch);  // 1.0.3: no purchase without effect
    }
    game.state.player(2).priests = 0;
    REQUIRE(buy(game, 0, Effect::make(NoEffect{})) == ErrorCode::ok);
    CHECK(game.state.creature_track[0] == Creature::none);
    CHECK(game.state.creature_discard.contains(Creature::dryad));
    CHECK(game.find<CreatureEffect>() == std::nullopt);

    // Pegasus: the player has troops and a destination, the effect is mandatory
    game.state.troops[first_island_of(game, 1)] = UnitStack(1, 2);
    CHECK(buy(game, 1, Effect::make(NoEffect{})) == ErrorCode::effect_required);
}

TEST_CASE("Harpy on one's own troops, Giant on one's own buildings (1.0.4)") {
    auto game = effects_game({Creature::harpy, Creature::giant, Creature::none});
    game.state.troops = {};
    const IslandId mine = first_island_of(game, 1);
    game.state.troops[mine] = UnitStack(1, 2);
    {
        auto old = game;
        old.board.rules = kRules_1_0_3;
        CHECK(buy(old, 0, Effect::make(HarpyEffect{mine})) == ErrorCode::no_enemy_troop);
    }
    CHECK(buy(game, 0, Effect::make(NoEffect{})) == ErrorCode::effect_required);  // one targetable troop: their own
    REQUIRE(buy(game, 0, Effect::make(HarpyEffect{mine})) == ErrorCode::ok);
    CHECK(game.state.troops[mine] == UnitStack(1, 1));

    game.state.buildings = {};
    game.state.buildings[mine][0] = Building::temple;
    CHECK(buy(game, 1, Effect::make(NoEffect{})) == ErrorCode::effect_required);
    REQUIRE(buy(game, 1, Effect::make(GiantEffect{mine, 0})) == ErrorCode::ok);
    CHECK(game.state.buildings[mine][0] == Building::none);
}

TEST_CASE("Sphinx and Zephyr optional, Griffin always applicable (1.0.4)") {
    auto game = effects_game({Creature::sphinx, Creature::griffin, Creature::sylph});
    {
        auto old = game;
        old.board.rules = kRules_1_0_3;
        CHECK(buy(old, 0, Effect::make(SphinxEffect{})) == ErrorCode::nothing_sold);
    }
    const auto gold = game.state.player(1).gold;
    REQUIRE(buy(game, 0, Effect::make(SphinxEffect{})) == ErrorCode::ok);
    CHECK(game.state.player(1).gold == gold - game.find<CreatureBought>()->cost);
    CHECK(buy(game, 1, Effect::make(NoEffect{})) == ErrorCode::effect_required);
    CHECK(buy(game, 2, Effect::make(NoEffect{})) == ErrorCode::ok);  // the Zephyr too, through `NoEffect`
}

TEST_CASE("Chimera: no effect if the discard pile is empty, otherwise a choice of impossible card (1.0.4)") {
    auto game = effects_game({Creature::chimera, Creature::none, Creature::none});
    for (PlayerId id = 1; id <= game.state.player_count; ++id) game.state.player(id).priests = 0;
    game.state.creature_draw.clear();
    game.state.creature_draw.push_back(Creature::kraken);
    {
        auto empty = game;
        REQUIRE(buy(empty, 0, Effect::make(NoEffect{})) == ErrorCode::ok);  // empty discard pile
        CHECK(empty.state.creature_draw.size() == 2);                        // reshuffled with the draw pile
        CHECK(empty.state.creature_discard.empty());
    }
    game.state.creature_discard.push_back(Creature::dryad);
    game.state.creature_discard.push_back(Creature::fates);
    CHECK(buy(game, 0, Effect::make(NoEffect{})) == ErrorCode::effect_required);  // a card must be taken
    CHECK(buy(game, 0, Effect::make(ChimeraEffect{Creature::fates, BasicEffect::make(NoEffect{})})) ==
          ErrorCode::effect_required);  // the Fates are always applicable
    // the Dryad is impossible (nobody has a Priest): it can be chosen even though the Fates would be possible
    REQUIRE(buy(game, 0, Effect::make(ChimeraEffect{Creature::dryad, BasicEffect::make(NoEffect{})})) == ErrorCode::ok);
}

TEST_CASE("legal moves: purchase without effect is offered only when allowed") {
    auto game = effects_game({Creature::dryad, Creature::fates, Creature::none});
    for (PlayerId id = 1; id <= game.state.player_count; ++id) game.state.player(id).priests = 0;
    auto list = std::make_unique<ActionList>();
    legal_actions(game.board, game.state, *list);
    std::array<int, 3> nothing{};
    for (const Action& action : *list) {
        if (action.is<BuyCreature>() && action.get<BuyCreature>().effect.is<NoEffect>()) {
            ++nothing[action.get<BuyCreature>().slot];
        }
    }
    CHECK(nothing[0] == 1);  // Dryad without a target
    CHECK(nothing[1] == 0);  // Fates always applicable
}

TEST_CASE("figurines on the same island: announced cancellation (1.0.4), or both stay (variant)") {
    auto game = effects_game({Creature::minotaur, Creature::medusa, Creature::none});
    const IslandId island = first_island_of(game, 2);
    game.state.figurines.push_back(Figurine{Creature::chiron, 2, island});
    {
        auto old = game;
        old.board.rules = kRules_1_0_3;
        REQUIRE(buy(old, 0, Effect::make(FigurineEffect{Creature::minotaur, island})) == ErrorCode::ok);
        CHECK(old.state.figurines.empty());
        CHECK(old.find<FigurinesCancelled>() == std::nullopt);  // frozen traces: no new event
    }
    {
        auto now = game;
        REQUIRE(buy(now, 0, Effect::make(FigurineEffect{Creature::minotaur, island})) == ErrorCode::ok);
        CHECK(now.state.figurines.empty());
        CHECK(now.state.creature_discard.contains(Creature::chiron));
        CHECK(now.state.creature_discard.contains(Creature::minotaur));
        const auto cancelled = now.find<FigurinesCancelled>();
        REQUIRE(cancelled);
        CHECK(cancelled->player == 1);
        CHECK(cancelled->island == island);
        CHECK(cancelled->placed == Creature::minotaur);
        CHECK(cancelled->removed == Creature::chiron);
        CHECK(event_to_json(now.board, Event::make(*cancelled)) ==
              nlohmann::json{{"_", "FigurinesCancelled"}, {"player", 1}, {"island", island},
                             {"placed", "minotaur"}, {"removed", "chiron"}});
    }
    game.board.rules.figurines_coexist = true;
    REQUIRE(buy(game, 0, Effect::make(FigurineEffect{Creature::minotaur, island})) == ErrorCode::ok);
    CHECK(game.state.figurines.size() == 2);
    CHECK(game.find<FigurinesCancelled>() == std::nullopt);
    CHECK(rules_from_json({{"figurines_coexist", true}}).value().figurines_coexist);
    CHECK_FALSE(Rules{}.figurines_coexist);
}
