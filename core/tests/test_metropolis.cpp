// Métropole par conquête : prendre une île qui réunit les 4 types de bâtiments arme
// `State::pending_metropolis` ; le joueur doit alors fonder sa Métropole (`FoundMetropolis`), au
// choix de l'île et des bâtiments retirés, avant toute autre action.

#include "helpers.hpp"
#include "iraklia/legal.hpp"
#include "iraklia/queries.hpp"

using namespace testing_helpers;
using nlohmann::json;

namespace {

/// Plateau en ligne : mer (0,0)..(8,0) (indices 0 à 8) ; île 1 (2 cases, voisine des mers 0 et 1),
/// île 2 (2 cases, mers 2 à 4), île 3 (1 case, mers 5 et 6), île 4 (1 case, mers 7 et 8).
/// Le joueur 1 (dieu `god`) a un Port et une Forteresse sur l'île 1, 3 troupes et des flottes qui
/// relient l'île 1 à l'île 2. Le joueur 2 a l'île 2 (Temple, Université), l'île 3 et l'île 4.
struct Conquest {
    Board board = make_board({{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}, {7, 0}, {8, 0}},
                             {{1, {{0, 1}, {1, 1}}}, {2, {{3, 1}, {4, 1}}}, {3, {{6, 1}}}, {4, {{8, 1}}}});
    State state;
    Pcg32Rng default_rng{1};
    Rng* rng = &default_rng;
    EventLog log;

    explicit Conquest(God god) {
        state.player_count = 2;
        state.phase = Phase::actions;
        state.action_order.push_back({1, god});
        state.action_order.push_back({2, God::apollo});
        state.players[0].gold = 10;
        state.island_owner[1] = 1;
        state.island_owner[2] = 2;
        state.island_owner[3] = 2;
        state.island_owner[4] = 2;
        state.buildings[1][0] = Building::port;
        state.buildings[1][1] = Building::fortress;
        state.buildings[2][0] = Building::temple;
        state.buildings[2][1] = Building::university;
        state.troops[1] = UnitStack(1, 3);
        state.fleets[1] = UnitStack(1, 1);
        state.fleets[2] = UnitStack(1, 1);  // voisine de l'île 2
    }
    ErrorCode apply(const Action& action) {
        log.events.clear();
        return iraklia::apply(board, state, action, *rng, log);
    }
    template <class P>
    [[nodiscard]] std::optional<P> find() const {
        for (const Event& e : log.events) {
            if (e.is<P>()) return e.get<P>();
        }
        return std::nullopt;
    }
    /// Une action refusée ne change rien : ni l'état, ni les événements.
    void refused(const Action& action, ErrorCode expected) {
        const State before = state;
        CHECK(apply(action) == expected);
        CHECK(state == before);
        CHECK(log.events.empty());
    }
};

Action found(PlayerId player, IslandId island, SmallVec<SlotRef, 4> remove = {}) {
    return Action::make(FoundMetropolis{player, island, remove});
}

/// Les coups légaux du joueur qui doit décider.
std::vector<Action> legal(const Conquest& c) {
    auto list = std::make_unique<ActionList>();
    legal_actions(c.board, c.state, *list);
    return {list->begin(), list->end()};
}

}  // namespace

