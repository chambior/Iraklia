// Portage des tests d'actions, d'Apollon, de fin de cycle et de victoire de test_engine.py.

#include "helpers.hpp"
#include "iraklia/queries.hpp"

using namespace testing_helpers;

namespace {

IslandId island_of(const Game& game, PlayerId player) {
    for (const IslandId id : game.board.island_ids) {
        if (game.state.island_owner[id] == player) return id;
    }
    FAIL("le joueur n'a pas d'île");
    return 0;
}

ErrorCode end_turn(Game& game, PlayerId player, IslandId island = 0) {
    return game.apply(Action::make(EndTurn{player, island}));
}

/// Le joueur dont c'est le tour d'actions termine son tour (île d'Apollon comprise).
ErrorCode end_current_turn(Game& game) {
    const ActionSlot slot = game.state.action_order[game.state.action_cursor];
    const bool first_apollo = slot.god == God::apollo && game.state.action_cursor == 0 &&
                              owned_island_count(game.board, game.state, slot.player) > 0;
    return end_turn(game, slot.player, first_apollo ? island_of(game, slot.player) : IslandId{0});
}

/// Fait jouer un cycle où tout le monde prend Apollon puis termine son tour.
void play_cycle(Game& game) {
    all_bid_apollo(game);
    const auto turns = game.state.action_order.size();
    for (std::size_t i = 0; i < turns; ++i) REQUIRE(end_current_turn(game) == ErrorCode::ok);
}

void add_metropolises(Game& game, PlayerId player, std::size_t count) {
    for (const IslandId id : game.board.island_ids) {
        if (count == 0) return;
        if (game.state.island_owner[id] != player) continue;
        game.state.buildings[id][0] = Building::metropolis;
        game.state.buildings[id][1] = Building::none;
        --count;
    }
}

std::vector<PlayerId> reversed(const SmallVec<ActionSlot, kMaxPlayers>& order) {
    std::vector<PlayerId> out;
    for (std::size_t i = order.size(); i-- > 0;) out.push_back(order[i].player);
    return out;
}

}  // namespace

// --- tour d'actions --------------------------------------------------------------------------

TEST_CASE("seul le joueur dont c'est le tour d'actions peut le terminer") {
    auto game = start();
    all_bid_apollo(game);
    const PlayerId current = game.state.action_order[0].player;
    const PlayerId other = current == 1 ? 2 : 1;
    CHECK(end_turn(game, other) == ErrorCode::wrong_player);
}

TEST_CASE("EndTurn n'existe qu'en phase d'actions et hors combat") {
    auto game = start();
    CHECK(end_turn(game, game.state.turn_order[0]) == ErrorCode::not_actions_phase);
    all_bid_apollo(game);
    const PlayerId current = game.state.action_order[0].player;
    game.state.battle.kind = BattleKind::sea;
    CHECK(end_turn(game, current) == ErrorCode::battle_in_progress);
}

TEST_CASE("un dieu autre qu'Apollon ne prend pas d'île à bénir") {
    auto game = start();
    const God god = gods_of(game.state)[0];
    const PlayerId first = game.state.turn_order[0];
    REQUIRE(game.bid(first, god, 1) == ErrorCode::ok);
    for (int i = 1; i < 5; ++i) REQUIRE(game.bid_next(God::apollo) == ErrorCode::ok);
    REQUIRE(game.state.action_order[0].god == god);
    CHECK(end_turn(game, first, island_of(game, first)) == ErrorCode::unexpected_apollo_island);
    CHECK(end_turn(game, first) == ErrorCode::ok);
    CHECK(game.state.action_cursor == 1);
    CHECK(game.find<TurnEnded>()->player == first);
    CHECK(game.count<ApolloIncome>() == 0);
}

// --- Apollon ---------------------------------------------------------------------------------

TEST_CASE("Apollon rapporte 1 PO avec plusieurs îles et bénit une île") {
    auto game = start();
    all_bid_apollo(game);
    const PlayerId first = game.state.action_order[0].player;
    const auto gold = game.state.player(first).gold;
    CHECK(end_turn(game, first) == ErrorCode::bad_apollo_island);  // il faut choisir une île
    IslandId foreign = 0;  // ... et une île à soi
    for (const IslandId id : game.board.island_ids) {
        if (game.state.island_owner[id] != 0 && game.state.island_owner[id] != first) foreign = id;
    }
    CHECK(end_turn(game, first, foreign) == ErrorCode::bad_apollo_island);
    CHECK(end_turn(game, first, 200) == ErrorCode::bad_apollo_island);  // hors limites
    const IslandId island = island_of(game, first);
    REQUIRE(end_turn(game, first, island) == ErrorCode::ok);
    CHECK(game.state.player(first).gold == gold + 1);
    CHECK(game.state.extra_prosperity[island] == 1);
    const auto income = game.find<ApolloIncome>();
    REQUIRE(income.has_value());
    CHECK(income->player == first);
    CHECK(income->amount == 1);
    CHECK(income->prosperity_island == island);
}

