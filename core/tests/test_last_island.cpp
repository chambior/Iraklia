// Attacking the last island: end-of-game certificate (docs/derniere-ile.md §5, tests from §11).
//
// Line board: sea (0,0)..(11,0) (indices 0 to 11); an island at (x,1) borders hexes x-1 and x.

#include "helpers.hpp"
#include "iraklia/last_island.hpp"
#include "iraklia/legal.hpp"

using namespace testing_helpers;

namespace {

/// A position after conquest, built by hand: the attacker (player 1) plays the first turn of
/// `order`, the following ones make up R.
struct Position {
    Board board;
    State state;

    Position(int players, std::map<int, std::vector<Cell>> islands, std::initializer_list<ActionSlot> order) {
        std::vector<Cell> sea;
        for (int x = 0; x < 12; ++x) sea.push_back({x, 0});
        board = make_board(sea, islands, {}, players);
        state.player_count = static_cast<std::uint8_t>(players);
        state.phase = Phase::actions;
        for (const ActionSlot& slot : order) state.action_order.push_back(slot);
        state.action_cursor = 0;
        state.kraken = kNoSea;
    }
    void own(IslandId island, PlayerId player, bool metropolis = false) {
        state.island_owner[island] = player;
        if (metropolis) state.buildings[island][0] = Building::metropolis;
    }
    void track(std::initializer_list<Creature> cards) {
        std::size_t slot = 0;
        state.creature_track = {Creature::none, Creature::none, Creature::none};
        for (const Creature card : cards) state.creature_track[slot++] = card;
    }
    [[nodiscard]] bool allowed() const { return last_island_certificate(board, state, 1).allowed; }
};

// islands: 1 at (0,1) (hex 0), 2 at (3,1) (hexes 2, 3), 3 at (6,1) (hexes 5, 6), 4 at (9,1) (hexes 8, 9),
// 5 at (11,1) (hexes 10, 11)
const std::map<int, std::vector<Cell>> kFive{{1, {{0, 1}}}, {2, {{3, 1}}}, {3, {{6, 1}}}, {4, {{9, 1}}}, {5, {{11, 1}}}};

}  // namespace

TEST_CASE("last island, P0: the victory count right after the conquest") {
    Position p(3, kFive, {{1, God::ares}, {3, God::apollo}});
    p.own(1, 1, true);
    p.own(2, 1);  // the captured island, without a Metropolis
    p.own(5, 3);
    const LastIslandCheck check = last_island_certificate(p.board, p.state, 1);
    CHECK_FALSE(check.allowed);
    CHECK(check.reason == "il faut avoir 2 Métropoles après la conquête (tu en aurais 1)");
    CHECK(check.code == "too_few_metropolises");
    using Args = decltype(check.args);
    CHECK(check.args == Args{{"needed", 2}, {"have", 1}});
    p.own(2, 1, true);
    CHECK(p.allowed());
}

TEST_CASE("last island, pigeonhole shortcut (§5.1)") {
    // A (1) has 2 Metropolises, B (2) has 1; C (3) was just eliminated. n = 2, M = 3 >= 2·1 + 1.
    Position p(3, kFive, {{1, God::zeus}, {2, God::ares}, {3, God::apollo}});
    p.own(1, 1, true);
    p.own(2, 1, true);
    p.own(4, 2, true);
    p.track({Creature::pegasus});
    p.state.troops[4] = UnitStack(2, 3);
    CHECK(p.allowed());  // even with Ares and Pegasus for B

    p.state.buildings[4][0] = Building::none;  // B without a Metropolis: M = 2
    CHECK_FALSE(p.allowed());                  // Pegasus stays available to B, who has troops
}

TEST_CASE("last island: no Pegasus, Zeus or Ares after the attacker (rule 1)") {
    Position p(3, kFive, {{1, God::ares}, {2, God::poseidon}, {3, God::apollo}});
    p.own(1, 1, true);
    p.own(2, 1, true);
    p.own(4, 2);
    p.own(5, 3);
    p.state.troops[4] = UnitStack(2, 3);
    p.track({Creature::fates, Creature::griffin});
    CHECK(p.allowed());
}