TEST_CASE("débarquer sur une île qui complète les 4 types : Métropole à fonder, au choix du joueur") {
    Conquest c(God::ares);
    REQUIRE(c.apply(Action::make(MoveTroops{1, 1, 2, 1})) == ErrorCode::ok);
    CHECK(c.find<IslandCaptured>().has_value());
    CHECK(c.state.island_owner[2] == 1);
    CHECK(c.state.pending_metropolis == 1);
    CHECK_FALSE(c.find<MetropolisCreated>().has_value());  // rien n'est choisi à la place du joueur
    CHECK(current_player(c.state) == 1);

    // tant qu'elle n'est pas fondée, aucune autre action n'est acceptée, et rien ne change
    c.refused(Action::make(EndTurn{1, 0}), ErrorCode::metropolis_pending);
    c.refused(Action::make(RecruitTroops{1, {1}}), ErrorCode::metropolis_pending);
    c.refused(Action::make(MoveTroops{1, 1, 2, 1}), ErrorCode::metropolis_pending);
    c.refused(Action::make(EndTurn{2, 0}), ErrorCode::metropolis_pending);
    c.refused(found(2, 3), ErrorCode::wrong_player);
    c.refused(found(1, 0), ErrorCode::metropolis_island_needed);
    c.refused(found(1, 3), ErrorCode::not_your_island);
    c.refused(found(1, 2, {SlotRef{1, 0}}), ErrorCode::bad_removal);

    // seuls les choix de Métropole sont proposés : une par île du joueur
    const auto moves = legal(c);
    REQUIRE(moves.size() == 2);
    CHECK(moves[0] == found(1, 1));
    CHECK(moves[1] == found(1, 2));

    REQUIRE(c.apply(found(1, 2)) == ErrorCode::ok);
    const auto created = c.find<MetropolisCreated>();
    REQUIRE(created.has_value());
    CHECK(created->player == 1);
    CHECK(created->island == 2);
    CHECK(c.state.pending_metropolis == 0);
    CHECK(c.state.buildings[2][0] == Building::metropolis);
    CHECK(c.state.buildings[2][1] == Building::none);
    CHECK(c.state.buildings[1][0] == Building::none);  // Port et Forteresse retirés
    CHECK(c.state.buildings[1][1] == Building::none);
    CHECK(metropolis_count(c.board, c.state, 1) == 1);

    c.refused(found(1, 2), ErrorCode::no_metropolis_pending);
    CHECK(c.apply(Action::make(EndTurn{1, 0})) == ErrorCode::ok);
}

TEST_CASE("un combat gagné par élimination arme la Métropole de l'attaquant") {
    Conquest c(God::ares);
    FixedDice dice({3, 0});  // 2 + 3 contre 1 + 0
    c.rng = &dice;
    c.state.troops[2] = UnitStack(2, 1);
    REQUIRE(c.apply(Action::make(MoveTroops{1, 1, 2, 2})) == ErrorCode::ok);
    CHECK(c.find<BattleEnded>()->winner == 1);
    CHECK(c.state.island_owner[2] == 1);
    CHECK(c.state.pending_metropolis == 1);
    CHECK(dice.exhausted());
    REQUIRE(c.apply(found(1, 1)) == ErrorCode::ok);
    CHECK(c.state.buildings[1][0] == Building::metropolis);
    CHECK(c.state.buildings[2][0] == Building::none);
    CHECK(c.state.buildings[2][1] == Building::none);
}

TEST_CASE("un combat qui finit par la retraite du défenseur arme la Métropole de l'attaquant") {
    Conquest c(God::ares);
    FixedDice dice({0, 0});  // 2 + 0 contre 3 + 0 : l'attaquant perd une troupe
    c.rng = &dice;
    c.state.troops[2] = UnitStack(2, 3);
    c.state.fleets[4] = UnitStack(2, 1);  // le défenseur peut se replier sur l'île 3
    c.state.fleets[5] = UnitStack(2, 1);
    REQUIRE(c.apply(Action::make(MoveTroops{1, 1, 2, 2})) == ErrorCode::ok);
    REQUIRE(c.state.battle.deciding == 2);
    CHECK(c.state.pending_metropolis == 0);  // pas pendant le combat

    REQUIRE(c.apply(Action::make(Retreat{2, kNoSea, 3})) == ErrorCode::ok);
    CHECK(c.find<BattleEnded>()->how == EndedBy::retreat);
    CHECK(c.state.island_owner[2] == 1);
    CHECK(c.state.troops[3] == UnitStack(2, 3));
    CHECK(c.state.pending_metropolis == 1);
    CHECK(dice.exhausted());
    c.refused(Action::make(EndTurn{1, 0}), ErrorCode::metropolis_pending);
    REQUIRE(c.apply(found(1, 2)) == ErrorCode::ok);
    CHECK(c.state.pending_metropolis == 0);
}

TEST_CASE("l'attaquant qui recule ne prend rien : pas de Métropole") {
    Conquest c(God::ares);
    FixedDice dice({0, 0});
    c.rng = &dice;
    c.state.troops[2] = UnitStack(2, 3);
    REQUIRE(c.apply(Action::make(MoveTroops{1, 1, 2, 2})) == ErrorCode::ok);
    REQUIRE(c.state.battle.deciding == 1);  // le défenseur n'a nulle part où aller
    REQUIRE(c.apply(Action::make(Retreat{1, kNoSea, 1})) == ErrorCode::ok);
    CHECK(c.state.island_owner[2] == 2);
    CHECK(c.state.pending_metropolis == 0);
}

