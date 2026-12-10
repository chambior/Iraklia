// Portage des tests de démarrage et d'offrandes de server/tests/test_engine.py.

#include "helpers.hpp"
#include "iraklia/cycle.hpp"

using namespace testing_helpers;

namespace {

Game start_two(std::uint64_t seed = 3) { return start(2, seed); }

std::vector<PlayerId> turn_order(const State& state) {
    return {state.turn_order.begin(), state.turn_order.end()};
}

}  // namespace

// --- démarrage -------------------------------------------------------------------------------

TEST_CASE("nouvelle partie") {
    const auto game = start();
    const State& state = game.state;
    CHECK(state.cycle == 1);
    CHECK(state.phase == Phase::offerings);
    CHECK(sorted(turn_order(state)) == std::vector<PlayerId>{1, 2, 3, 4, 5});
    for (PlayerId p = 1; p <= 5; ++p) CHECK(state.player(p).gold == 7);  // 5 PO + 2 PO de revenu
    CHECK(sorted(gods_of(state)) == sorted(std::vector<God>(kMainGods.begin(), kMainGods.end())));
    CHECK(std::ranges::count_if(state.creature_track, [](Creature c) { return c != Creature::none; }) == 1);
    CHECK(state.creature_draw.size() == 16);
}

TEST_CASE("la création d'une partie est déterministe") {
    const auto a = start(5, 42);
    const auto b = start(5, 42);
    CHECK(a.state == b.state);
    CHECK_FALSE(a.state == start(5, 43).state);
}

TEST_CASE("les îles de départ appartiennent à leurs joueurs") {
    const auto game = start();
    std::vector<PlayerId> owned;
    for (const IslandId id : game.board.island_ids) {
        if (game.state.island_owner[id] != 0) owned.push_back(game.state.island_owner[id]);
    }
    CHECK(sorted(owned) == std::vector<PlayerId>{1, 1, 2, 2, 3, 3, 4, 4, 5, 5});
    CHECK(std::ranges::count_if(game.state.troops, [](UnitStack s) { return !s.empty(); }) == 10);
}

TEST_CASE("le plateau a au moins deux joueurs") {
    Pcg32Rng rng(0);
    NullSink sink;
    auto board = make_board({{0, 0}}, {});
    board.players = 1;
    const auto created = new_game(board, rng, sink);
    REQUIRE_FALSE(created.has_value());
    CHECK(created.error() == ErrorCode::too_few_players);
}

// --- offrandes -------------------------------------------------------------------------------

TEST_CASE("seul le joueur dont c'est le tour peut miser") {
    auto game = start();
    const PlayerId wrong = game.state.turn_order[0] == 1 ? 2 : 1;
    CHECK(game.bid(wrong, gods_of(game.state)[0], 1) == ErrorCode::wrong_player);
}

TEST_CASE("règles des offrandes") {
    auto game = start();
    const PlayerId second = game.state.turn_order[1];
    const God god = gods_of(game.state)[0];
    CHECK(game.bid_next(god, 0) == ErrorCode::bid_too_small);
    CHECK(game.bid_next(god, 8) == ErrorCode::bid_unaffordable);  // plus que les 7 PO
    CHECK(game.bid_next(God::apollo, 3) == ErrorCode::apollo_is_free);
    REQUIRE(game.bid_next(god, 3) == ErrorCode::ok);
    CHECK(game.bid(second, god, 3) == ErrorCode::bid_not_raised);
    REQUIRE(game.bid(second, god, 4) == ErrorCode::ok);
    CHECK(game.state.bids[static_cast<std::size_t>(god)] == Bid{second, 4});
}

TEST_CASE("une offrande vaut 20 au plus, comme la piste physique") {
    auto game = start();
    const PlayerId first = game.state.turn_order[0];
    const God god = gods_of(game.state)[0];
    game.state.player(first).gold = 40;
    CHECK(game.bid(first, god, 21) == ErrorCode::bid_too_large);
    REQUIRE(game.bid(first, god, 20) == ErrorCode::ok);
    CHECK(game.state.bids[static_cast<std::size_t>(god)].amount == 20);
}

TEST_CASE("un dieu inconnu ou caché est refusé") {
    auto game = start();
    const auto visible = gods_of(game.state);
    game.state.gods_visible = {visible[0], visible[1]};
    const God hidden = visible[2];
    CHECK(game.bid_next(hidden, 1) == ErrorCode::god_unavailable);
}