TEST_CASE("last island: the Chimera copies Pegasus from the discard pile") {
    Position p(3, kFive, {{1, God::ares}, {2, God::poseidon}, {3, God::apollo}});
    p.own(1, 1, true);
    p.own(2, 1, true);
    p.own(4, 2);
    p.own(5, 3);
    p.state.troops[4] = UnitStack(2, 3);
    p.track({Creature::chimera});
    p.state.creature_draw.push_back(Creature::pegasus);
    CHECK(p.allowed());  // Pegasus in the draw pile: the Chimera does not copy it
    p.state.creature_draw.clear();
    p.state.creature_discard.push_back(Creature::pegasus);
    CHECK_FALSE(p.allowed());
}

TEST_CASE("last island: Zeus rotates the track") {
    Position p(3, kFive, {{1, God::ares}, {2, God::zeus}, {3, God::apollo}});
    p.own(1, 1, true);
    p.own(2, 1, true);
    p.own(4, 2);
    p.own(5, 3);
    p.track({Creature::fates});
    CHECK(p.allowed());  // Zeus without troops: Pegasus is of no use to them
    p.state.troops[4] = UnitStack(2, 1);
    CHECK_FALSE(p.allowed());
    p.track({});
    CHECK(p.allowed());  // empty track: no rotation

    // a Zeus before an Ares gives it every creature, Zephyr included
    Position q(3, kFive, {{1, God::athena}, {3, God::zeus}, {2, God::ares}});
    q.own(1, 1, true);
    q.own(2, 1, true);
    q.own(4, 2);
    q.own(5, 3);
    q.track({Creature::fates});
    q.state.fleets[8] = UnitStack(2, 1);
    CHECK_FALSE(q.allowed());
}

TEST_CASE("last island: Ares fleet chain") {
    // 4 players: A (1) 2 Metropolises (islands 1 and 3), B (2) has 1 (island 4), D (4) an island without (island 5).
    // n = 3, M = 3 < 3·1 + 1: no shortcut.
    Position p(4, kFive, {{1, God::athena}, {4, God::ares}, {2, God::apollo}});
    p.own(1, 1, true);
    p.own(3, 1, true);
    p.own(4, 2, true);
    p.own(5, 4);
    // D on Ares, its fleets from 10 to 7: they border islands 5, 4 and 3
    for (const SeaIndex cell : std::array<SeaIndex, 4>{10, 9, 8, 7}) p.state.fleets[cell] = UnitStack(4, 1);
    CHECK(p.allowed());  // the chain stops before island 3 (hexes 5 and 6)
    p.state.fleets[6] = UnitStack(4, 1);
    CHECK_FALSE(p.allowed());  // D takes the Metropolis on island 3: A 1, B 1, D 1

    // B already has a Metropolis and plays Ares: any capture makes B win
    Position q(4, kFive, {{1, God::athena}, {2, God::ares}, {4, God::apollo}});
    q.own(1, 1, true);
    q.own(3, 1, true);
    q.own(4, 2, true);
    q.own(5, 4);
    for (const SeaIndex cell : std::array<SeaIndex, 4>{8, 7, 6, 5}) q.state.fleets[cell] = UnitStack(2, 1);
    CHECK(q.allowed());
}

TEST_CASE("last island with 5 players: two threats in a row") {
    // A (1) 2 Metropolises; players 4 and 5 with an island without a Metropolis, Pegasus available to all
    Position p(5, kFive, {{1, God::athena}, {4, God::zeus}, {5, God::ares}, {2, God::apollo}});
    p.own(1, 1, true);
    p.own(2, 1, true);
    p.own(4, 4);
    p.own(5, 5);
    p.track({Creature::pegasus});
    p.state.troops[4] = UnitStack(4, 2);
    p.state.troops[5] = UnitStack(5, 2);
    const LastIslandCheck check = last_island_certificate(p.board, p.state, 1);
    CHECK_FALSE(check.allowed);
    CHECK(check.reason.find("Métropole de l'île") != std::string::npos);
    // the same refusal, for translation: the first take of the sequence, then how many follow
    REQUIRE(check.args.size() >= 3);
    CHECK((check.code == "metropolis_take") == (check.args.size() == 3));
    CHECK((check.code == "metropolis_takes") == (check.args.size() == 4));
    CHECK(check.args[0].first == "player");
    CHECK(check.args[1].first == "god");
    CHECK(check.args[2].first == "island");
    const std::string first = "le joueur " + std::to_string(std::get<int>(check.args[0].second)) + " (" +
                              std::get<std::string>(check.args[1].second) + ") peut prendre la Métropole de l'île " +
                              std::to_string(std::get<int>(check.args[2].second));
    CHECK(check.reason.starts_with(first));
    if (check.args.size() == 4) {
        CHECK(check.args[3].first == "more");
        CHECK(check.reason.find(", puis ") != std::string::npos);
    }
}