TEST_CASE("le deuxième joueur d'Apollon touche son revenu sans marqueur") {
    auto game = start();
    all_bid_apollo(game);
    const PlayerId first = game.state.action_order[0].player;
    const PlayerId second = game.state.action_order[1].player;
    REQUIRE(end_turn(game, first, island_of(game, first)) == ErrorCode::ok);
    CHECK(end_turn(game, second, island_of(game, second)) == ErrorCode::unexpected_apollo_island);
    const auto gold = game.state.player(second).gold;
    REQUIRE(end_turn(game, second) == ErrorCode::ok);
    CHECK(game.state.player(second).gold == gold + 1);
    int markers = 0;
    for (const auto n : game.state.extra_prosperity) markers += n;
    CHECK(markers == 1);
    CHECK(game.state.extra_prosperity[island_of(game, first)] == 1);
}

TEST_CASE("Apollon rapporte 4 PO avec une seule île") {
    auto game = start();
    all_bid_apollo(game);
    const PlayerId first = game.state.action_order[0].player;
    const IslandId keep = island_of(game, first);
    for (const IslandId id : game.board.island_ids) {
        if (game.state.island_owner[id] == first && id != keep) game.state.island_owner[id] = 0;
    }
    const auto gold = game.state.player(first).gold;
    REQUIRE(end_turn(game, first, keep) == ErrorCode::ok);
    CHECK(game.state.player(first).gold == gold + 4);
}

TEST_CASE("sans île, Apollon ne demande aucune île") {
    auto game = start();
    all_bid_apollo(game);
    const PlayerId first = game.state.action_order[0].player;
    for (const IslandId id : game.board.island_ids) {
        if (game.state.island_owner[id] == first) game.state.island_owner[id] = 0;
    }
    REQUIRE(end_turn(game, first) == ErrorCode::ok);
    CHECK(game.find<ApolloIncome>()->amount == 1);
    CHECK(game.find<ApolloIncome>()->prosperity_island == 0);
}

// --- fin de cycle ----------------------------------------------------------------------------

TEST_CASE("le cycle suivant commence par le dernier joueur à avoir joué") {
    auto game = start();
    all_bid_apollo(game);
    const auto expected = reversed(game.state.action_order);
    const auto turns = game.state.action_order.size();
    for (std::size_t i = 0; i < turns; ++i) REQUIRE(end_current_turn(game) == ErrorCode::ok);
    CHECK(game.state.cycle == 2);
    CHECK(game.state.phase == Phase::offerings);
    CHECK(std::vector<PlayerId>(game.state.turn_order.begin(), game.state.turn_order.end()) == expected);
    CHECK(game.state.apollo_order.empty());
    CHECK(game.state.action_order.empty());
    for (const Bid& bid : game.state.bids) CHECK(bid.player == 0);
    CHECK(std::ranges::count_if(game.state.creature_track, [](Creature c) { return c != Creature::none; }) == 2);
    CHECK(game.count<CycleStarted>() == 1);
}

TEST_CASE("l'or s'accumule d'un cycle à l'autre") {
    auto game = start();
    int before = 0;
    for (PlayerId p = 1; p <= 5; ++p) before += game.state.player(p).gold;
    play_cycle(game);
    int after = 0;
    for (PlayerId p = 1; p <= 5; ++p) after += game.state.player(p).gold;
    // Apollon (+1 PO, une île au moins) puis le revenu du cycle 2 (2 PO, +1 pour l'île bénie)
    CHECK(after - before == 5 * 1 + 5 * 2 + 1);
}

TEST_CASE("les cycles s'enchaînent et la piste grandit") {
    auto game = start();
    for (int cycle = 1; cycle <= 4; ++cycle) {
        CHECK(game.state.cycle == cycle);
        play_cycle(game);
    }
    CHECK(game.state.cycle == 5);
    for (const Creature c : game.state.creature_track) CHECK(c != Creature::none);
}

// --- victoire --------------------------------------------------------------------------------