TEST_CASE("le joueur délogé remise aussitôt sur un autre dieu") {
    auto game = start();
    const PlayerId a = game.state.turn_order[0], b = game.state.turn_order[1], c = game.state.turn_order[2];
    const God g1 = gods_of(game.state)[0], g2 = gods_of(game.state)[1];
    REQUIRE(game.bid(a, g1, 5) == ErrorCode::ok);
    REQUIRE(game.bid(b, g1, 6) == ErrorCode::ok);  // b déloge a
    const auto displaced = game.find<BidDisplaced>();
    REQUIRE(displaced.has_value());
    CHECK(displaced->player == a);
    CHECK(displaced->god == g1);
    CHECK(game.state.displaced == Displaced{a, g1, 5});
    CHECK(game.bid(c, g2, 1) == ErrorCode::wrong_player);  // c ne passe pas devant le joueur délogé
    CHECK(game.bid(a, g1, 9) == ErrorCode::must_bid_other_god);
    REQUIRE(game.bid(a, g2, 1) == ErrorCode::ok);
    CHECK(game.state.displaced.player == 0);
    CHECK(game.state.bid_cursor == 2);  // a ne consomme pas de tour
}

TEST_CASE("chaîne de délogements") {
    auto game = start();
    const PlayerId a = game.state.turn_order[0], b = game.state.turn_order[1], c = game.state.turn_order[2];
    const God g1 = gods_of(game.state)[0], g2 = gods_of(game.state)[1];
    REQUIRE(game.bid(a, g1, 5) == ErrorCode::ok);
    REQUIRE(game.bid(b, g1, 6) == ErrorCode::ok);  // b déloge a
    REQUIRE(game.bid(a, g2, 1) == ErrorCode::ok);  // a sur g2
    REQUIRE(game.bid(c, g2, 3) == ErrorCode::ok);  // c déloge a
    CHECK(game.find<BidDisplaced>()->player == a);
    REQUIRE(game.bid(a, g1, 7) == ErrorCode::ok);  // a revient sur g1 et déloge b
    CHECK(game.find<BidDisplaced>()->player == b);
    CHECK(game.state.displaced == Displaced{b, g1, 6});
}

TEST_CASE("Apollon est gratuit et partagé") {
    auto game = start();
    const auto order = turn_order(game.state);
    REQUIRE(game.bid_next(God::apollo) == ErrorCode::ok);
    REQUIRE(game.bid_next(God::apollo) == ErrorCode::ok);
    CHECK(turn_order(game.state) == order);
    CHECK(std::vector<PlayerId>(game.state.apollo_order.begin(), game.state.apollo_order.end()) ==
          std::vector<PlayerId>{order[0], order[1]});
    for (const Bid& bid : game.state.bids) CHECK(bid.player == 0);
}

TEST_CASE("le joueur délogé peut toujours se replier sur Apollon") {
    auto game = start();
    const PlayerId a = game.state.turn_order[0];
    const God g = gods_of(game.state)[0];
    REQUIRE(game.bid_next(g, 2) == ErrorCode::ok);
    REQUIRE(game.bid_next(g, 3) == ErrorCode::ok);
    REQUIRE(game.bid(a, God::apollo) == ErrorCode::ok);
    CHECK(game.state.displaced.player == 0);
    CHECK(game.state.apollo_order.size() == 1);
    CHECK(game.state.apollo_order[0] == a);
}

TEST_CASE("les Prêtres rendent une offrande payable et moins chère") {
    auto game = start();
    const PlayerId first = game.state.turn_order[0];
    game.state.player(first).gold = 7;
    game.state.player(first).priests = 2;
    const God god = gods_of(game.state)[0];
    REQUIRE(game.bid(first, god, 9) == ErrorCode::ok);  // 9 − 2 Prêtres = 7 = tout son or
    CHECK(game.state.bids[static_cast<std::size_t>(god)].amount == 9);

    State again = game.state;  // sans Prêtres, la même offrande est impayable
    again.bids = {};
    again.bid_cursor = 0;
    for (auto& p : again.players) p.priests = 0;
    game.state = again;
    CHECK(game.bid(first, god, 9) == ErrorCode::bid_unaffordable);
}

