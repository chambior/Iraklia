// Règles d'une partie (Board::rules) : JSON, variantes et corrections de règles (docs/rules.md §8).

#include "helpers.hpp"

#include <memory>

#include "iraklia/legal.hpp"
#include "iraklia/queries.hpp"

using namespace testing_helpers;
using nlohmann::json;

TEST_CASE("règles : JSON, versions et refus") {
    const Rules official{};
    CHECK(official.bid_cap == 0);  // règle officielle : pas de plafond
    CHECK(rules_from_json(json::object()).value() == official);
    CHECK(rules_from_json(rules_to_json(official)).value() == official);
    CHECK(rules_to_json(official)["version"] == kRulesVersion);
    CHECK(rules_from_json({{"version", "1.0.0"}}).value() == kRules_1_0_0);
    CHECK(rules_from_json({{"version", "1.0.2"}}).value() == kRules_1_0_2);
    CHECK(rules_from_json(rules_to_json(kRules_1_0_2)).value() == kRules_1_0_2);
    CHECK(rules_from_json({{"version", "1.0.3"}}).value() == kRules_1_0_3);
    CHECK(rules_from_json({{"version", "1.0.4"}}).value() == kRules_1_0_4);
    CHECK(rules_from_json({{"version", "1.0.8"}}).value() == kRules_1_0_8);
    CHECK(official.shuffle_starts);
    CHECK_FALSE(kRules_1_0_8.shuffle_starts);
    CHECK(kRules_1_0_8.refill_cheapest_first);
    CHECK_FALSE(kRules_1_0_4.shuffle_starts);
    CHECK_FALSE(kRules_1_0_0.shuffle_starts);
    CHECK(official.refill_cheapest_first);
    CHECK_FALSE(kRules_1_0_4.refill_cheapest_first);
    CHECK_FALSE(kRules_1_0_3.refill_cheapest_first);
    CHECK_FALSE(kRules_1_0_0.refill_cheapest_first);
    CHECK(rules_from_json(rules_to_json(kRules_1_0_4)).value() == kRules_1_0_4);
    CHECK(official.temple_once_per_cycle);
    CHECK_FALSE(kRules_1_0_3.temple_once_per_cycle);
    CHECK(official.last_island_proof);
    CHECK_FALSE(kRules_1_0_3.last_island_proof);
    CHECK_FALSE(kRules_1_0_0.last_island_proof);
    CHECK(rules_from_json({{"last_island_proof", false}}).value().last_island_proof == false);

    const Rules variant = rules_from_json({{"bid_cap", 25}, {"chimera_reshuffle", false}, {"fleet_pickup", false}}).value();
    CHECK(variant.bid_cap == 25);
    CHECK_FALSE(variant.chimera_reshuffle);
    CHECK_FALSE(variant.fleet_pickup);
    CHECK(variant.priests == 0);  // 1.0.9 : Prêtres et Philosophes sans limite par défaut
    CHECK(variant.philosophers == 0);
    CHECK(kRules_1_0_8.priests == 18);
    CHECK(kRules_1_0_8.philosophers == 17);
    CHECK(kRules_1_0_4.priests == 18);

    CHECK_FALSE(rules_from_json(json::array()).has_value());
    CHECK_FALSE(rules_from_json({{"dragons", true}}).has_value());
    CHECK_FALSE(rules_from_json({{"bid_cap", 300}}).has_value());
    CHECK_FALSE(rules_from_json({{"bid_cap", -1}}).has_value());
    CHECK_FALSE(rules_from_json({{"bid_cap", "20"}}).has_value());
    CHECK_FALSE(rules_from_json({{"fleet_pickup", 1}}).has_value());
    CHECK_FALSE(rules_from_json({{"version", "0.9"}}).has_value());
}

TEST_CASE("offrandes : sans plafond par défaut, plafond en variante") {
    auto game = start();
    const PlayerId first = game.state.turn_order[0];
    const God god = gods_of(game.state)[0];
    game.state.player(first).gold = 40;

    game.board.rules.bid_cap = 20;  // ancienne piste : cases 1 à 10 et « +10 »
    CHECK(game.bid(first, god, 21) == ErrorCode::bid_too_large);
    game.board.rules.bid_cap = 0;
    REQUIRE(game.bid(first, god, 35) == ErrorCode::ok);
    CHECK(game.state.bids[static_cast<std::size_t>(god)].amount == 35);

    // une offrande au-delà d'un octet est refusée au décodage, pas tronquée (300 n'est pas 44)
    CHECK_FALSE(action_from_json(game.board, {{"_", "PlaceBid"}, {"player", 1}, {"god", "ares"}, {"amount", 300}})
                    .has_value());
}

