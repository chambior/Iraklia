// Attaque de la dernière île : certificat de fin de partie (docs/derniere-ile.md §5, tests du §11).
//
// Plateau en ligne : mer (0,0)..(11,0) (indices 0 à 11) ; une île en (x,1) borde les cases x-1 et x.

#include "helpers.hpp"
#include "iraklia/last_island.hpp"
#include "iraklia/legal.hpp"

using namespace testing_helpers;

namespace {

/// Une position après conquête, à construire à la main : l'attaquant (joueur 1) joue le premier tour
/// de `order`, les suivants forment R.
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

// îles : 1 en (0,1) (case 0), 2 en (3,1) (cases 2, 3), 3 en (6,1) (cases 5, 6), 4 en (9,1) (cases 8, 9),
// 5 en (11,1) (cases 10, 11)
const std::map<int, std::vector<Cell>> kFive{{1, {{0, 1}}}, {2, {{3, 1}}}, {3, {{6, 1}}}, {4, {{9, 1}}}, {5, {{11, 1}}}};

}  // namespace

TEST_CASE("dernière île, P0 : le compte de la victoire juste après la conquête") {
    Position p(3, kFive, {{1, God::ares}, {3, God::apollo}});
    p.own(1, 1, true);
    p.own(2, 1);  // l'île prise, sans Métropole
    p.own(5, 3);
    const LastIslandCheck check = last_island_certificate(p.board, p.state, 1);
    CHECK_FALSE(check.allowed);
    CHECK(check.reason == "il faut avoir 2 Métropoles après la conquête (tu en aurais 1)");
    p.own(2, 1, true);
    CHECK(p.allowed());
}

TEST_CASE("dernière île, raccourci des tiroirs (§5.1)") {
    // A (1) a 2 Métropoles, B (2) en a 1 ; C (3) vient d'être éliminé. n = 2, M = 3 >= 2·1 + 1.
    Position p(3, kFive, {{1, God::zeus}, {2, God::ares}, {3, God::apollo}});
    p.own(1, 1, true);
    p.own(2, 1, true);
    p.own(4, 2, true);
    p.track({Creature::pegasus});
    p.state.troops[4] = UnitStack(2, 3);
    CHECK(p.allowed());  // même avec Arès et Pégase pour B

    p.state.buildings[4][0] = Building::none;  // B sans Métropole : M = 2
    CHECK_FALSE(p.allowed());                  // Pégase reste accessible à B, qui a des troupes
}

TEST_CASE("dernière île : ni Pégase, ni Zeus, ni Arès après l'attaquant (règle 1)") {
    Position p(3, kFive, {{1, God::ares}, {2, God::poseidon}, {3, God::apollo}});
    p.own(1, 1, true);
    p.own(2, 1, true);
    p.own(4, 2);
    p.own(5, 3);
    p.state.troops[4] = UnitStack(2, 3);
    p.track({Creature::fates, Creature::griffin});
    CHECK(p.allowed());
}

TEST_CASE("dernière île : la Chimère copie Pégase dans la défausse") {
    Position p(3, kFive, {{1, God::ares}, {2, God::poseidon}, {3, God::apollo}});
    p.own(1, 1, true);
    p.own(2, 1, true);
    p.own(4, 2);
    p.own(5, 3);
    p.state.troops[4] = UnitStack(2, 3);
    p.track({Creature::chimera});
    p.state.creature_draw.push_back(Creature::pegasus);
    CHECK(p.allowed());  // Pégase dans la pioche : la Chimère ne le copie pas
    p.state.creature_draw.clear();
    p.state.creature_discard.push_back(Creature::pegasus);
    CHECK_FALSE(p.allowed());
}

TEST_CASE("dernière île : Zeus fait tourner la piste") {
    Position p(3, kFive, {{1, God::ares}, {2, God::zeus}, {3, God::apollo}});
    p.own(1, 1, true);
    p.own(2, 1, true);
    p.own(4, 2);
    p.own(5, 3);
    p.track({Creature::fates});
    CHECK(p.allowed());  // Zeus sans troupes : Pégase ne lui sert à rien
    p.state.troops[4] = UnitStack(2, 1);
    CHECK_FALSE(p.allowed());
    p.track({});
    CHECK(p.allowed());  // piste vide : pas de rotation

    // un Zeus avant un Arès lui donne toutes les créatures, Zéphyr compris
    Position q(3, kFive, {{1, God::athena}, {3, God::zeus}, {2, God::ares}});
    q.own(1, 1, true);
    q.own(2, 1, true);
    q.own(4, 2);
    q.own(5, 3);
    q.track({Creature::fates});
    q.state.fleets[8] = UnitStack(2, 1);
    CHECK_FALSE(q.allowed());
}