TEST_CASE("Pégase qui prend une île complétant les 4 types : Métropole à fonder") {
    Conquest c(God::zeus);
    c.state.creature_track = {Creature::pegasus, Creature::none, Creature::none};
    REQUIRE(c.apply(Action::make(BuyCreature{1, 0, Effect::make(PegasusEffect{1, 2, 1})})) == ErrorCode::ok);
    CHECK(c.state.island_owner[2] == 1);
    CHECK(c.state.pending_metropolis == 1);
    c.refused(Action::make(RecruitPriests{1, 1}), ErrorCode::metropolis_pending);
    REQUIRE(c.apply(found(1, 2)) == ErrorCode::ok);
    CHECK(c.state.buildings[2][0] == Building::metropolis);
}

TEST_CASE("plusieurs bâtiments d'un même type : le joueur choisit lesquels retirer") {
    Conquest c(God::ares);
    c.state.buildings[2][1] = Building::port;  // l'île conquise : Temple et Port
    c.state.island_owner[3] = 1;                // l'Université est sur l'île 3, au joueur 1
    c.state.buildings[3][0] = Building::university;
    REQUIRE(c.apply(Action::make(MoveTroops{1, 1, 2, 1})) == ErrorCode::ok);
    REQUIRE(c.state.pending_metropolis == 1);

    c.refused(found(1, 3), ErrorCode::ambiguous_removal);
    c.refused(found(1, 3, {SlotRef{2, 1}, SlotRef{1, 1}, SlotRef{2, 0}}), ErrorCode::bad_removal);
    c.refused(found(1, 3, {SlotRef{2, 1}, SlotRef{1, 0}, SlotRef{2, 0}, SlotRef{3, 0}}), ErrorCode::bad_removal);

    // 3 îles possibles, 2 Ports au choix
    const auto moves = legal(c);
    CHECK(moves.size() == 6);
    CHECK(std::ranges::all_of(moves, [](const Action& a) { return a.kind() == ActionKind::found_metropolis; }));

    // on garde le Port de l'île 1, la Métropole va sur l'île 3
    REQUIRE(c.apply(found(1, 3, {SlotRef{2, 1}, SlotRef{1, 1}, SlotRef{2, 0}, SlotRef{3, 0}})) == ErrorCode::ok);
    CHECK(c.state.buildings[1][0] == Building::port);
    CHECK(c.state.buildings[1][1] == Building::none);
    CHECK(c.state.buildings[2][0] == Building::none);
    CHECK(c.state.buildings[2][1] == Building::none);
    CHECK(c.state.buildings[3][0] == Building::metropolis);
    CHECK(c.state.pending_metropolis == 0);
}

TEST_CASE("seule une prise d'île arme la Métropole, pas une position préparée") {
    Conquest c(God::ares);
    c.state.island_owner[3] = 1;  // 4 types déjà réunis sans conquête (impossible en partie réelle)
    c.state.buildings[3][0] = Building::temple;
    c.state.island_owner[4] = 1;
    c.state.buildings[4][0] = Building::university;
    REQUIRE(c.apply(Action::make(RecruitTroops{1, {1}})) == ErrorCode::ok);
    CHECK(c.state.pending_metropolis == 0);
}

TEST_CASE("FoundMetropolis : JSON de l'action, instantané et vue") {
    Conquest c(God::ares);
    const json encoded = {{"_", "FoundMetropolis"}, {"player", 1}, {"metropolis_island", 2},
                          {"remove", json::array({json::array({1, 0}), json::array({1, 1}), json::array({2, 0}),
                                                  json::array({2, 1})})}};
    const auto decoded = action_from_json(c.board, encoded);
    REQUIRE(decoded.has_value());
    CHECK(*decoded == found(1, 2, {SlotRef{1, 0}, SlotRef{1, 1}, SlotRef{2, 0}, SlotRef{2, 1}}));
    CHECK(action_to_json(c.board, *decoded) == encoded);
    const auto bare = action_from_json(c.board, {{"_", "FoundMetropolis"}, {"player", 1}, {"metropolis_island", 2}});
    REQUIRE(bare.has_value());
    CHECK(*bare == found(1, 2));
    CHECK(action_to_json(c.board, *bare).at("remove") == json::array());

    // sans Métropole due, le champ n'apparaît pas dans l'instantané (traces figées), mais dans la vue
    CHECK_FALSE(snapshot(c.board, c.state).contains("pending_metropolis"));
    CHECK(state_view(c.board, c.state, 1).at("pending_metropolis") == 0);

    REQUIRE(c.apply(Action::make(MoveTroops{1, 1, 2, 1})) == ErrorCode::ok);
    const json snap = snapshot(c.board, c.state);
    CHECK(snap.at("pending_metropolis") == 1);
    CHECK(state_view(c.board, c.state, 2).at("pending_metropolis") == 1);
    const auto reloaded = state_from_snapshot(c.board, snap);
    REQUIRE(reloaded.has_value());
    CHECK(*reloaded == c.state);
    json without = snap;
    without.erase("pending_metropolis");
    CHECK(state_from_snapshot(c.board, without)->pending_metropolis == 0);
    json bad = snap;
    bad["pending_metropolis"] = 7;
    CHECK_FALSE(state_from_snapshot(c.board, bad).has_value());
}

