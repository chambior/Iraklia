// Briques de base : SmallVec, Tagged, états, hasard.

#include <fstream>
#include <numeric>
#include <regex>
#include <set>
#include <sstream>

#include "helpers.hpp"
#include "iraklia/prices.hpp"
#include "iraklia/small_vec.hpp"

using namespace testing_helpers;

TEST_CASE("tailles et propriétés de l'état et des actions") {
    INFO("sizeof(State) = " << sizeof(State));
    CHECK(sizeof(Action) == 64);
    CHECK(alignof(Action) == 64);
    CHECK(sizeof(Event) == 48);
    CHECK(sizeof(State) <= 512);
    CHECK(std::is_trivially_copyable_v<State>);
    CHECK(std::is_trivially_copyable_v<Action>);
    CHECK(std::is_trivially_copyable_v<Event>);
}

TEST_CASE("SmallVec garde l'ordre et zéro les cases libres") {
    SmallVec<std::uint8_t, 4> v{1, 2, 3};
    CHECK(v.size() == 3);
    CHECK(v.front() == 1);
    CHECK(v.back() == 3);
    v.erase(0);
    CHECK(v == SmallVec<std::uint8_t, 4>{2, 3});
    CHECK(v.contains(3));
    CHECK_FALSE(v.contains(1));
    v.pop_front();
    v.push_back(9);
    CHECK(v == SmallVec<std::uint8_t, 4>{3, 9});

    // la représentation en octets est canonique : même contenu, mêmes octets
    SmallVec<std::uint8_t, 4> w{7, 8, 9};
    w.clear();
    w.push_back(3);
    w.push_back(9);
    CHECK(std::memcmp(&v, &w, sizeof v) == 0);
    CHECK(v.capacity() == 4);
    CHECK_FALSE(v.empty());
    w.clear();
    CHECK(w.empty());
    CHECK(w.span().empty());
}

TEST_CASE("Tagged range une charge utile et la restitue") {
    const Action action = Action::make(PlaceBid{3, God::zeus, 7});
    CHECK(action.kind() == ActionKind::place_bid);
    REQUIRE(action.is<PlaceBid>());
    const auto bid = action.get<PlaceBid>();
    CHECK(bid.player == 3);
    CHECK(bid.god == God::zeus);
    CHECK(bid.amount == 7);
    CHECK(action == Action::make(PlaceBid{3, God::zeus, 7}));
    CHECK_FALSE(action == Action::make(PlaceBid{3, God::zeus, 8}));

    const Event event = Event::make(BidPlaced{1, God::ares, 4});
    CHECK(event.is<BidPlaced>());
    CHECK_FALSE(event.is<BidDisplaced>());
    CHECK(event.get<BidPlaced>().amount == 4);
}

TEST_CASE("noms des énumérations") {
    CHECK(to_string(God::poseidon) == "poseidon");
    CHECK(to_string(Creature::polyphemus) == "polyphemus");
    CHECK(to_string(Creature::none) == "none");
    CHECK(to_string(Building::metropolis) == "metropolis");
    CHECK(to_string(Phase::finished) == "finished");
    CHECK(god_from_string("athena") == God::athena);
    CHECK_FALSE(god_from_string("hermes").has_value());
    for (const ErrorCode code : {ErrorCode::ok, ErrorCode::not_implemented, ErrorCode::too_few_players,
                                 ErrorCode::game_finished, ErrorCode::not_offerings_phase,
                                 ErrorCode::god_unavailable, ErrorCode::must_bid_other_god,
                                 ErrorCode::wrong_player, ErrorCode::apollo_is_free,
                                 ErrorCode::bid_too_small, ErrorCode::bid_too_large,
                                 ErrorCode::bid_not_raised, ErrorCode::bid_unaffordable}) {
        CHECK_FALSE(message(code).empty());
    }
}

TEST_CASE("UnitStack range propriétaire et nombre dans un octet") {
    const UnitStack stack(5, 8);
    CHECK(stack.owner() == 5);
    CHECK(stack.count() == 8);
    CHECK_FALSE(stack.empty());
    CHECK(UnitStack().empty());
}