TEST_CASE("dernière île : chaîne de flottes d'Arès") {
    // 4 joueurs : A (1) 2 Métropoles (îles 1 et 3), B (2) en a 1 (île 4), D (4) une île sans (île 5).
    // n = 3, M = 3 < 3·1 + 1 : pas de raccourci.
    Position p(4, kFive, {{1, God::athena}, {4, God::ares}, {2, God::apollo}});
    p.own(1, 1, true);
    p.own(3, 1, true);
    p.own(4, 2, true);
    p.own(5, 4);
    // D sur Arès, ses flottes de 10 à 7 : elles bordent les îles 5, 4 et 3
    for (const SeaIndex cell : std::array<SeaIndex, 4>{10, 9, 8, 7}) p.state.fleets[cell] = UnitStack(4, 1);
    CHECK(p.allowed());  // la chaîne s'arrête avant l'île 3 (cases 5 et 6)
    p.state.fleets[6] = UnitStack(4, 1);
    CHECK_FALSE(p.allowed());  // D prend la Métropole de l'île 3 : A 1, B 1, D 1

    // B a déjà une Métropole et joue sur Arès : chacune de ses prises le fait gagner
    Position q(4, kFive, {{1, God::athena}, {2, God::ares}, {4, God::apollo}});
    q.own(1, 1, true);
    q.own(3, 1, true);
    q.own(4, 2, true);
    q.own(5, 4);
    for (const SeaIndex cell : std::array<SeaIndex, 4>{8, 7, 6, 5}) q.state.fleets[cell] = UnitStack(2, 1);
    CHECK(q.allowed());
}

TEST_CASE("dernière île à 5 joueurs : deux menaçants en série") {
    // A (1) 2 Métropoles ; joueurs 4 et 5 avec une île sans Métropole, Pégase accessible à tous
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
}

TEST_CASE("dernière île : Polyphème du plateau qui revient dans la défausse (§5.2.1)") {
    // 3 joueurs : A (1) 2 Métropoles (îles 1, 2), X (2) sur Arès (île 4), Z (3) (île 5).
    // La Chimère est sur la piste ; X a une flotte qui ne mène à aucune Métropole de A.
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
    CHECK(p.allowed());  // rien à copier qui ouvre un chemin
    p.state.figurines.push_back(Figurine{Creature::polyphemus, 3, 5});
    CHECK_FALSE(p.allowed());  // libéré au premier tour de Z, avant X : la Chimère le copie

    auto later = setup({{1, God::athena}, {2, God::ares}, {3, God::apollo}});
    later.state.figurines.push_back(Figurine{Creature::polyphemus, 3, 5});
    CHECK(later.allowed());  // libéré après le tour de X

    // posé par Z ce cycle, à un tour avant l'attaquant : il reste jusqu'au cycle suivant
    auto placed = setup({{3, God::apollo}, {1, God::athena}, {2, God::ares}});
    placed.state.action_cursor = 1;
    placed.state.figurines.push_back(Figurine{Creature::polyphemus, 3, 5});
    CHECK(placed.allowed());
    placed.track({Creature::chimera, Creature::minotaur});
    CHECK_FALSE(placed.allowed());  // X pose le Minotaure sur son île : les deux partent à la défausse
    placed.board.rules.figurines_coexist = true;
    CHECK(placed.allowed());  // variante : les deux figurines restent, le Polyphème ne revient pas

    auto own = setup({{1, God::athena}, {2, God::ares}, {3, God::apollo}});
    own.state.figurines.push_back(Figurine{Creature::polyphemus, 2, 5});
    CHECK_FALSE(own.allowed());  // le Polyphème de X revient au début de son tour

    auto monotone = setup({{1, God::athena}, {3, God::poseidon}, {2, God::ares}});
    monotone.track({Creature::polyphemus});
    CHECK_FALSE(monotone.allowed());  // Polyphème sur la piste : Acc(X) suffit
}

