// Portage de server/tests/test_cycle.py : revenus, piste des créatures, ordre des dieux.

#include "helpers.hpp"
#include "iraklia/cycle.hpp"

using namespace testing_helpers;

namespace {

/// État vide (aucune île) pour tester les briques une à une.
Game bare_game(int players = 5, std::uint16_t cycle = 1) {
    Game game(make_board({{0, 0}, {1, 0}}, {}, {}, players), 0);
    game.state.cycle = cycle;
    game.state.creature_track = {Creature::none, Creature::none, Creature::none};
    game.state.creature_draw.clear();
    for (std::size_t i = 0; i < kCreatureCount; ++i) {
        game.state.creature_draw.push_back(static_cast<Creature>(i));
    }
    game.state.creature_discard.clear();
    return game;
}

using Track = std::array<Creature, 3>;

std::vector<Creature> cards(const State& state) {
    std::vector<Creature> out;
    for (const Creature c : state.creature_track) {
        if (c != Creature::none) out.push_back(c);
    }
    out.insert(out.end(), state.creature_draw.begin(), state.creature_draw.end());
    out.insert(out.end(), state.creature_discard.begin(), state.creature_discard.end());
    return out;
}

std::vector<God> as_vector(const SmallVec<God, 4>& v) { return {v.begin(), v.end()}; }

std::vector<God> all_gods(const GodArrangement& a) {
    auto out = as_vector(a.visible);
    for (const God g : a.hidden) out.push_back(g);
    return sorted(out);
}

const std::vector<God> kMain = sorted(std::vector<God>(kMainGods.begin(), kMainGods.end()));

}  // namespace

// --- revenus ---------------------------------------------------------------------------------

TEST_CASE("chaque joueur démarre avec 2 PO de revenu sur la carte à cinq joueurs") {
    const auto game = start(5, 1);
    for (PlayerId p = 1; p <= 5; ++p) CHECK(income(game.board, game.state, p) == 2);
}

TEST_CASE("le revenu compte îles, prospérité et commerce maritime") {
    Game game(make_board({{0, 0}, {1, 0}, {2, 0}}, {{1, {{5, 5}}}, {2, {{6, 6}}}}, {{1, 2, 0}}, 3,
                         /*horns=*/{{2, 0}}),
              0);
    game.state.island_owner[1] = 1;
    game.state.island_owner[2] = 2;
    game.state.extra_prosperity[1] = 2;
    CHECK(income(game.board, game.state, 1) == 0 + 2 + 1);  // île 1 (0 corne + 2 marqueurs) + commerce
    CHECK(income(game.board, game.state, 2) == 0);
    CHECK(income(game.board, game.state, 3) == 0);
}

// --- piste des créatures ---------------------------------------------------------------------

TEST_CASE("la piste grandit pendant les trois premiers cycles") {
    auto game = bare_game(5, 1);
    Pcg32Rng rng(0);
    refresh_creatures(game.state, rng, false);
    CHECK(game.state.creature_track[0] != Creature::none);
    CHECK(game.state.creature_track[1] == Creature::none);
    CHECK(game.state.creature_track[2] == Creature::none);

    const Creature first = game.state.creature_track[0];
    game.state.cycle = 2;
    refresh_creatures(game.state, rng, false);
    // la carte non utilisée glisse d'une case, une nouvelle prend la case à 4 PO
    CHECK(game.state.creature_track[1] == first);
    CHECK(game.state.creature_track[0] != Creature::none);
    CHECK(game.state.creature_track[0] != first);
    CHECK(game.state.creature_track[2] == Creature::none);

    game.state.cycle = 3;
    refresh_creatures(game.state, rng, false);
    for (const Creature c : game.state.creature_track) CHECK(c != Creature::none);
}