TEST_CASE("last island: Polyphemus from the board returning to the discard pile (§5.2.1)") {
    // 3 players: A (1) 2 Metropolises (islands 1, 2), X (2) on Ares (island 4), Z (3) (island 5).
    // The Chimera is on the track; X has a fleet that leads to none of A's Metropolises.
    const auto setup = [](std::initializer_list<ActionSlot> order) {
        Position p(3, kFive, order);
        p.own(1, 1, true);
        p.own(2, 1, true);
        p.own(4, 2);
        p.own(5, 3);
        p.state.fleets[9] = UnitStack(2, 1);
        p.track({Creature::chimera});
        return p;
    };
    auto p = setup({{1, God::athena}, {3, God::apollo}, {2, God::ares}});
    CHECK(p.allowed());  // nothing to copy that opens a path
    p.state.figurines.push_back(Figurine{Creature::polyphemus, 3, 5});
    CHECK_FALSE(p.allowed());  // released on Z's first turn, before X: the Chimera copies it

    auto later = setup({{1, God::athena}, {2, God::ares}, {3, God::apollo}});
    later.state.figurines.push_back(Figurine{Creature::polyphemus, 3, 5});
    CHECK(later.allowed());  // released after X's turn

    // placed by Z this round, on a turn before the attacker: it stays until the next round
    auto placed = setup({{3, God::apollo}, {1, God::athena}, {2, God::ares}});
    placed.state.action_cursor = 1;
    placed.state.figurines.push_back(Figurine{Creature::polyphemus, 3, 5});
    CHECK(placed.allowed());
    placed.track({Creature::chimera, Creature::minotaur});
    CHECK_FALSE(placed.allowed());  // X places the Minotaur on its island: both go to the discard pile
    placed.board.rules.figurines_coexist = true;
    CHECK(placed.allowed());  // variant: both figurines stay, Polyphemus does not come back

    auto own = setup({{1, God::athena}, {2, God::ares}, {3, God::apollo}});
    own.state.figurines.push_back(Figurine{Creature::polyphemus, 2, 5});
    CHECK_FALSE(own.allowed());  // X's Polyphemus comes back at the start of its turn

    auto monotone = setup({{1, God::athena}, {3, God::poseidon}, {2, God::ares}});
    monotone.track({Creature::polyphemus});
    CHECK_FALSE(monotone.allowed());  // Polyphemus on the track: Acc(X) is enough
}