TEST_CASE("la partie continue avec une seule Métropole") {
    auto game = start();
    add_metropolises(game, 1, 1);
    CHECK(metropolis_count(game.board, game.state, 1) == 1);
    play_cycle(game);
    CHECK(game.state.phase == Phase::offerings);
}

TEST_CASE("deux Métropoles font gagner à la fin du cycle, jamais avant") {
    auto game = start();
    add_metropolises(game, 3, 2);
    all_bid_apollo(game);
    const auto turns = game.state.action_order.size();
    for (std::size_t i = 0; i < turns; ++i) {
        REQUIRE(end_current_turn(game) == ErrorCode::ok);
        if (i + 1 < turns) CHECK(game.state.phase == Phase::actions);  // pas de victoire en milieu de cycle
    }
    CHECK(game.state.phase == Phase::finished);
    CHECK(game.state.winners == 0b00100);
    REQUIRE(game.find<GameWon>().has_value());
    CHECK(game.find<GameWon>()->winners == SmallVec<PlayerId, kMaxPlayers>{3});
    CHECK(game.bid(1, God::apollo) == ErrorCode::game_finished);
    CHECK(end_turn(game, 1) == ErrorCode::game_finished);
}

TEST_CASE("le plus riche gagne quand plusieurs joueurs ont deux Métropoles") {
    auto game = start();
    add_metropolises(game, 2, 2);
    add_metropolises(game, 4, 2);
    game.state.player(4).gold = 50;
    play_cycle(game);
    CHECK(game.state.phase == Phase::finished);
    CHECK(game.state.winners == 0b01000);
}

TEST_CASE("en cas d'égalité de fortune, tous les finalistes gagnent") {
    auto game = start(4, 5);
    add_metropolises(game, 1, 2);
    add_metropolises(game, 2, 2);
    all_bid_apollo(game);
    for (auto& p : game.state.players) p.gold = 9;
    const auto turns = game.state.action_order.size();
    // neutralise les revenus d'Apollon : on retire les îles qui rapporteraient quelque chose
    for (std::size_t i = 0; i < turns; ++i) {
        const ActionSlot slot = game.state.action_order[game.state.action_cursor];
        const auto saved = game.state.player(slot.player).gold;
        REQUIRE(end_current_turn(game) == ErrorCode::ok);
        game.state.player(slot.player).gold = saved;
    }
    CHECK(game.state.phase == Phase::finished);
    CHECK(game.state.winners == 0b0011);
    CHECK(game.find<GameWon>()->winners == SmallVec<PlayerId, kMaxPlayers>{1, 2});
}

// --- deux joueurs ----------------------------------------------------------------------------

TEST_CASE("à deux joueurs, trois Métropoles font gagner, deux ne suffisent pas") {
    auto two = start(2, 3);
    add_metropolises(two, 1, 2);
    play_cycle(two);
    CHECK(two.state.phase == Phase::offerings);

    auto three = start(2, 3);
    add_metropolises(three, 1, 2);
    IslandId neutral = 0;
    for (const IslandId id : three.board.island_ids) {
        if (three.state.island_owner[id] == 0) neutral = id;
    }
    three.state.island_owner[neutral] = 1;
    three.state.buildings[neutral][0] = Building::metropolis;
    CHECK(metropolis_count(three.board, three.state, 1) == 3);
    three.state.phase = Phase::actions;
    three.state.action_order = {{1, God::apollo}};
    three.state.action_cursor = 0;
    REQUIRE(end_turn(three, 1, island_of(three, 1)) == ErrorCode::ok);
    CHECK(three.state.phase == Phase::finished);
    CHECK(three.count<GameWon>() == 1);
}

TEST_CASE("à deux joueurs, deux pions d'Apollon donnent deux revenus mais un seul marqueur") {
    auto game = start(2, 3);
    const IslandId island = island_of(game, 1);
    game.state.phase = Phase::actions;
    game.state.action_order = {{1, God::apollo}, {1, God::apollo}};
    game.state.apollo_order = {1, 1};
    game.state.action_cursor = 0;
    REQUIRE(end_turn(game, 1, island) == ErrorCode::ok);
    CHECK(game.state.extra_prosperity[island] == 1);
    CHECK(end_turn(game, 1, island) == ErrorCode::unexpected_apollo_island);  // pas de 2e marqueur
    const auto before = game.state.player(1).gold;
    REQUIRE(end_turn(game, 1) == ErrorCode::ok);
    CHECK(game.find<ApolloIncome>()->player == 1);
    CHECK(game.state.extra_prosperity[island] == 1);
    CHECK(game.state.cycle == 2);
    CHECK(game.state.player(1).gold > before);  // revenu d'Apollon + revenu du cycle
}