TEST_CASE("variante sans ramassage de navires") {
    Line line(God::poseidon);
    line.state.fleets[0] = UnitStack(1, 1);
    line.state.fleets[1] = UnitStack(1, 1);
    const auto pick_up = Action::make(MoveFleets{1, 0, 1, {{1, 1, 0}, {2, 0, 0}}});
    line.board.rules.fleet_pickup = false;
    CHECK(line.apply(pick_up) == ErrorCode::pickup_disabled);
    CHECK(line.apply(Action::make(MoveFleets{1, 0, 1, {{1, 0, 0}, {2, 0, 0}}})) == ErrorCode::ok);  // laisser reste permis
    CHECK(line.state.fleets[2] == UnitStack(1, 1));
}

TEST_CASE("variante sans remélange par la Chimère : carte copiée et Chimère vont à la défausse") {
    auto game = start();
    game.board.rules.chimera_reshuffle = false;
    game.state.phase = Phase::actions;
    game.state.action_order.clear();
    game.state.action_order.push_back({1, God::ares});
    game.state.action_cursor = 0;
    game.state.player(1).gold = 50;
    game.state.creature_track = {Creature::chimera, Creature::none, Creature::none};
    game.state.creature_draw = {Creature::satyr};
    game.state.creature_discard = {Creature::dryad, Creature::fates, Creature::griffin};

    REQUIRE(game.apply(Action::make(BuyCreature{1, 0, Effect::make(ChimeraEffect{Creature::fates, BasicEffect::make(FatesEffect{})})})) ==
            ErrorCode::ok);
    CHECK(game.state.creature_draw.size() == 1);  // la pioche n'est pas touchée
    CHECK(game.state.creature_draw[0] == Creature::satyr);
    CHECK(game.state.creature_discard.size() == 4);
    for (const Creature card : {Creature::dryad, Creature::griffin, Creature::fates, Creature::chimera}) {
        CHECK(game.state.creature_discard.contains(card));
    }
}

TEST_CASE("variante du Zéphyr en un seul déplacement : jusqu'à 10 cases, chemin vérifié") {
    // mer en ligne de 12 cases (indices 0 à 11), île 1 voisine de la case 0
    const auto setup = [] {
        Line line(God::ares);
        std::vector<Cell> sea;
        for (int x = 0; x < 12; ++x) sea.push_back({x, 0});
        line.board = make_board(sea, {{1, {{0, 1}}}});
        line.board.rules.zephyr_jump = true;
        line.state.creature_track = {Creature::sylph, Creature::none, Creature::none};
        line.state.kraken = kNoSea;
        line.state.fleets[0] = UnitStack(1, 3);
        return line;
    };
    const auto jump = [](Line& line, std::initializer_list<SylphMove> moves) {
        SylphEffect effect;
        for (const SylphMove& move : moves) effect.moves.push_back(move);
        return line.apply(Action::make(BuyCreature{1, 0, Effect::make(effect)}));
    };

    auto line = setup();
    REQUIRE(jump(line, {{0, 10, 2}}) == ErrorCode::ok);  // tout ou partie de la flotte, d'un coup
    CHECK(line.state.fleets[0] == UnitStack(1, 1));
    CHECK(line.state.fleets[10] == UnitStack(1, 2));
    REQUIRE(line.find<FleetsMoved>());
    CHECK(line.find<FleetsMoved>()->path.size() == 10);  // le chemin parcouru, pour l'affichage

    line = setup();
    CHECK(jump(line, {{0, 11, 1}}) == ErrorCode::out_of_reach);         // 11 cases
    CHECK(jump(line, {{0, 1, 1}, {1, 2, 1}}) == ErrorCode::bad_step_count);  // un seul déplacement
    CHECK(jump(line, {{0, 2, 4}}) == ErrorCode::not_enough_units);
    line.state.kraken = 2;
    CHECK(jump(line, {{0, 3, 1}}) == ErrorCode::out_of_reach);  // le Kraken barre la route
    line.state.kraken = kNoSea;
    line.state.fleets[4] = UnitStack(2, 1);
    CHECK(jump(line, {{0, 6, 1}}) == ErrorCode::out_of_reach);  // pas de passage à travers une flotte adverse
    REQUIRE(jump(line, {{0, 4, 3}}) == ErrorCode::ok);          // mais on peut l'attaquer
    REQUIRE(line.find<BattleStarted>());
    CHECK(line.find<BattleStarted>()->attackers == 3);
    CHECK(line.state.fleets[0].empty());

    // coups légaux : un seul déplacement par effet, vers chaque case atteignable
    line = setup();
    auto list = std::make_unique<ActionList>();  // grande : pas sur la pile
    legal_actions(line.board, line.state, *list);
    std::size_t jumps = 0;
    std::size_t nothing = 0;
    for (const Action& action : *list) {
        if (!action.is<BuyCreature>()) continue;
        const auto& effect = action.get<BuyCreature>().effect;
        if (effect.is<NoEffect>()) {  // le Zéphyr est facultatif (1.0.4)
            ++nothing;
            continue;
        }
        REQUIRE(effect.is<SylphEffect>());
        CHECK(effect.get<SylphEffect>().moves.size() == 1);
        ++jumps;
    }
    CHECK(jumps == 10 * 3);  // cases 1 à 10, avec 1, 2 ou 3 navires
    CHECK(nothing == 1);
}