TEST_CASE("Pcg32Rng : reproductible, mélange en vraie permutation, dés équilibrés") {
    Pcg32Rng a(7), b(7), c(8);
    CHECK(a.next() == b.next());
    CHECK_FALSE(Pcg32Rng(7).next() == c.next());

    std::array<std::uint8_t, 10> items{};
    std::iota(items.begin(), items.end(), std::uint8_t{0});
    Pcg32Rng rng(1);
    rng.shuffle(items);
    CHECK(std::set<std::uint8_t>(items.begin(), items.end()).size() == 10);
    CHECK_FALSE(std::is_sorted(items.begin(), items.end()));

    std::array<int, 4> faces{};
    for (int i = 0; i < 6000; ++i) ++faces[rng.die()];
    CHECK(faces[0] > 700);  CHECK(faces[0] < 1300);   // 1/6
    CHECK(faces[1] > 1700); CHECK(faces[1] < 2300);   // 2/6
    CHECK(faces[2] > 1700); CHECK(faces[2] < 2300);   // 2/6
    CHECK(faces[3] > 700);  CHECK(faces[3] < 1300);   // 1/6
}

TEST_CASE("ReplayRng rejoue les permutations et signale les écarts") {
    std::array<std::uint8_t, 3> items{10, 20, 30};
    {
        ReplayRng replay({Draw{Draw::Op::shuffle, {2, 0, 1}, 0}, Draw{Draw::Op::die, {}, 3}});
        replay.shuffle(items);
        CHECK(items == std::array<std::uint8_t, 3>{30, 10, 20});
        CHECK(replay.die() == 3);
        CHECK(replay.exhausted());
        CHECK(replay.ok());
        replay.die();  // plus rien à rejouer
        CHECK_FALSE(replay.ok());
    }
    {
        ReplayRng replay({Draw{Draw::Op::die, {}, 1}});
        replay.shuffle(items);  // on demande un mélange, l'enregistrement a un dé
        CHECK_FALSE(replay.ok());
        CHECK_FALSE(replay.problem().empty());
    }
    {
        ReplayRng replay({Draw{Draw::Op::shuffle, {0, 1}, 0}});
        replay.shuffle(items);  // taille différente
        CHECK_FALSE(replay.ok());
        CHECK(items == std::array<std::uint8_t, 3>{30, 10, 20});
    }
}

TEST_CASE("les prix : la n-ième unité du tour coûte prices[n]") {
    using namespace iraklia::prices;
    CHECK(recruit_cost(kFleet, 0, 1) == 0);
    CHECK(recruit_cost(kFleet, 0, 2) == 1);
    CHECK(recruit_cost(kFleet, 0, 3) == 3);
    CHECK(recruit_cost(kFleet, 0, 4) == 6);
    CHECK(recruit_cost(kFleet, 2, 1) == 2);
    CHECK(recruit_cost(kFleet, 1, 3) == 6);
    CHECK(recruit_cost(kTroop, 0, 4) == 9);
    CHECK(recruit_cost(kTroop, 3, 1) == 4);
    CHECK(recruit_cost(kPriest, 0, 2) == 4);
    CHECK(recruit_cost(kPhilosopher, 1, 1) == 4);
    CHECK(kBuild == 2);
    // au-delà de ce que le tour permet, ou paramètres absurdes : pas de prix
    CHECK_FALSE(recruit_cost(kFleet, 0, 5));
    CHECK_FALSE(recruit_cost(kFleet, 4, 1));
    CHECK_FALSE(recruit_cost(kPriest, 1, 2));
    CHECK_FALSE(recruit_cost(kFleet, -1, 1));
    CHECK_FALSE(recruit_cost(kFleet, 0, 0));
    CHECK_FALSE(recruit_cost(kFleet, 0, -3));
}

TEST_CASE("la fiche des créatures du client suit les cartes du cœur") {
    std::ifstream in(std::filesystem::path(CLIENT_SRC_DIR) / "creature_info.hpp");
    REQUIRE(in.good());
    std::stringstream buffer;
    buffer << in.rdbuf();
    const std::string text = buffer.str();
    const std::regex entry(R"re(\{"(\w+)", "[^"]+", (true|false),)re");
    std::vector<std::string> ids;
    std::set<std::string> figurines;
    for (std::sregex_iterator it(text.begin(), text.end(), entry), end; it != end; ++it) {
        ids.push_back((*it)[1]);
        if ((*it)[2] == "true") figurines.insert((*it)[1]);
    }
    std::vector<std::string> expected;
    for (std::size_t i = 0; i < kCreatureCount; ++i) expected.emplace_back(to_string(static_cast<Creature>(i)));
    CHECK(ids == expected);
    // les figurines d'île et le Kraken (qui a aussi la sienne)
    CHECK(figurines == std::set<std::string>{"minotaur", "medusa", "chiron", "polyphemus", "kraken"});
}