TEST_CASE("deuxième cycle après que la première créature a servi") {
    auto game = bare_game(5, 1);
    Pcg32Rng rng(0);
    refresh_creatures(game.state, rng, false);
    game.state.cycle = 2;
    game.state.creature_track = {Creature::none, Creature::none, Creature::none};
    refresh_creatures(game.state, rng, false);
    CHECK(game.state.creature_track[0] != Creature::none);
    CHECK(game.state.creature_track[1] != Creature::none);
    CHECK(game.state.creature_track[2] == Creature::none);
}

TEST_CASE("la créature la moins chère inutilisée est défaussée et les autres glissent") {
    auto game = bare_game(5, 5);
    game.state.creature_track = {Creature::siren, Creature::pegasus, Creature::giant};
    game.state.creature_draw.clear();
    game.state.creature_draw.push_back(Creature::sphinx);
    Pcg32Rng rng(0);
    refresh_creatures(game.state, rng, false);
    CHECK(game.state.creature_discard == SmallVec<Creature, kCreatureCount>{Creature::giant});
    CHECK(game.state.creature_track == Track{Creature::sphinx, Creature::siren, Creature::pegasus});
}

TEST_CASE("exemple du livret : un trou, puis tassement") {
    // Cycle précédent : la créature à 3 PO a été prise ; Minotaure (2 PO) défaussé, Pégase glisse.
    auto game = bare_game(5, 5);
    game.state.creature_track = {Creature::pegasus, Creature::none, Creature::minotaur};
    game.state.creature_draw.clear();
    game.state.creature_draw.push_back(Creature::kraken);
    game.state.creature_draw.push_back(Creature::dryad);
    Pcg32Rng rng(0);
    refresh_creatures(game.state, rng, false);
    CHECK(game.state.creature_track == Track{Creature::kraken, Creature::dryad, Creature::pegasus});
    CHECK(game.state.creature_discard == SmallVec<Creature, kCreatureCount>{Creature::minotaur});
}

TEST_CASE("une pioche vide remélange la défausse") {
    auto game = bare_game(5, 5);
    game.state.creature_track = {Creature::none, Creature::none, Creature::chiron};
    game.state.creature_draw.clear();
    game.state.creature_discard.clear();
    game.state.creature_discard.push_back(Creature::satyr);
    game.state.creature_discard.push_back(Creature::harpy);
    Pcg32Rng rng(0);
    refresh_creatures(game.state, rng, false);
    CHECK(sorted(cards(game.state)) == sorted(std::vector{Creature::chiron, Creature::satyr, Creature::harpy}));
    for (const Creature c : game.state.creature_track) CHECK(c != Creature::none);
}

TEST_CASE("1.0.8 : la piste se complète de la case la moins chère vers la plus chère") {
    // Même départ que l'exemple du livret : la première carte piochée va à 3 PO, la suivante à 4 PO.
    auto game = bare_game(5, 5);
    game.state.creature_track = {Creature::pegasus, Creature::none, Creature::minotaur};
    game.state.creature_draw.clear();
    game.state.creature_draw.push_back(Creature::kraken);
    game.state.creature_draw.push_back(Creature::dryad);
    Pcg32Rng rng(0);
    refresh_creatures(game.state, rng, true);
    CHECK(game.state.creature_track == Track{Creature::dryad, Creature::kraken, Creature::pegasus});
    CHECK(game.state.creature_discard == SmallVec<Creature, kCreatureCount>{Creature::minotaur});
}

TEST_CASE("1.0.8 : la dernière carte de la pioche va à la case la moins chère, le remélange à la plus chère") {
    auto game = bare_game(5, 5);
    game.state.creature_track = {Creature::none, Creature::pegasus, Creature::chiron};
    game.state.creature_draw.clear();
    game.state.creature_draw.push_back(Creature::sphinx);
    game.state.creature_discard.clear();
    game.state.creature_discard.push_back(Creature::satyr);
    Pcg32Rng rng(0);
    refresh_creatures(game.state, rng, true);
    // Chiron (2 PO) est défaussé puis remélangé avec le Satyre : l'un des deux arrive à 4 PO.
    CHECK(game.state.creature_track[1] == Creature::sphinx);
    CHECK((game.state.creature_track[0] == Creature::satyr || game.state.creature_track[0] == Creature::chiron));
    CHECK(game.state.creature_track[2] == Creature::pegasus);
}