TEST_CASE("last island: sea retreats under Poseidon's attacks (§5.3.1)") {
    // A (1): Metropolises on island m and on island 5 (11,1); X (2) on Ares, island 1 (0,1), a ship on
    // hex 0; p (3) on Poseidon, an island and a fleet far away.
    const auto setup = [](int m, std::initializer_list<ActionSlot> order) {
        Position p(3, {{1, {{0, 1}}}, {2, {{m, 1}}}, {3, {{8, 1}}}, {5, {{11, 1}}}}, order);
        p.own(1, 2);
        p.own(2, 1, true);
        p.own(5, 1, true);
        p.own(3, 3);
        p.state.fleets[0] = UnitStack(2, 1);
        p.state.fleets[11] = UnitStack(3, 1);
        return p;
    };
    // p has 1 fleet: P = 5, D = 4. Island m borders hex m - 1, m - 1 steps from X's ship.
    CHECK_FALSE(setup(5, {{1, God::athena}, {3, God::poseidon}, {2, God::ares}}).allowed());  // 4 steps
    CHECK(setup(6, {{1, God::athena}, {3, God::poseidon}, {2, God::ares}}).allowed());        // 5 steps
    CHECK(setup(5, {{1, God::athena}, {2, God::ares}, {3, God::poseidon}}).allowed());        // p plays after X

    auto two = setup(6, {{1, God::athena}, {3, God::poseidon}, {2, God::ares}});
    two.state.fleets[0] = UnitStack(2, 2);  // two ships: D = 4 + 1
    CHECK_FALSE(two.allowed());

    auto many = setup(6, {{1, God::athena}, {3, God::poseidon}, {2, God::ares}});
    many.state.fleets[10] = UnitStack(3, 3);  // p has 4 fleets: P = 4 + 4, D = 7
    CHECK_FALSE(many.allowed());

    // no cap at 8 fleets: losses during the turn free up room for the 4 recruits
    auto six = setup(10, {{1, God::athena}, {3, God::poseidon}, {2, God::ares}});
    six.state.fleets[7] = UnitStack(3, 5);  // p has 6 fleets: 6 + 4 − 1 = 9 steps; island 10 borders hex 9
    CHECK_FALSE(six.allowed());

    auto out = setup(5, {{1, God::athena}, {3, God::poseidon}, {2, God::ares}});
    out.state.island_owner[3] = 0;  // p eliminated, but it keeps its fleet
    CHECK_FALSE(out.allowed());
}

TEST_CASE("last island: Prise is a fixed set that contains the player's islands (§5.3)") {
    Position p(3, kFive, {{1, God::athena}, {2, God::ares}, {3, God::zeus}});
    p.own(1, 1, true);
    p.own(2, 1, true);
    p.own(4, 2);
    p.own(5, 3);
    p.state.troops[5] = UnitStack(3, 1);
    p.track({Creature::pegasus});
    const auto turns = remaining_threats(p.board, p.state);
    REQUIRE(turns.size() == 2);
    CHECK((turns[0].takes & (1U << 4)) != 0);  // Ares without a fleet: at least its own islands
    std::uint16_t all = 0;
    for (const IslandId island : p.board.island_ids) all = static_cast<std::uint16_t>(all | (1U << island));
    CHECK(turns[1].takes == all);  // Pegasus: every island, its own included
}

TEST_CASE("last island in the engine: checked before the battle, on landing") {
    // A (1) on Ares takes B's (2) last island; C (3) plays Zeus next.
    Position p(3, kFive, {{1, God::ares}, {3, God::zeus}, {2, God::apollo}});
    p.own(1, 1, true);
    p.own(3, 1, true);
    p.own(2, 2);
    p.own(5, 3);
    for (const SeaIndex cell : std::array<SeaIndex, 3>{0, 1, 2}) p.state.fleets[cell] = UnitStack(1, 1);
    p.state.troops[1] = UnitStack(1, 3);
    p.state.player(1).gold = 5;
    p.track({Creature::fates});
    Pcg32Rng rng(1);
    EventLog log;
    p.state.troops[5] = UnitStack(3, 1);  // C has troops: the rotation can bring it Pegasus
    p.state.player(1).gold = 2;  // 1 gold for the move, 1 left: the Fates cost 2 (4 − 2 Metropolises)
    State state = p.state;
    CHECK(apply(p.board, state, Action::make(MoveTroops{1, 1, 2, 2}), rng, log) == ErrorCode::last_island);
    CHECK(state == p.state);

    p.state.troops[5] = UnitStack{};  // without troops, Pegasus is of no use to it
    state = p.state;
    REQUIRE(apply(p.board, state, Action::make(MoveTroops{1, 1, 2, 2}), rng, log) == ErrorCode::ok);
    CHECK(state.island_owner[2] == 1);
    CHECK(state.pending_clear_track == 0);
    CHECK(state.last_island_attacker == 1);

    // old rules: only the Metropolis count
    p.state.troops[5] = UnitStack(3, 1);
    auto old = p;
    old.board.rules = kRules_1_0_3;
    state = old.state;
    CHECK(apply(old.board, state, Action::make(MoveTroops{1, 1, 2, 2}), rng, log) == ErrorCode::ok);
}