// --- décodage et rechargement ---------------------------------------------------------------

TEST_CASE("décodage de EndTurn") {
    const Board board = load_map(2);
    CHECK(action_from_json(board, {{"_", "EndTurn"}, {"player", 3}, {"apollo_island", 7}}).value() ==
          Action::make(EndTurn{3, 7}));
    CHECK(action_from_json(board, {{"_", "EndTurn"}, {"player", 3}, {"apollo_island", nullptr}}).value() ==
          Action::make(EndTurn{3, 0}));
    CHECK(action_from_json(board, {{"_", "EndTurn"}, {"player", 3}}).value() == Action::make(EndTurn{3, 0}));
}

TEST_CASE("state_from_snapshot refuse ce qu'il ne sait pas représenter") {
    const auto game = start();
    const auto good = snapshot(game.board, game.state);
    REQUIRE(state_from_snapshot(game.board, good).has_value());
    CHECK(*state_from_snapshot(game.board, good) == game.state);

    auto bad = good;
    bad["battle"] = "combat";
    CHECK_FALSE(state_from_snapshot(game.board, bad).has_value());
    // figurines et Kraken sont rechargés, et ce qui est invalide refusé
    auto with_figurines = good;
    with_figurines["figurines"] = nlohmann::json::array({nlohmann::json::array({"medusa", 1, 1}),
                                                         nlohmann::json::array({"polyphemus", 2, 3})});
    const auto figurines = state_from_snapshot(game.board, with_figurines);
    REQUIRE(figurines.has_value());
    CHECK(figurines->figurines.size() == 2);
    CHECK(figurines->figurines[1] == Figurine{Creature::polyphemus, 2, 3});
    CHECK(snapshot(game.board, *figurines)["figurines"] == with_figurines["figurines"]);
    bad = good;
    bad["figurines"] = nlohmann::json::array({nlohmann::json::array({"dragon", 1, 1})});
    CHECK_FALSE(state_from_snapshot(game.board, bad).has_value());
    bad["figurines"] = nlohmann::json::array(
        {nlohmann::json::array({"medusa", 1, 1}), nlohmann::json::array({"chiron", 1, 2}),
         nlohmann::json::array({"minotaur", 1, 3}), nlohmann::json::array({"polyphemus", 1, 4}),
         nlohmann::json::array({"polyphemus", 1, 5})});  // une de trop
    CHECK_FALSE(state_from_snapshot(game.board, bad).has_value());
    const Hex sea = game.board.sea[5];
    auto with_kraken = good;
    with_kraken["kraken"] = nlohmann::json::array({sea.x, sea.y});
    const auto kraken = state_from_snapshot(game.board, with_kraken);
    REQUIRE(kraken.has_value());
    CHECK(kraken->kraken == 5);
    CHECK(snapshot(game.board, *kraken)["kraken"] == with_kraken["kraken"]);
    bad = good;
    bad["kraken"] = nlohmann::json::array({-9, -9});  // pas une case de mer
    CHECK_FALSE(state_from_snapshot(game.board, bad).has_value());
    bad = good;
    bad["phase"] = "limbes";
    CHECK_FALSE(state_from_snapshot(game.board, bad).has_value());
    bad = good;
    bad["players"].push_back({0, 0, 0});  // un joueur de trop pour cette carte
    CHECK_FALSE(state_from_snapshot(game.board, bad).has_value());
    bad = good;
    bad["gods_visible"][0] = "hermes";
    CHECK_FALSE(state_from_snapshot(game.board, bad).has_value());
    bad = good;
    bad["creature_draw"][0] = "licorne";
    CHECK_FALSE(state_from_snapshot(game.board, bad).has_value());
    bad = good;
    bad["island_owner"][0][0] = 99;
    CHECK_FALSE(state_from_snapshot(game.board, bad).has_value());
    bad = good;
    bad["buildings"][0][1] = nlohmann::json::array({"tour", nullptr, nullptr});
    CHECK_FALSE(state_from_snapshot(game.board, bad).has_value());
    bad = good;
    bad["buildings"][0][1] = nlohmann::json::array({"dome"});  // mauvais nombre d'emplacements
    CHECK_FALSE(state_from_snapshot(game.board, bad).has_value());
    bad = good;
    bad.erase("cycle");
    CHECK_FALSE(state_from_snapshot(game.board, bad).has_value());
}