TEST_CASE("clôturer les offrandes paie et ordonne les actions") {
    auto game = start();
    const auto order = turn_order(game.state);
    const auto g = gods_of(game.state);
    const std::array<std::uint8_t, 3> amounts{2, 3, 4};
    for (std::size_t i = 0; i < 3; ++i) REQUIRE(game.bid(order[i], g[i], amounts[i]) == ErrorCode::ok);
    REQUIRE(game.bid(order[3], God::apollo) == ErrorCode::ok);
    CHECK(game.state.phase == Phase::offerings);
    REQUIRE(game.bid(order[4], God::apollo) == ErrorCode::ok);

    CHECK(game.state.phase == Phase::actions);
    const auto paid = game.find<OfferingsPaid>();
    REQUIRE(paid.has_value());
    REQUIRE(paid->payments.size() == 3);
    std::map<PlayerId, int> payments;
    for (const Payment& p : paid->payments) payments[p.player] = p.cost;
    CHECK(payments == std::map<PlayerId, int>{{order[0], 2}, {order[1], 3}, {order[2], 4}});
    const std::array<std::uint16_t, 5> expected{5, 4, 3, 7, 7};
    for (std::size_t i = 0; i < 5; ++i) CHECK(game.state.player(order[i]).gold == expected[i]);

    const std::vector<ActionSlot> slots(game.state.action_order.begin(), game.state.action_order.end());
    CHECK(slots == std::vector<ActionSlot>{{order[0], g[0]}, {order[1], g[1]}, {order[2], g[2]},
                                           {order[3], God::apollo}, {order[4], God::apollo}});
    CHECK(game.count<ActionsStarted>() == 1);
}

TEST_CASE("un dieu sans offrande est sauté") {
    auto game = start();
    all_bid_apollo(game);
    CHECK(game.state.phase == Phase::actions);
    REQUIRE(game.state.action_order.size() == 5);
    for (const ActionSlot& slot : game.state.action_order) CHECK(slot.god == God::apollo);
}

TEST_CASE("on ne mise plus hors de la phase d'offrandes") {
    auto game = start();
    all_bid_apollo(game);
    CHECK(game.bid(game.state.turn_order[0], God::apollo) == ErrorCode::not_offerings_phase);
}

TEST_CASE("une action refusée ne change rien à l'état") {
    auto game = start();
    const State before = game.state;
    CHECK(game.bid(game.state.turn_order[0], gods_of(game.state)[0], 99) != ErrorCode::ok);
    CHECK(game.bid_next(God::apollo, 3) != ErrorCode::ok);
    CHECK(game.state == before);
    CHECK(game.log.events.empty());
}

TEST_CASE("une partie terminée refuse toute action") {
    auto game = start();
    game.state.phase = Phase::finished;
    CHECK(game.bid(1, God::apollo) == ErrorCode::game_finished);
}

// --- deux joueurs (livret p. 6) --------------------------------------------------------------

TEST_CASE("à deux joueurs chacun a deux pions d'offrande") {
    const auto game = start_two();
    CHECK(sorted(turn_order(game.state)) == std::vector<PlayerId>{1, 1, 2, 2});
    CHECK(game.state.gods_visible.size() == 3);  // comme à 4 joueurs : un dieu face cachée
}

TEST_CASE("à deux joueurs toutes les offrandes doivent être payables et on peut se déloger soi-même") {
    auto game = start_two();
    for (auto& p : game.state.players) p.gold = 6;
    const PlayerId first = game.state.turn_order[game.state.bid_cursor];
    const auto g = gods_of(game.state);
    REQUIRE(game.bid_next(g[0], 4) == ErrorCode::ok);
    // un joueur ne peut pas promettre plus que ce qu'il possède au total
    while (game.state.turn_order[game.state.bid_cursor] != first) {
        REQUIRE(game.bid_next(God::apollo) == ErrorCode::ok);
    }
    CHECK(game.bid(first, g[1], 3) == ErrorCode::bid_unaffordable);  // 4 + 3 > 6
    REQUIRE(game.bid(first, g[0], 5) == ErrorCode::ok);              // surenchère sur son propre pion
    CHECK(game.find<BidDisplaced>()->player == first);
    CHECK(game.state.displaced.player == first);
}

TEST_CASE("à deux joueurs chaque joueur paie une seule fois") {
    auto game = start_two();
    const auto g = gods_of(game.state);
    std::map<PlayerId, int> gold;
    for (PlayerId p = 1; p <= 2; ++p) gold[p] = game.state.player(p).gold;
    REQUIRE(game.bid_next(g[0], 2) == ErrorCode::ok);
    REQUIRE(game.bid_next(g[1], 3) == ErrorCode::ok);
    while (game.state.phase == Phase::offerings) REQUIRE(game.bid_next(God::apollo) == ErrorCode::ok);
    CHECK(game.state.action_order.size() == 4);
    int spent = 0;
    for (PlayerId p = 1; p <= 2; ++p) spent += gold[p] - game.state.player(p).gold;
    CHECK(spent == 5);  // 2 + 3 PO, quels que soient les joueurs
}