TEST_CASE("last island: the obligation to clear the track (§6)") {
    // A (1) on Ares takes B's (2) last island; C (3), with troops, plays Zeus next: the proof
    // holds only if the track is empty. A can afford the Fates (2 gold) after the move.
    Position p(3, kFive, {{1, God::ares}, {3, God::zeus}, {2, God::apollo}});
    p.own(1, 1, true);
    p.own(3, 1, true);
    p.own(2, 2);
    p.own(5, 3);
    for (const SeaIndex cell : std::array<SeaIndex, 3>{0, 1, 2}) p.state.fleets[cell] = UnitStack(1, 1);
    p.state.troops[1] = UnitStack(1, 3);
    p.state.troops[5] = UnitStack(3, 1);
    p.state.player(1).gold = 5;
    p.track({Creature::fates});
    Pcg32Rng rng(1);
    EventLog log;
    State state = p.state;
    REQUIRE(apply(p.board, state, Action::make(MoveTroops{1, 1, 2, 2}), rng, log) == ErrorCode::ok);
    CHECK(state.island_owner[2] == 1);
    CHECK(state.pending_clear_track == 1);
    CHECK(state.last_island_attacker == 1);
    CHECK(state_view(p.board, state, 1).at("pending_clear_track") == 1);  // protocol field

    // nothing but purchases until the track is empty
    CHECK(apply(p.board, state, Action::make(EndTurn{1, 0}), rng, log) == ErrorCode::clear_track_pending);
    CHECK(apply(p.board, state, Action::make(RecruitTroops{1, {1}}), rng, log) == ErrorCode::clear_track_pending);
    auto list = std::make_unique<ActionList>();
    legal_actions(p.board, state, *list);
    REQUIRE_FALSE(list->empty());
    for (const Action& action : *list) CHECK(action.is<BuyCreature>());

    REQUIRE(apply(p.board, state, Action::make(BuyCreature{1, 0, Effect::make(FatesEffect{})}), rng, log) == ErrorCode::ok);
    CHECK(state.pending_clear_track == 0);
    REQUIRE(apply(p.board, state, Action::make(EndTurn{1, 0}), rng, log) == ErrorCode::ok);
    CHECK(state.last_island_attacker == 0);
}

TEST_CASE("last island: after the conquest, an action that reopens the game is rejected (§7)") {
    // A (1) on Zeus takes B's (2) last island with Pegasus, leaving one track slot empty;
    // C (3) plays Ares next, with troops. The track holds nothing dangerous.
    Position p(3, kFive, {{1, God::zeus}, {3, God::ares}, {2, God::apollo}});
    p.own(1, 1, true);
    p.own(3, 1, true);
    p.own(2, 2);
    p.own(5, 3);
    p.state.troops[1] = UnitStack(1, 3);
    p.state.troops[5] = UnitStack(3, 1);
    p.state.player(1).gold = 5;  // Pegasus 2 (4 − 2 Metropolises), rotation 1: 2 gold would be left, the Zephyr costs 3
    p.track({Creature::pegasus, Creature::fates});
    p.state.creature_draw.push_back(Creature::sylph);  // the rotation would draw the Zephyr
    Pcg32Rng rng(1);
    EventLog log;
    State state = p.state;
    REQUIRE(apply(p.board, state, Action::make(BuyCreature{1, 0, Effect::make(PegasusEffect{1, 2, 1})}), rng, log) ==
            ErrorCode::ok);
    CHECK(state.island_owner[2] == 1);
    CHECK(state.last_island_attacker == 1);
    CHECK(state.pending_clear_track == 0);  // the Fates threaten nothing

    // Zeus would rotate the Fates and bring the Zephyr to C, on Ares, with no way to buy it back:
    // rejected, nothing changes
    const State before = state;
    CHECK(apply(p.board, state, Action::make(ReplaceCreature{1, 1}), rng, log) == ErrorCode::last_island);
    CHECK(state == before);

    // with enough to buy the Zephyr back, the rotation is allowed, but forces clearing the track
    auto rich = state;
    rich.player(1).gold = 10;
    REQUIRE(apply(p.board, rich, Action::make(ReplaceCreature{1, 1}), rng, log) == ErrorCode::ok);
    CHECK(rich.creature_track[1] == Creature::sylph);
    CHECK(rich.pending_clear_track == 1);
    CHECK(apply(p.board, rich, Action::make(EndTurn{1, 0}), rng, log) == ErrorCode::clear_track_pending);

    REQUIRE(apply(p.board, state, Action::make(EndTurn{1, 0}), rng, log) == ErrorCode::ok);
}