TEST_CASE("dernière île : retraites navales sous les attaques de Poséidon (§5.3.1)") {
    // A (1) : Métropoles sur l'île m et sur l'île 5 (11,1) ; X (2) sur Arès, île 1 (0,1), un navire en
    // case 0 ; p (3) sur Poséidon, une île et une flotte loin de là.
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
    // p a 1 flotte : P = 5, D = 4. L'île m borde la case m - 1, à m - 1 pas du navire de X.
    CHECK_FALSE(setup(5, {{1, God::athena}, {3, God::poseidon}, {2, God::ares}}).allowed());  // 4 pas
    CHECK(setup(6, {{1, God::athena}, {3, God::poseidon}, {2, God::ares}}).allowed());        // 5 pas
    CHECK(setup(5, {{1, God::athena}, {2, God::ares}, {3, God::poseidon}}).allowed());        // p joue après X

    auto two = setup(6, {{1, God::athena}, {3, God::poseidon}, {2, God::ares}});
    two.state.fleets[0] = UnitStack(2, 2);  // deux navires : D = 4 + 1
    CHECK_FALSE(two.allowed());

    auto many = setup(6, {{1, God::athena}, {3, God::poseidon}, {2, God::ares}});
    many.state.fleets[10] = UnitStack(3, 3);  // p a 4 flottes : P = 4 + 4, D = 7
    CHECK_FALSE(many.allowed());

    // pas de plafond à 8 flottes : des pertes en cours de tour libèrent des places pour les 4 recrues
    auto six = setup(10, {{1, God::athena}, {3, God::poseidon}, {2, God::ares}});
    six.state.fleets[7] = UnitStack(3, 5);  // p a 6 flottes : 6 + 4 − 1 = 9 pas ; l'île 10 borde la case 9
    CHECK_FALSE(six.allowed());

    auto out = setup(5, {{1, God::athena}, {3, God::poseidon}, {2, God::ares}});
    out.state.island_owner[3] = 0;  // p éliminé, mais il garde sa flotte
    CHECK_FALSE(out.allowed());
}

TEST_CASE("dernière île : Prise est un ensemble fixe qui contient les îles du joueur (§5.3)") {
    Position p(3, kFive, {{1, God::athena}, {2, God::ares}, {3, God::zeus}});
    p.own(1, 1, true);
    p.own(2, 1, true);
    p.own(4, 2);
    p.own(5, 3);
    p.state.troops[5] = UnitStack(3, 1);
    p.track({Creature::pegasus});
    const auto turns = remaining_threats(p.board, p.state);
    REQUIRE(turns.size() == 2);
    CHECK((turns[0].takes & (1U << 4)) != 0);  // Arès sans flotte : au moins ses propres îles
    std::uint16_t all = 0;
    for (const IslandId island : p.board.island_ids) all = static_cast<std::uint16_t>(all | (1U << island));
    CHECK(turns[1].takes == all);  // Pégase : toutes les îles, les siennes comprises
}

TEST_CASE("dernière île dans le moteur : vérifiée avant le combat, au débarquement") {
    // A (1) sur Arès prend la dernière île de B (2) ; C (3) joue Zeus ensuite.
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
    p.state.troops[5] = UnitStack(3, 1);  // C a des troupes : la rotation peut lui amener Pégase
    p.state.player(1).gold = 2;  // 1 PO pour le déplacement, 1 restant : les Parques coûtent 2 (4 − 2 Métropoles)
    State state = p.state;
    CHECK(apply(p.board, state, Action::make(MoveTroops{1, 1, 2, 2}), rng, log) == ErrorCode::last_island);
    CHECK(state == p.state);

    p.state.troops[5] = UnitStack{};  // sans troupes, Pégase ne lui sert à rien
    state = p.state;
    REQUIRE(apply(p.board, state, Action::make(MoveTroops{1, 1, 2, 2}), rng, log) == ErrorCode::ok);
    CHECK(state.island_owner[2] == 1);
    CHECK(state.pending_clear_track == 0);
    CHECK(state.last_island_attacker == 1);

    // anciennes règles : seulement le compte de Métropoles
    p.state.troops[5] = UnitStack(3, 1);
    auto old = p;
    old.board.rules = kRules_1_0_3;
    state = old.state;
    CHECK(apply(old.board, state, Action::make(MoveTroops{1, 1, 2, 2}), rng, log) == ErrorCode::ok);
}