// --- Temples perdus : réductions rendues (1.0.4, docs/rules.md §6) -------------------------------

TEST_CASE("Temple perdu à la conquête : l'ancien propriétaire garde la réduction de ses autres Temples") {
    Conquest c(God::ares);
    c.state.buildings[3][0] = Building::temple;  // le joueur 2 a 2 Temples (îles 2 et 3) et en a utilisé un
    c.state.player(2).temples_used = 1;
    CHECK(creature_cost(c.board, c.state, 2, 0) == 3);
    REQUIRE(c.apply(Action::make(MoveTroops{1, 1, 2, 1})) == ErrorCode::ok);
    CHECK(c.state.island_owner[2] == 1);
    CHECK(c.state.player(2).temples_used == 0);
    CHECK(creature_cost(c.board, c.state, 2, 0) == 3);  // il lui reste le Temple de l'île 3, intact
    CHECK(creature_cost(c.board, c.state, 1, 0) == 3);  // le Temple pris se recharge pour le joueur 1

    // Conversion des 4 types en Métropole : le Temple retiré est remplacé, sans recharge.
    c.state.player(1).temples_used = 1;
    REQUIRE(c.apply(found(1, 1, {{1, 0}, {1, 1}, {2, 0}, {2, 1}})) == ErrorCode::ok);
    CHECK(c.state.player(1).temples_used == 1);
    CHECK(creature_cost(c.board, c.state, 1, 0) == 4);
}

TEST_CASE("Temple détruit par le Géant : comme une île prise") {
    Conquest c(God::ares);
    c.state.buildings[3][0] = Building::temple;
    c.state.player(2).temples_used = 1;
    c.state.creature_track = {Creature::giant, Creature::none, Creature::none};
    REQUIRE(c.apply(Action::make(BuyCreature{1, 0, Effect::make(GiantEffect{3, 0})})) == ErrorCode::ok);
    CHECK(c.state.buildings[3][0] == Building::none);
    CHECK(c.state.player(2).temples_used == 0);
    CHECK(creature_cost(c.board, c.state, 2, 0) == 3);  // le Temple de l'île 2 sert encore
}

TEST_CASE("Temple changé par le Cyclope : perdu ; un bâtiment changé en Temple : gagné") {
    Conquest c(God::ares);
    c.state.island_owner[3] = 1;
    c.state.island_owner[4] = 1;
    c.state.buildings[3][0] = Building::temple;
    c.state.buildings[4][0] = Building::temple;
    c.state.creature_track = {Creature::none, Creature::none, Creature::cyclops};  // case à 2 PO : 1 réduction suffit
    REQUIRE(c.apply(Action::make(BuyCreature{1, 2, Effect::make(CyclopsEffect{3, 0, Building::port})})) == ErrorCode::ok);
    CHECK(c.state.player(1).temples_used == 0);           // 1 réduction pour le Cyclope, rendue avec le Temple
    CHECK(creature_cost(c.board, c.state, 1, 1) == 2);    // le Temple de l'île 4 sert encore

    c.state.player(1).temples_used = 1;
    c.state.creature_track = {Creature::none, Creature::none, Creature::cyclops};
    REQUIRE(c.apply(Action::make(BuyCreature{1, 2, Effect::make(CyclopsEffect{3, 0, Building::temple})})) == ErrorCode::ok);
    CHECK(c.find<CreatureBought>()->cost == 2);           // la réduction était déjà prise : prix plein
    CHECK(c.state.player(1).temples_used == 1);
    CHECK(creature_cost(c.board, c.state, 1, 1) == 2);    // le nouveau Temple donne la sienne
}