TEST_CASE("last island: the obligation lapses once the proof holds with what is left on the track") {
    // C (3) on Poseidon has troops; the Chimera could copy Pegasus from the discard pile. Once the
    // Chimera is bought, the remaining Dryad threatens nothing: A can end the turn without buying it.
    Position p(3, kFive, {{1, God::ares}, {3, God::poseidon}, {2, God::apollo}});
    p.own(1, 1, true);
    p.own(3, 1, true);
    p.own(2, 2);
    p.own(5, 3);
    for (const SeaIndex cell : std::array<SeaIndex, 3>{0, 1, 2}) p.state.fleets[cell] = UnitStack(1, 1);
    p.state.troops[1] = UnitStack(1, 3);
    p.state.troops[5] = UnitStack(3, 1);
    p.state.player(1).gold = 6;  // move 1, Chimera 2, Dryad 3: the plan exists
    p.track({Creature::chimera, Creature::dryad});
    p.state.creature_discard.push_back(Creature::pegasus);
    Pcg32Rng rng(1);
    EventLog log;
    State state = p.state;
    REQUIRE(apply(p.board, state, Action::make(MoveTroops{1, 1, 2, 2}), rng, log) == ErrorCode::ok);
    REQUIRE(state.pending_clear_track == 1);
    const auto copy = ChimeraEffect{Creature::pegasus, BasicEffect::make(PegasusEffect{1, 3, 1})};
    REQUIRE(apply(p.board, state, Action::make(BuyCreature{1, 0, Effect::make(copy)}), rng, log) == ErrorCode::ok);
    CHECK(state.creature_track[1] == Creature::dryad);
    CHECK(state.pending_clear_track == 0);
    CHECK(apply(p.board, state, Action::make(EndTurn{1, 0}), rng, log) == ErrorCode::ok);
}

TEST_CASE("last island: Pegasus still on the track is not also counted in the discard pile") {
    // A (1) on Zeus could take B's (2) last island with the Pegasus on the track; C (3), with
    // troops, plays Ares next. Empty draw pile, every other card in the discard pile: checking the
    // Pegasus effect before buying it must not put it both on the track and in the discard pile
    // (otherwise the discard pile overflowed while searching for the plan that clears the track).
    Position p(3, kFive, {{1, God::zeus}, {3, God::ares}, {2, God::apollo}});
    p.own(1, 1, true);
    p.own(3, 1, true);
    p.own(2, 2);
    p.own(5, 3);
    p.state.troops[1] = UnitStack(1, 3);
    p.state.troops[5] = UnitStack(3, 1);
    p.state.player(1).gold = 20;
    p.track({Creature::pegasus, Creature::fates, Creature::dryad});
    for (std::uint8_t c = 0; c < kCreatureCount; ++c) {
        const auto card = static_cast<Creature>(c);
        if (card != Creature::pegasus && card != Creature::fates && card != Creature::dryad) {
            p.state.creature_discard.push_back(card);
        }
    }
    auto list = std::make_unique<ActionList>();
    legal_actions(p.board, p.state, *list);
    CHECK_FALSE(list->empty());
    Pcg32Rng rng(1);
    EventLog log;
    State state = p.state;
    CHECK(apply(p.board, state, Action::make(BuyCreature{1, 0, Effect::make(NoEffect{})}), rng, log) != ErrorCode::ok);
}