TEST_CASE("dernière île : l'obligation de vider la piste (§6)") {
    // A (1) sur Arès prend la dernière île de B (2) ; C (3), avec des troupes, joue Zeus ensuite : la
    // preuve ne tient que si la piste est vide. A a de quoi acheter les Parques (2 PO) après le déplacement.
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
    CHECK(state_view(p.board, state, 1).at("pending_clear_track") == 1);  // champ du protocole

    // rien d'autre que les achats tant que la piste n'est pas vide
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

TEST_CASE("dernière île : après la conquête, une action qui rouvre la partie est refusée (§7)") {
    // A (1) sur Zeus prend la dernière île de B (2) avec Pégase, en laissant une case de la piste vide ;
    // C (3) joue Arès ensuite, avec des troupes. La piste ne contient rien de dangereux.
    Position p(3, kFive, {{1, God::zeus}, {3, God::ares}, {2, God::apollo}});
    p.own(1, 1, true);
    p.own(3, 1, true);
    p.own(2, 2);
    p.own(5, 3);
    p.state.troops[1] = UnitStack(1, 3);
    p.state.troops[5] = UnitStack(3, 1);
    p.state.player(1).gold = 5;  // Pégase 2 (4 − 2 Métropoles), rotation 1 : il resterait 2 PO, le Zéphyr en coûte 3
    p.track({Creature::pegasus, Creature::fates});
    p.state.creature_draw.push_back(Creature::sylph);  // la rotation tirerait le Zéphyr
    Pcg32Rng rng(1);
    EventLog log;
    State state = p.state;
    REQUIRE(apply(p.board, state, Action::make(BuyCreature{1, 0, Effect::make(PegasusEffect{1, 2, 1})}), rng, log) ==
            ErrorCode::ok);
    CHECK(state.island_owner[2] == 1);
    CHECK(state.last_island_attacker == 1);
    CHECK(state.pending_clear_track == 0);  // les Parques ne menacent rien

    // Zeus ferait tourner les Parques et amènerait le Zéphyr à C, sur Arès, sans pouvoir le racheter :
    // refusé, rien ne change
    const State before = state;
    CHECK(apply(p.board, state, Action::make(ReplaceCreature{1, 1}), rng, log) == ErrorCode::last_island);
    CHECK(state == before);

    // avec de quoi racheter le Zéphyr, la rotation est permise, mais l'oblige à vider la piste
    auto rich = state;
    rich.player(1).gold = 10;
    REQUIRE(apply(p.board, rich, Action::make(ReplaceCreature{1, 1}), rng, log) == ErrorCode::ok);
    CHECK(rich.creature_track[1] == Creature::sylph);
    CHECK(rich.pending_clear_track == 1);
    CHECK(apply(p.board, rich, Action::make(EndTurn{1, 0}), rng, log) == ErrorCode::clear_track_pending);

    REQUIRE(apply(p.board, state, Action::make(EndTurn{1, 0}), rng, log) == ErrorCode::ok);
}

TEST_CASE("dernière île : l'obligation tombe dès que la preuve tient avec ce qui reste sur la piste") {
    // C (3) sur Poséidon a des troupes ; la Chimère pourrait copier Pégase dans la défausse. Une fois la
    // Chimère achetée, la Dryade qui reste ne menace rien : A peut finir son tour sans l'acheter.
    Position p(3, kFive, {{1, God::ares}, {3, God::poseidon}, {2, God::apollo}});
    p.own(1, 1, true);
    p.own(3, 1, true);
    p.own(2, 2);
    p.own(5, 3);
    for (const SeaIndex cell : std::array<SeaIndex, 3>{0, 1, 2}) p.state.fleets[cell] = UnitStack(1, 1);
    p.state.troops[1] = UnitStack(1, 3);
    p.state.troops[5] = UnitStack(3, 1);
    p.state.player(1).gold = 6;  // déplacement 1, Chimère 2, Dryade 3 : le plan existe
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

TEST_CASE("dernière île : Pégase encore sur la piste n'est pas aussi compté dans la défausse") {
    // A (1) sur Zeus pourrait prendre la dernière île de B (2) avec le Pégase de la piste ; C (3), avec des
    // troupes, joue Arès ensuite. Pioche vide, toutes les autres cartes en défausse : vérifier l'effet du
    // Pégase avant de l'acheter ne doit pas le mettre à la fois sur la piste et dans la défausse (sinon la
    // défausse débordait pendant la recherche du plan qui vide la piste).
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