TEST_CASE("le rivage d'un Polyphème ne se traverse pas (anciennes règles : sans s'y arrêter)") {
    // mer en ligne de 12 cases ; l'île 2, en (6,1), borde la ligne vers son milieu
    const auto setup = [](God god, bool blocks) {
        Line line(god);
        std::vector<Cell> sea;
        for (int x = 0; x < 12; ++x) sea.push_back({x, 0});
        line.board = make_board(sea, {{1, {{0, 1}}}, {2, {{6, 1}}}});
        line.board.rules.zephyr_jump = true;
        line.board.rules.polyphemus_blocks_passage = blocks;
        line.state.creature_track = {Creature::sylph, Creature::none, Creature::none};
        line.state.kraken = kNoSea;
        line.state.figurines = {Figurine{Creature::polyphemus, 2, 2}};
        return line;
    };
    const auto zephyr = [](Line& line, SeaIndex from, SeaIndex to) {
        SylphEffect effect;
        effect.moves.push_back(SylphMove{from, to, 1});
        return line.apply(Action::make(BuyCreature{1, 0, Effect::make(effect)}));
    };
    const auto poseidon = [](Line& line) {  // 3 cases vers l'est depuis la case 4
        return line.apply(Action::make(MoveFleets{1, 4, 1, {{5, 0, 0}, {6, 0, 0}, {7, 0, 0}}}));
    };

    for (const bool blocks : {true, false}) {
        auto line = setup(God::ares, blocks);
        REQUIRE(line.board.island_shore[2] != 0);
        line.state.fleets[0] = UnitStack(1, 1);
        CHECK((zephyr(line, 0, 10) == ErrorCode::ok) == !blocks);

        line = setup(God::poseidon, blocks);
        line.state.fleets[4] = UnitStack(1, 1);
        CHECK((poseidon(line) == ErrorCode::ok) == !blocks);
    }
}

TEST_CASE("à 2 joueurs, une figurine d'île reste jusqu'au premier tour de son propriétaire au cycle suivant") {
    // Ordre d'un cycle à 2 joueurs : le joueur 1 joue deux fois (Poséidon, puis Apollon).
    const auto play = [](bool corrected) {
        Line line(God::poseidon);
        line.board.rules.figurines_until_first_turn = corrected;
        line.state.action_order = {};
        line.state.action_order.push_back({1, God::poseidon});
        line.state.action_order.push_back({2, God::ares});
        line.state.action_order.push_back({1, God::zeus});
        line.state.figurines = {Figurine{Creature::minotaur, 1, 1}};
        REQUIRE(line.apply(Action::make(EndTurn{1})) == ErrorCode::ok);
        REQUIRE(line.apply(Action::make(EndTurn{2})) == ErrorCode::ok);  // le joueur 1 rejoue
        return line.state.figurines.size();
    };
    CHECK(play(true) == 1);   // son second tour du cycle ne la retire pas
    CHECK(play(false) == 0);  // règles 1.0.2 et avant : retirée à chaque tour du propriétaire
}

// --- Temples : une réduction par Temple et par cycle (1.0.4) --------------------------------------

namespace {

/// Ligne où le joueur 1 joue Arès, avec un Temple sur l'île 1 et les Moires en case 1 de la piste (4 PO).
Line temple_line(const Rules& rules) {
    Line line(God::ares);
    line.board.rules = rules;
    line.state.buildings[1][0] = Building::temple;
    line.state.creature_track = {Creature::fates, Creature::fates, Creature::none};
    return line;
}

ErrorCode buy_fates(Line& line, std::uint8_t slot = 0) {
    return line.apply(Action::make(BuyCreature{1, slot, Effect::make(FatesEffect{})}));
}

}  // namespace