TEST_CASE("1.0.8 : au deuxième cycle, deux cartes posées à 3 puis 4 PO") {
    auto game = bare_game(5, 2);
    game.state.creature_track = {Creature::none, Creature::none, Creature::none};
    game.state.creature_draw.clear();
    game.state.creature_draw.push_back(Creature::griffin);
    game.state.creature_draw.push_back(Creature::cyclops);
    Pcg32Rng rng(0);
    refresh_creatures(game.state, rng, true);
    CHECK(game.state.creature_track == Track{Creature::cyclops, Creature::griffin, Creature::none});
}

// --- ordre des dieux -------------------------------------------------------------------------

TEST_CASE("à cinq joueurs les quatre dieux sont visibles") {
    Pcg32Rng rng(3);
    const auto a = arrange_gods(1, 5, {}, {}, rng);
    CHECK(sorted(as_vector(a.visible)) == kMain);
    CHECK(a.hidden.empty());
}

TEST_CASE("à quatre joueurs le dieu caché ouvre le cycle suivant") {
    Pcg32Rng rng(3);
    const auto first = arrange_gods(1, 4, {}, {}, rng);
    CHECK(first.visible.size() == 3);
    CHECK(first.hidden.size() == 1);
    Pcg32Rng other(4);
    const auto next = arrange_gods(2, 4, first.visible, first.hidden, other);
    CHECK(next.visible[0] == first.hidden[0]);
    CHECK(all_gods(next) == kMain);
    CHECK(next.visible.size() == 3);
    CHECK(next.hidden.size() == 1);
}

TEST_CASE("à trois joueurs les paires alternent puis sont retirées au sort") {
    Pcg32Rng rng(3);
    const auto first = arrange_gods(1, 3, {}, {}, rng);
    CHECK(first.visible.size() == 2);
    CHECK(first.hidden.size() == 2);
    Pcg32Rng r9(9);
    const auto second = arrange_gods(2, 3, first.visible, first.hidden, r9);
    CHECK(second.visible == first.hidden);
    CHECK(second.hidden == first.visible);
    Pcg32Rng r5(5);
    const auto third = arrange_gods(3, 3, second.visible, second.hidden, r5);
    CHECK(all_gods(third) == kMain);
}

TEST_CASE("à deux joueurs on utilise la rotation à quatre") {
    Pcg32Rng rng(0);
    const auto first = arrange_gods(1, 2, {}, {}, rng);
    CHECK(first.visible.size() == 3);
    CHECK(first.hidden.size() == 1);
    Pcg32Rng other(1);
    const auto next = arrange_gods(2, 2, first.visible, first.hidden, other);
    CHECK(next.visible[0] == first.hidden[0]);  // le dieu caché ouvre le cycle suivant
    CHECK(all_gods(next) == kMain);
}

TEST_CASE("coût des offrandes : les Prêtres rabattent, jamais sous 1 PO par offrande") {
    PlayerState player{20, 1, 0};
    const std::array<std::uint8_t, 2> two{3, 4};
    CHECK(offerings_cost(player, two) == 6);  // 7 PO − 1 pour la totalité
    player.priests = 9;
    CHECK(offerings_cost(player, two) == 2);  // au moins 1 PO par offrande
    CHECK(offerings_cost(player, {}) == 0);
    player.priests = 1;
    const std::array<std::uint8_t, 1> one{5};
    CHECK(offerings_cost(player, one) == offering_cost(player, 5));
    CHECK(offering_cost(PlayerState{7, 0, 0}, 5) == 5);
    CHECK(offering_cost(PlayerState{7, 2, 0}, 5) == 3);
    CHECK(offering_cost(PlayerState{7, 9, 0}, 5) == 1);
}