TEST_CASE("Temple : une réduction par cycle, même sur un second tour du joueur") {
    auto line = temple_line(Rules{});
    CHECK(creature_cost(line.board, line.state, 1, 0) == 3);
    REQUIRE(buy_fates(line) == ErrorCode::ok);
    CHECK(line.find<CreatureBought>()->cost == 3);
    CHECK(line.state.player(1).temples_used == 1);
    CHECK(line.state.turn.temple_discount_used == 0);
    CHECK(creature_cost(line.board, line.state, 1, 1) == 3);  // la réduction a servi

    line.state.turn = {};  // second dieu du même joueur dans le cycle (à 2 joueurs)
    CHECK(creature_cost(line.board, line.state, 1, 1) == 3);
    CHECK(snapshot(line.board, line.state).at("temples_used") == json::array({1, 0}));
    CHECK(state_from_snapshot(line.board, snapshot(line.board, line.state)).value() == line.state);

    // Vue : le compte de chaque joueur (public), et celui du joueur qui agit dans turn.
    const json view = state_view(line.board, line.state, 2);
    CHECK(view.at("players").at(0).at("temples_used") == 1);
    CHECK(view.at("players").at(1).at("temples_used") == 0);
    CHECK(view.at("turn").at("temple_discount_used") == 1);
}

TEST_CASE("Temple : avant la 1.0.4, une réduction par tour d'action") {
    auto line = temple_line(kRules_1_0_3);
    REQUIRE(buy_fates(line) == ErrorCode::ok);
    CHECK(line.state.turn.temple_discount_used == 1);
    CHECK(line.state.player(1).temples_used == 0);
    CHECK_FALSE(snapshot(line.board, line.state).contains("temples_used"));  // traces figées inchangées
    CHECK(creature_cost(line.board, line.state, 1, 1) == 3);
    line.state.turn = {};  // tour suivant : le Temple resert
    CHECK(creature_cost(line.board, line.state, 1, 1) == 2);
}

TEST_CASE("Temple capturé : il se recharge pour son nouveau propriétaire") {
    auto line = temple_line(Rules{});
    line.state.buildings[2][0] = Building::temple;  // Temple de l'adversaire (île 2), déjà utilisé par lui
    line.state.player(2).temples_used = 1;
    REQUIRE(buy_fates(line) == ErrorCode::ok);
    CHECK(creature_cost(line.board, line.state, 1, 1) == 3);
    line.state.island_owner[2] = 1;  // conquête
    CHECK(creature_cost(line.board, line.state, 1, 1) == 2);
}

TEST_CASE("Temple changé en Métropole : il ne se recharge pas") {
    auto line = temple_line(Rules{});
    REQUIRE(buy_fates(line) == ErrorCode::ok);
    line.state.buildings[1][0] = Building::metropolis;  // la Métropole compte comme un Temple, déjà utilisé
    CHECK(creature_cost(line.board, line.state, 1, 1) == 3);
}
TEST_CASE("1.0.9 : les départs de la carte sont tirés au sort entre les sièges") {
    for (const int players : {2, 3, 4, 5}) {
        Board fixed = load_map(players);
        Board drawn = fixed;
        drawn.rules.shuffle_starts = true;
        const auto starts = [&](const State& st, PlayerId p) {  // îles et flottes de départ du joueur p
            std::vector<int> out;
            for (const IslandId id : fixed.island_ids) if (st.island_owner[id] == p) out.push_back(id);
            for (std::size_t c = 0; c < fixed.sea.size(); ++c) if (st.fleets[c].owner() == p) out.push_back(100 + static_cast<int>(c));
            return out;
        };
        NullSink sink;
        Pcg32Rng r0(1);
        const State base = *new_game(fixed, r0, sink);
        bool moved = false;
        for (std::uint64_t seed = 1; seed <= 20; ++seed) {
            Pcg32Rng rng(seed);
            const State st = *new_game(drawn, rng, sink);
            // chaque siège reçoit exactement le départ d'un siège de la carte, et tous sont pris
            std::vector<std::vector<int>> got, want;
            for (PlayerId p = 1; p <= players; ++p) { got.push_back(starts(st, p)); want.push_back(starts(base, p)); }
            for (const auto& g : got) CHECK(std::ranges::find(want, g) != want.end());
            std::ranges::sort(got);
            std::ranges::sort(want);
            CHECK(got == want);
            if (starts(st, 1) != starts(base, 1)) moved = true;
        }
        CHECK(moved);  // en 20 parties, le siège 1 change au moins une fois de départ
    }
}
