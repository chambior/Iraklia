// Les bots et l'arène : les parties vont à leur terme, sont reproductibles, et l'évaluation
// donne un sens aux scores.

#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstring>
#include <sstream>
#include <fstream>
#include <filesystem>
#include <memory>
#include <vector>

#include "iraklia/bots/arena.hpp"
#include "iraklia/bots/evaluation.hpp"
#include "iraklia/bots/features.hpp"
#include "iraklia/bots/moves.hpp"
#include "iraklia/bots/offerings.hpp"
#include "iraklia/bots/replay.hpp"
#include "iraklia/bots/value_net.hpp"
#include "iraklia/bots/view.hpp"
#include "iraklia/engine.hpp"
#include "iraklia/json_io.hpp"
#include "iraklia/legal.hpp"
#include "iraklia/sink.hpp"

using namespace iraklia;
using namespace iraklia::bots;

namespace {

Board board_for(unsigned players) {
    auto board = load_board(std::filesystem::path(MAPS_DIR) / (std::to_string(players) + "p.json"));
    REQUIRE(board.has_value());
    return *board;
}

std::vector<std::unique_ptr<Bot>> seats(unsigned players, std::string_view first, std::string_view others) {
    std::vector<std::unique_ptr<Bot>> out;
    for (unsigned i = 0; i < players; ++i) out.push_back(make_bot(i == 0 ? first : others));
    return out;
}

}  // namespace

TEST_CASE("les bots connus se fabriquent, les autres non", "[bots]") {
    for (const std::string_view name : bot_names()) {
        const auto bot = make_bot(name);
        REQUIRE(bot);
        REQUIRE(bot->name() == name);
    }
    REQUIRE(make_bot("inconnu") == nullptr);
    REQUIRE(make_bot("beam:3:2"));
    REQUIRE(make_bot("beam:3:2:4"));
    REQUIRE(make_bot("beam:3:2:0"));
    REQUIRE(make_bot("beam:3:2:4:2:2"));
    REQUIRE(make_bot("beam:3:2:4:0:0:3"));
    REQUIRE(make_bot("look"));
    REQUIRE(make_bot("plan"));
    REQUIRE(make_bot("plan:5000"));
    REQUIRE(make_bot("plan:5000:7"));
    REQUIRE(make_bot("plan:5000:15"));
    REQUIRE(make_bot("plan:5000:31"));
    REQUIRE(make_bot("plan:5000:127"));
    REQUIRE(make_bot("plan:5000:11:3:3"));
    REQUIRE(make_bot("plan:5000:11:3:3:4"));
    for (const char* bad : {"plan:", "plan:x", "plan:5000:0", "plan:5000:256", "plan:5000:11:3", "plan:5000:11:3:0", "plan:5000:11:3:3:0", "plan:5000:3:1"}) {
        INFO(bad);
        REQUIRE(make_bot(bad) == nullptr);
    }
    for (const char* bad : {"beam:", "beam:3", "beam:0:2", "beam:3:0", "beam:a:b", "beam:3:2x", "beam:3:2:4:1", "beam:3:2:", "beam:3:2:x",
                            "beam:3:2:4:2:0", "beam:3:2:4:0:0:0", "beam:3:2:4:0:0:1:1"}) {
        INFO(bad);
        REQUIRE(make_bot(bad) == nullptr);
    }
}

TEST_CASE("les poids se sauvent et se relisent, et un bot peut les prendre d'un fichier", "[bots][evaluation]") {
    Weights weights;
    for (std::size_t i = 0; i < Weights::kCount; ++i) weights.at(i) = 1.0 + 0.25 * static_cast<double>(i);
    const auto file = std::filesystem::temp_directory_path() / "iraklia-test-weights.json";
    REQUIRE(save_weights(file, weights).has_value());
    const auto loaded = load_weights(file);
    REQUIRE(loaded.has_value());
    for (std::size_t i = 0; i < Weights::kCount; ++i) REQUIRE(loaded->at(i) == weights.at(i));
    REQUIRE(make_bot("heuristic@" + file.string()));
    REQUIRE(make_bot("beam:2:2@" + file.string()));

    {  // un poids absent garde sa valeur par défaut
        std::ofstream(file) << R"({"island": 9.5})";
        const auto partial = load_weights(file);
        REQUIRE(partial.has_value());
        REQUIRE(partial->island == 9.5);
        REQUIRE(partial->metropolis == Weights{}.metropolis);
    }
    {  // fichier invalide, poids non numérique, fichier absent
        std::ofstream(file) << "pas du json";
        REQUIRE_FALSE(load_weights(file).has_value());
        std::ofstream(file) << R"({"island": "beaucoup"})";
        REQUIRE_FALSE(load_weights(file).has_value());
        REQUIRE(make_bot("heuristic@" + file.string()) == nullptr);
    }
    std::filesystem::remove(file);
    REQUIRE_FALSE(load_weights(file).has_value());
    REQUIRE(make_bot("random@" + file.string()) == nullptr);
    REQUIRE_FALSE(save_weights(std::filesystem::temp_directory_path() / "dossier-inexistant" / "w.json", weights).has_value());
}

TEST_CASE("les poids réglés par auto-jeu battent ceux écrits à la main", "[bots]") {
    // mesuré : ≈ 79 % à 2 joueurs (tuned-v3 contre tuned-v1) ; on joue 300 parties, sièges alternés
    const Board board = board_for(2);
    const std::string tuned = "heuristic@" + (std::filesystem::path(WEIGHTS_DIR) / "tuned-v3.json").string();
    const std::string reference = "heuristic@" + (std::filesystem::path(WEIGHTS_DIR) / "tuned-v1.json").string();
    REQUIRE(make_bot(tuned));
    unsigned wins = 0;
    constexpr unsigned kGames = 300;
    for (std::uint64_t seed = 1; seed <= kGames; ++seed) {
        const bool first = seed % 2 == 0;
        std::vector<std::unique_ptr<Bot>> bots;
        bots.push_back(make_bot(first ? tuned : reference));
        bots.push_back(make_bot(first ? reference : tuned));
        const GameResult result = play_game(board, bots, seed, 20000);
        REQUIRE(result.finished);
        if ((result.winners & (first ? 1U : 2U)) != 0) ++wins;
    }
    REQUIRE(wins * 100 >= kGames * 53);
}

TEST_CASE("bot plan (petit budget, toutes les options) : parties menées à leur terme", "[bots][plan]") {
    for (unsigned players = 2; players <= 5; ++players) {
        const Board board = board_for(players);
        const auto bots = seats(players, "plan:3000:31", "look");
        for (std::uint64_t seed = 1; seed <= 2; ++seed) {
            const GameResult result = play_game(board, bots, seed, 20000);
            INFO(players << " joueurs, graine " << seed);
            REQUIRE_FALSE(result.failed);
            REQUIRE(result.finished);
        }
    }
}

TEST_CASE("une flotte arrivée dans le tour ne repart pas (bots look et plan)", "[bots][moves]") {
    // Le bot « plan » refait la liste des coups dans sa recherche : la garde doit y être aussi (partie test
    // 1.0.8 à 5 joueurs : deux flottes recrutées, déplacées de 3 cases, puis l'une redéplacée de 2).
    unsigned moves = 0;
    for (const unsigned players : {2U, 3U}) {
        const Board board = board_for(players);
        const auto bots = seats(players, "plan:3000:43", "look");
        for (std::uint64_t seed = 1; seed <= 3; ++seed) {
            Pcg32Rng rng(seed), thinking(seed + 100);
            NullSink sink;
            auto created = new_game(board, rng, sink);
            REQUIRE(created.has_value());
            State state = *created;
            std::array<unsigned, kMaxSea> arrived{};
            std::tuple<unsigned, PlayerId, unsigned> turn{};
            for (unsigned count = 0; state.phase != Phase::finished && count < 4000; ++count) {
                const PlayerId me = current_player(state);
                const Action action = bots[me - 1U]->choose(board, state, thinking);
                if (action.kind() == ActionKind::move_fleets && state.phase == Phase::actions) {
                    const auto now = std::tuple<unsigned, PlayerId, unsigned>{state.cycle, me, state.action_cursor};
                    if (now != turn) {
                        arrived.fill(0);
                        turn = now;
                    }
                    const MoveFleets move = action.get<MoveFleets>();
                    INFO(players << " joueurs, graine " << seed << ", cycle " << state.cycle << ", joueur " << int(me));
                    CHECK(move.count + arrived[move.origin] <= state.fleets[move.origin].count());
                    arrived[move.steps[move.steps.size() - 1].to] += move.count;
                    ++moves;
                }
                REQUIRE(apply(board, state, action, rng, sink) == ErrorCode::ok);
            }
        }
    }
    CHECK(moves > 20);
}

TEST_CASE("chaque bot mène des parties à leur terme à 2, 3, 4 et 5 joueurs", "[bots]") {
    for (unsigned players = 2; players <= 5; ++players) {
        const Board board = board_for(players);
        for (const std::string_view name : bot_names()) {
            const auto bots = seats(players, name, name);
            for (std::uint64_t seed = 1; seed <= 12; ++seed) {
                const GameResult result = play_game(board, bots, seed, 20000);
                INFO(name << ", " << players << " joueurs, graine " << seed);
                REQUIRE_FALSE(result.failed);
                REQUIRE(result.finished);
                REQUIRE(result.winners != 0);
                REQUIRE(result.winners < (1U << players));
            }
        }
    }
}

TEST_CASE("une partie dépend de sa graine et d'elle seule", "[bots]") {
    const Board board = board_for(4);
    const auto bots = seats(4, "heuristic", "random");
    const GameResult first = play_game(board, bots, 7, 20000);
    const GameResult again = play_game(board, bots, 7, 20000);
    REQUIRE(first.winners == again.winners);
    REQUIRE(first.actions == again.actions);
    REQUIRE(first.cycles == again.cycles);
    bool differs = false;
    for (std::uint64_t seed = 8; seed < 20 && !differs; ++seed) {
        const GameResult other = play_game(board, bots, seed, 20000);
        differs = other.actions != first.actions || other.winners != first.winners;
    }
    REQUIRE(differs);
}

TEST_CASE("la limite d'actions arrête une partie sans la déclarer finie", "[bots]") {
    const Board board = board_for(3);
    const auto bots = seats(3, "random", "random");
    const GameResult result = play_game(board, bots, 1, 10);
    REQUIRE_FALSE(result.finished);
    REQUIRE_FALSE(result.failed);
    REQUIRE(result.actions == 10);
}

TEST_CASE("l'heuristique bat nettement le hasard", "[bots]") {
    // À 2 joueurs le hasard gagne ~4 % des parties : 60 % de victoires sur 100 parties laisse une
    // marge énorme, un échec ici veut dire que l'évaluation ou le bot est cassé.
    const Board board = board_for(2);
    unsigned wins = 0;
    for (std::uint64_t seed = 1; seed <= 100; ++seed) {
        std::vector<std::unique_ptr<Bot>> bots;
        const bool first = seed % 2 == 0;  // on alterne les sièges
        bots.push_back(make_bot(first ? "heuristic" : "random"));
        bots.push_back(make_bot(first ? "random" : "heuristic"));
        const GameResult result = play_game(board, bots, seed, 20000);
        REQUIRE(result.finished);
        const unsigned heuristic_bit = first ? 1U : 2U;
        if ((result.winners & heuristic_bit) != 0) ++wins;
    }
    REQUIRE(wins >= 60);
}

TEST_CASE("la recherche en faisceau bat l'heuristique à un coup", "[bots]") {
    // mesuré : ≈ 57 % avant que les mises gardent l'or du coup décisif (`reserve`) ; depuis, l'heuristique
    // mise bien mieux et l'écart tombe à ≈ 51 % (arène, 2000 parties). La recherche ne doit pas faire pire.
    const Board board = board_for(2);
    unsigned wins = 0;
    constexpr unsigned kGames = 300;
    for (std::uint64_t seed = 1; seed <= kGames; ++seed) {
        const bool first = seed % 2 == 0;
        std::vector<std::unique_ptr<Bot>> bots;
        bots.push_back(make_bot(first ? "beam" : "heuristic"));
        bots.push_back(make_bot(first ? "heuristic" : "beam"));
        const GameResult result = play_game(board, bots, seed, 20000);
        REQUIRE(result.finished);
        if ((result.winners & (first ? 1U : 2U)) != 0) ++wins;
    }
    REQUIRE(wins * 100 >= kGames * 44);
}

TEST_CASE("l'évaluation : début de partie symétrique, victoire hors de portée", "[bots][evaluation]") {
    const Board board = board_for(4);
    Pcg32Rng rng(3);
    NullSink sink;
    auto created = new_game(board, rng, sink);
    REQUIRE(created.has_value());
    State state = *created;

    const Evaluation start = evaluate(board, state);
    for (unsigned player = 1; player <= 4; ++player) {
        REQUIRE(start.score[player - 1U] > 0);
        REQUIRE(start.score[player - 1U] < kWinScore);
    }
    // l'avantage est un écart : la somme des avantages sur les joueurs vaut zéro
    double total = 0;
    for (PlayerId player = 1; player <= 4; ++player) total += advantage(start, player, 4);
    REQUIRE(std::abs(total) < 1e-9);

    // une partie finie : les vainqueurs passent devant tout le monde
    state.phase = Phase::finished;
    state.winners = 0b0100;
    const Evaluation end = evaluate(board, state);
    REQUIRE(end.score[2] >= kWinScore);
    for (const unsigned other : {0U, 1U, 3U}) REQUIRE(end.score[other] < kWinScore);
    REQUIRE(advantage(end, 3, 4) > advantage(end, 1, 4));
}

TEST_CASE("les offrandes : ce que chaque dieu permet, à soi et aux autres", "[bots][offerings]") {
    const Board board = board_for(4);
    Pcg32Rng rng(5);
    NullSink sink;
    auto created = new_game(board, rng, sink);
    REQUIRE(created.has_value());
    const State start = *created;
    const Weights weights;

    // au début, aucun dieu ne donne de Métropole
    for (const God god : {God::apollo, God::poseidon, God::ares, God::zeus, God::athena}) {
        REQUIRE(metropolises_with(board, start, 1, god) == 0);
    }

    // 3 types de bâtiments (Port, Forteresse, Temple) et 5 PO : l'Université manquante, donc Athéna
    State state = start;
    state.player(1).gold = 5;
    std::size_t placed = 0;
    for (const IslandId island : board.island_ids) {
        if (placed == 3) break;
        state.island_owner[island] = 1;
        state.buildings[island][0] = placed == 0 ? Building::port : placed == 1 ? Building::fortress : Building::temple;
        ++placed;
    }
    REQUIRE(metropolises_with(board, state, 1, God::athena) == 1);
    REQUIRE(metropolises_with(board, state, 1, God::zeus) == 0);   // le Temple, elle l'a déjà
    REQUIRE(metropolises_with(board, state, 2, God::athena) == 0);
    state.player(1).gold = 1;  // construire coûte 2 PO
    REQUIRE(metropolises_with(board, state, 1, God::athena) == 0);

    // le 4e Philosophe : gratuit avec Athéna s'il y en a déjà 3 ; 4 PO pour en prendre 2
    state = start;
    state.player(1).philosophers = 3;
    REQUIRE(metropolises_with(board, state, 1, God::athena) == 1);
    state.player(1).philosophers = 2;
    state.player(1).gold = 3;
    REQUIRE(metropolises_with(board, state, 1, God::athena) == 0);
    state.player(1).gold = 4;
    REQUIRE(metropolises_with(board, state, 1, God::athena) == 1);

    // Athéna vaut bien plus quand elle donne une Métropole, et on la prive aussi à l'adversaire
    State ready = start;
    ready.player(1).philosophers = 3;
    const double with = god_value(board, ready, 1, God::athena, weights);
    const double without = god_value(board, start, 1, God::athena, weights);
    REQUIRE(with > without + weights.metropolis * 0.9);
    const double denied = god_value(board, ready, 2, God::athena, weights);  // le joueur 2 en prive le joueur 1
    REQUIRE(denied > god_value(board, start, 2, God::athena, weights) + 0.4 * weights.metropolis);

    // une mise coûte : à valeur égale, la moins chère passe devant ; Apollon est gratuit
    const PlaceBid cheap{.player = 1, .god = God::zeus, .amount = 1};
    const PlaceBid dear{.player = 1, .god = God::zeus, .amount = 5};
    REQUIRE(bid_score(board, start, cheap, weights) != bid_score(board, start, dear, weights));
    const PlaceBid apollo{.player = 1, .god = God::apollo, .amount = 0};
    REQUIRE(bid_score(board, start, apollo, weights) == god_value(board, start, 1, God::apollo, weights));
}

TEST_CASE("les mises à 2 joueurs : bloquer la victoire, garder l'or, ne pas se surenchérir", "[bots][offerings]") {
    // Remarques d'une partie contre un humain (docs/bots.md) : le bot lui a laissé les deux dieux des
    // deux bâtiments qui lui manquaient, s'est surenchéri, et a misé l'or de son coup décisif.
    const Board board = board_for(2);
    Pcg32Rng rng(3);
    NullSink sink;
    auto created = new_game(board, rng, sink);
    REQUIRE(created.has_value());
    const State start = *created;
    Weights weights;
    Weights blind = weights;
    blind.blocking = 0.0;
    blind.reserve = 0.0;

    // Le joueur 2 a 2 Métropoles (il en faut 3 à 2 joueurs), une Forteresse et une Université : il lui
    // manque le Port et le Temple, donc Poséidon ET Zeus (ses deux pions). 8 PO.
    State state = start;
    const std::array<Building, 4> built{Building::metropolis, Building::metropolis, Building::fortress,
                                        Building::university};
    std::size_t placed = 0;
    for (const IslandId island : board.island_ids) {
        if (placed == built.size()) break;
        if (state.island_owner[island] == 1) continue;
        state.island_owner[island] = 2;
        state.buildings[island][0] = built[placed++];
    }
    REQUIRE(placed == built.size());
    state.player(2).gold = 8;
    state.player(1).gold = 10;
    REQUIRE(metropolises_with(board, state, 2, God::poseidon) == 0);  // un seul dieu ne suffit pas

    // chacun des deux dieux devient une menace de victoire à bloquer
    for (const God god : {God::poseidon, God::zeus}) {
        REQUIRE(god_value(board, state, 1, god, weights) > god_value(board, state, 1, god, blind) + weights.metropolis);
    }
    // la mise doit être hors de sa portée : avec 8 PO, il paie 3 de mise + 5 (Port, Temple, l'autre dieu)
    const auto score = [&](std::uint8_t amount) {
        return bid_score(board, state, PlaceBid{.player = 1, .god = God::poseidon, .amount = amount}, weights);
    };
    REQUIRE(score(3) > score(1));
    REQUIRE(score(3) > score(2));

    // se surenchérir avec un pion libre : jamais ; avec le pion qu'on vient de déloger : permis
    State bidding = start;
    bidding.bids[static_cast<std::size_t>(God::athena)] = Bid{1, 2};
    const PlaceBid over{.player = 1, .god = God::athena, .amount = 3};
    REQUIRE(bid_score(board, bidding, over, weights) < -1e6);
    REQUIRE(bid_score(board, bidding, over, blind) > -1e6);
    bidding.displaced = Displaced{1, God::zeus, 2};
    REQUIRE(bid_score(board, bidding, over, weights) > -1e6);

    // garder l'or du coup décisif : 3 types sur 4 et 4 PO ; miser 3 sur Athéna ne laisse plus de quoi
    // construire l'Université, la Métropole ne compte plus
    State ready = start;
    placed = 0;
    for (const IslandId island : board.island_ids) {
        if (placed == 3) break;
        if (state.island_owner[island] == 2) continue;
        ready.island_owner[island] = 1;
        ready.buildings[island][0] = placed == 0 ? Building::port : placed == 1 ? Building::fortress : Building::temple;
        ++placed;
    }
    ready.player(1).gold = 4;
    const auto athena = [&](std::uint8_t amount, const Weights& w) {
        return bid_score(board, ready, PlaceBid{.player = 1, .god = God::athena, .amount = amount}, w);
    };
    REQUIRE(athena(3, blind) > athena(3, weights) + 0.3 * weights.metropolis);
    REQUIRE(athena(1, weights) > athena(3, weights) + 0.3 * weights.metropolis);
}

TEST_CASE("rotation de la piste (Zeus) : coups légaux, rotations jouées, jamais sans or", "[bots][rotation]") {
    // Le bot `rotation` décide seul de faire tourner la piste (arrêt optimal sur la pioche) : ses coups
    // restent légaux, il tourne parfois, et jamais quand il n'a plus de quoi payer.
    Weights weights;
    weights.rotation = 1.0;
    unsigned rotations = 0;
    for (const unsigned players : {2U, 4U}) {
        const Board board = board_for(players);
        std::vector<std::unique_ptr<Bot>> bots;
        for (unsigned i = 0; i < players; ++i) bots.push_back(make_beam_bot(3, 3, weights, 0, nullptr));
        Pcg32Rng rng(21 + players), thinking(5);
        NullSink sink;
        auto created = new_game(board, rng, sink);
        REQUIRE(created.has_value());
        State state = *created;
        for (unsigned count = 0; state.phase != Phase::finished && count < 1500; ++count) {
            const PlayerId player = current_player(state);
            const Action action = bots[player - 1U]->choose(board, state, thinking);
            if (action.kind() == ActionKind::replace_creature) {
                ++rotations;
                CHECK(state.player(player).gold >= 1);
            }
            REQUIRE(apply(board, state, action, rng, sink) == ErrorCode::ok);
        }
    }
    CHECK(rotations > 0);
}

TEST_CASE("veto : coups légaux, surenchères de blocage jouées", "[bots][veto]") {
    // Le bot `veto` surenchérit au minimum sur le dieu d'un adversaire quand le laisser jouer coûte plus
    // que toutes ses PO : ses mises restent légales, et il en joue au moins une sur une partie.
    Weights weights;
    weights.veto = 1.0;
    unsigned vetoes = 0;
    for (const unsigned players : {2U, 3U}) {
        const Board board = board_for(players);
        std::vector<std::unique_ptr<Bot>> bots;
        for (unsigned i = 0; i < players; ++i) bots.push_back(make_beam_bot(3, 3, weights, 0, nullptr));
        Pcg32Rng rng(31 + players), thinking(7);
        NullSink sink;
        auto created = new_game(board, rng, sink);
        REQUIRE(created.has_value());
        State state = *created;
        for (unsigned count = 0; state.phase != Phase::finished && count < 1500; ++count) {
            const PlayerId player = current_player(state);
            const Action action = bots[player - 1U]->choose(board, state, thinking);
            if (action.kind() == ActionKind::place_bid) {
                const PlaceBid bid = action.get<PlaceBid>();
                const Bid& held = state.bids[static_cast<std::size_t>(bid.god)];
                if (bid.god != God::apollo && held.player != 0 && held.player != player && bid.amount == held.amount + 1U) ++vetoes;
            }
            REQUIRE(apply(board, state, action, rng, sink) == ErrorCode::ok);
        }
    }
    CHECK(vetoes > 0);
}

TEST_CASE("Polyphème : les poussées qui coincent les flottes adverses", "[bots][moves]") {
    // Le cœur repousse chaque flotte vers la première case libre ; les bots cherchent en plus l'ordre et
    // les cases qui détruisent le plus de flottes adverses. Sur des positions de parties au hasard, avec
    // Polyphème posé sur la piste : chaque variante ajoutée est légale et détruit au moins autant.
    const auto enemy_fleets = [](const State& s, PlayerId me) {
        unsigned n = 0;
        for (const UnitStack& stack : s.fleets) n += !stack.empty() && stack.owner() != me ? stack.count() : 0U;
        return n;
    };
    unsigned added = 0, better = 0;
    for (const unsigned players : {2U, 4U, 5U}) {
        const Board board = board_for(players);
        auto bots = seats(players, "random", "random");
        Pcg32Rng rng(11 + players), thinking(3);
        NullSink sink;
        auto created = new_game(board, rng, sink);
        REQUIRE(created.has_value());
        State state = *created;
        ActionList moves;
        for (unsigned count = 0; state.phase != Phase::finished && count < 2000; ++count) {
            if (state.phase == Phase::actions && state.battle.kind == BattleKind::none) {
                State probe = state;
                const PlayerId me = current_player(probe);
                // Le Polyphème posé sur la piste est pris dans la défausse ou la pioche, la carte qu'il remplace y
                // retourne : un Polyphème fabriqué ferait une carte de trop (la défausse pleine déborderait).
                const Creature displaced = probe.creature_track[0];
                const auto take_polyphemus = [&](SmallVec<Creature, kCreatureCount>& pile) {
                    for (std::size_t i = 0; i < pile.size(); ++i) {
                        if (pile[i] != Creature::polyphemus) continue;
                        if (displaced == Creature::none) pile.erase(i);
                        else pile[i] = displaced;
                        return true;
                    }
                    return false;
                };
                const bool found = displaced == Creature::polyphemus || take_polyphemus(probe.creature_discard) ||
                                   take_polyphemus(probe.creature_draw);
                if (found) {
                    probe.creature_track[0] = Creature::polyphemus;
                    // `bot_actions` retire Minotaure et Chiron posés chez un adversaire : hors de la piste ici, la
                    // liste du bot ne fait qu'ajouter les meilleurs Polyphème.
                    for (Creature& card : probe.creature_track)
                        if (card == Creature::minotaur || card == Creature::chiron || card == Creature::chimera) card = Creature::none;
                    probe.player(me).gold = 30;
                    legal_actions(board, probe, moves);
                    const std::size_t plain_count = moves.size();
                    std::vector<unsigned> plain_best(kMaxIslands, 0);
                    for (const Action& a : moves) {
                        if (a.kind() != ActionKind::buy_creature) continue;
                        const BuyCreature buy = a.get<BuyCreature>();
                        if (buy.effect.kind() != EffectKind::polyphemus) continue;
                        State after = probe;
                        Pcg32Rng dice(1);
                        REQUIRE(apply(board, after, a, dice, sink) == ErrorCode::ok);
                        const IslandId island = buy.effect.get<PolyphemusEffect>().island;
                        plain_best[island] = enemy_fleets(probe, me) - enemy_fleets(after, me);
                    }
                    bot_actions(board, probe, moves);
                    REQUIRE(moves.size() >= plain_count);
                    for (std::size_t i = plain_count; i < moves.size(); ++i) {
                        const BuyCreature buy = moves[i].get<BuyCreature>();
                        State after = probe;
                        Pcg32Rng dice(1);
                        REQUIRE(apply(board, after, moves[i], dice, sink) == ErrorCode::ok);
                        const unsigned killed = enemy_fleets(probe, me) - enemy_fleets(after, me);
                        const IslandId island = buy.effect.get<PolyphemusEffect>().island;
                        CHECK(killed >= plain_best[island]);
                        ++added;
                        better += killed > plain_best[island] ? 1U : 0U;
                    }
                }
            }
            const Action action = bots[current_player(state) - 1U]->choose(board, state, thinking);
            REQUIRE(apply(board, state, action, rng, sink) == ErrorCode::ok);
        }
    }
    CHECK(added > 0);
    CHECK(better > 0);
}

TEST_CASE("garder l'or du coup décisif fait mieux miser", "[bots][offerings]") {
    // mesuré : ≈ 74 % à 2 joueurs (arène, 4000 parties, poids par défaut)
    const Board board = board_for(2);
    Weights keep;
    Weights spend = keep;
    spend.reserve = 0.0;
    unsigned wins = 0;
    constexpr unsigned kGames = 300;
    for (std::uint64_t seed = 1; seed <= kGames; ++seed) {
        const bool first = seed % 2 == 0;
        std::vector<std::unique_ptr<Bot>> bots;
        bots.push_back(make_heuristic_bot(first ? keep : spend));
        bots.push_back(make_heuristic_bot(first ? spend : keep));
        const GameResult result = play_game(board, bots, seed, 20000);
        REQUIRE(result.finished);
        if ((result.winners & (first ? 1U : 2U)) != 0) ++wins;
    }
    REQUIRE(wins * 100 >= kGames * 62);
}

TEST_CASE("les mises contextuelles battent les anciennes", "[bots][offerings]") {
    // mesuré : ≈ 69 % à 2 joueurs avec les poids tuned-v1 ; les anciennes mises = smart_bids à 0
    const Board board = board_for(2);
    const auto loaded = load_weights(std::filesystem::path(WEIGHTS_DIR) / "tuned-v1.json");
    REQUIRE(loaded.has_value());
    const Weights smart = *loaded;
    Weights old_bids = smart;
    old_bids.smart_bids = 0.0;
    unsigned wins = 0;
    constexpr unsigned kGames = 300;
    for (std::uint64_t seed = 1; seed <= kGames; ++seed) {
        const bool first = seed % 2 == 0;
        std::vector<std::unique_ptr<Bot>> bots;
        bots.push_back(make_heuristic_bot(first ? smart : old_bids));
        bots.push_back(make_heuristic_bot(first ? old_bids : smart));
        const GameResult result = play_game(board, bots, seed, 20000);
        REQUIRE(result.finished);
        if ((result.winners & (first ? 1U : 2U)) != 0) ++wins;
    }
    REQUIRE(wins * 100 >= kGames * 55);
}

TEST_CASE("l'encodage d'une position : bornes, et chaque joueur se voit en premier", "[bots][nn]") {
    for (unsigned players = 2; players <= 5; ++players) {
        const Board board = board_for(players);
        Pcg32Rng rng(players);
        NullSink sink;
        const State state = *new_game(board, rng, sink);
        Features first, second;
        encode(board, state, 1, first);
        encode(board, state, 2, second);
        for (const float value : first) {
            REQUIRE(value >= -1.0F);
            REQUIRE(value <= 3.0F);  // une case de mer peut porter 8 flottes (8 / 3)
        }
        // le bloc « soi » du joueur 2 est le bloc « suivant » du joueur 1
        const auto self_of_two = std::span(second).subspan(kGlobalFeatures, kPlayerFeatures);
        const auto next_of_one = std::span(first).subspan(kGlobalFeatures + kPlayerFeatures, kPlayerFeatures);
        for (std::size_t i = 0; i + 1 < kPlayerFeatures; ++i) {  // sauf « c'est à lui de jouer »
            INFO(i);
            REQUIRE(self_of_two[i] == next_of_one[i]);
        }
        // les joueurs absents restent à zéro
        for (unsigned rel = players; rel < kMaxPlayers; ++rel) {
            for (std::size_t i = 0; i < kPlayerFeatures; ++i) REQUIRE(first[kGlobalFeatures + rel * kPlayerFeatures + i] == 0.0F);
        }
    }
}

TEST_CASE("le réseau de valeur : lecture du fichier et calcul", "[bots][nn]") {
    const auto file = std::filesystem::temp_directory_path() / "iraklia-test-net.bin";
    const auto write = [&](std::uint32_t version, std::uint32_t first_inputs, bool truncate) {
        std::ofstream out(file, std::ios::binary);
        out.write("IRVN", 4);
        const auto u32 = [&](std::uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
        u32(version);
        u32(2);
        u32(first_inputs);
        u32(2);
        std::vector<float> w(std::size_t{first_inputs} * 2, 0.0F);
        w[0] = 1.0F;               // sortie 0 = entrée 0
        w[first_inputs + 1] = -1.0F;  // sortie 1 = -entrée 1 (coupée par ReLU si positive)
        out.write(reinterpret_cast<const char*>(w.data()), static_cast<std::streamsize>(w.size() * 4));
        const std::array<float, 2> b1{0.0F, 0.5F};
        out.write(reinterpret_cast<const char*>(b1.data()), 8);
        u32(2);
        u32(1);
        const std::array<float, 2> w2{2.0F, 1.0F};
        out.write(reinterpret_cast<const char*>(w2.data()), truncate ? 4 : 8);
        const float b2 = -1.0F;
        if (!truncate) out.write(reinterpret_cast<const char*>(&b2), 4);
    };
    write(kFeatureVersion, kFeatureCount, false);
    const auto net = ValueNet::load(file);
    REQUIRE(net.has_value());
    Features features{};
    features[0] = 0.75F;
    features[1] = 0.25F;
    // couche 1 : [0.75, relu(0.5 - 0.25) = 0.25] ; sortie : 2 x 0.75 + 0.25 - 1 = 0.75
    REQUIRE(std::abs((*net)->predict(features) - 1.0 / (1.0 + std::exp(-0.75))) < 1e-6);

    // un réseau de version 1 lit le début de l'encodage : même calcul, les valeurs en plus sont ignorées
    write(1, kFeatureCountV1, false);
    const auto old = ValueNet::load(file);
    REQUIRE(old.has_value());
    features[kFeatureCountV1] = 1.0F;
    REQUIRE(std::abs((*old)->predict(features) - 1.0 / (1.0 + std::exp(-0.75))) < 1e-6);
    write(1, kFeatureCount, false);
    REQUIRE_FALSE(ValueNet::load(file).has_value());  // version 1 : l'ancienne taille seulement
    write(2, kFeatureCountV2, false);
    const auto second = ValueNet::load(file);
    REQUIRE(second.has_value());  // version 2 : de même, sans les entrées de menace
    features[kFeatureCountV2] = 1.0F;
    REQUIRE(std::abs((*second)->predict(features) - 1.0 / (1.0 + std::exp(-0.75))) < 1e-6);

    write(kFeatureVersion + 1, kFeatureCount, false);
    REQUIRE_FALSE(ValueNet::load(file).has_value());  // autre encodage
    write(kFeatureVersion, kFeatureCount - 1, false);
    REQUIRE_FALSE(ValueNet::load(file).has_value());  // mauvaise taille d'entrée
    write(kFeatureVersion, kFeatureCount, true);
    REQUIRE_FALSE(ValueNet::load(file).has_value());  // tronqué
    std::ofstream(file) << "pas un réseau";
    REQUIRE_FALSE(ValueNet::load(file).has_value());
    REQUIRE(make_bot("heuristic#" + file.string()) == nullptr);
    std::filesystem::remove(file);
    REQUIRE_FALSE(ValueNet::load(file).has_value());
}

namespace {

/// Un journal au format du serveur (docs/game-logs.md), écrit à partir d'une partie de bots. Les
/// `undo_builds` premières constructions sont annulées aussitôt (ligne `undo`, hasard non remis).
std::string record_game(const Board& board, std::uint64_t seed, State& final_state, unsigned undo_builds = 0) {
    auto bots = seats(board.players, "heuristic", "heuristic");
    Pcg32Rng rng(seed);
    Pcg32Rng thinking(seed + 1);
    EventLog log;
    auto created = new_game(board, rng, log);
    REQUIRE(created.has_value());
    State state = *created;
    const auto events = [&] {
        nlohmann::json out = nlohmann::json::array();
        for (const Event& event : log.events) out.push_back(event_to_json(board, event));
        return out;
    };
    std::string text;
    unsigned seq = 0;
    nlohmann::json start{{"seq", ++seq}, {"kind", "start"}, {"room", "test"}, {"players", board.players},
                         {"names", std::vector<std::string>(board.players, "bot")},
                         {"bots", std::vector<bool>(board.players, true)}, {"seed", seed}, {"rng", "pcg32"},
                         {"rules", rules_to_json(board.rules)}, {"events", events()}};
    text += start.dump() + "\n";
    text += nlohmann::json{{"seq", ++seq}, {"kind", "connect"}, {"seat", 1}}.dump() + "\n";
    for (unsigned count = 0; state.phase != Phase::finished && count < 3000; ++count) {
        const PlayerId player = current_player(state);
        const Action action = bots[player - 1U]->choose(board, state, thinking);
        const State before = state;
        log.events.clear();
        REQUIRE(apply(board, state, action, rng, log) == ErrorCode::ok);
        text += nlohmann::json{{"seq", ++seq}, {"kind", "action"}, {"player", player},
                               {"action", action_to_json(board, action)}, {"events", events()}}
                    .dump() +
                "\n";
        if (action.kind() == ActionKind::build && undo_builds > 0) {
            --undo_builds;
            state = before;
            text += nlohmann::json{{"seq", seq + 1}, {"kind", "undo"}, {"player", player}, {"all", false},
                                   {"undone", nlohmann::json::array({{{"seq", seq}, {"action", action_to_json(board, action)}}})}}
                        .dump() +
                    "\n";
            ++seq;
        }
    }
    final_state = state;
    return text;
}

}  // namespace

TEST_CASE("relecture d'un journal de partie : mêmes positions, mêmes événements", "[bots][replay]") {
    const Board board = board_for(3);
    State expected;
    const std::string text = record_game(board, 42, expected);

    std::istringstream in(text);
    auto game = parse_game_log(in);
    REQUIRE(game.has_value());
    CHECK(game->players == 3);
    CHECK(game->seed == 42);
    auto replay = replay_game(board, *game);
    REQUIRE(replay.has_value());
    CHECK(replay->steps.size() == game->actions.size());
    CHECK(std::memcmp(&replay->final_state, &expected, sizeof(State)) == 0);
    // Chaque position garde le hasard du moment : rejouer le coup enregistré redonne la suivante.
    const ReplayStep& step = replay->steps[10];
    State state = step.state;
    Pcg32Rng rng = step.rng;
    NullSink sink;
    REQUIRE(apply(board, state, step.action, rng, sink) == ErrorCode::ok);
    CHECK(std::memcmp(&state, &replay->steps[11].state, sizeof(State)) == 0);

    SECTION("un événement différent est signalé") {
        game->actions[5].events = nlohmann::json::array({{{"_", "TurnEnded"}, {"player", 9}}});
        auto broken = replay_game(board, *game);
        REQUIRE_FALSE(broken.has_value());
        CHECK(broken.error().find("seq") != std::string::npos);
    }
    SECTION("un journal du moteur Python est refusé") {
        std::istringstream old(R"({"seq":1,"kind":"start","room":"x","players":3,"names":["a","b","c"],"bots":[false,false,false],"seed":1,"events":[]})");
        CHECK_FALSE(parse_game_log(old).has_value());
    }
    SECTION("la mauvaise carte est refusée") {
        CHECK_FALSE(replay_game(board_for(4), *game).has_value());
    }
}

TEST_CASE("relecture d'un journal avec annulations : l'état d'avant revient, pas le hasard", "[bots][replay]") {
    const Board board = board_for(3);
    State expected;
    const std::string text = record_game(board, 42, expected, 3);
    std::istringstream in(text);
    auto game = parse_game_log(in);
    REQUIRE(game.has_value());
    REQUIRE(game->undos.size() == 3);
    auto replay = replay_game(board, *game);
    REQUIRE(replay.has_value());
    CHECK(replay->undone == 3);
    CHECK(replay->steps.size() == game->actions.size() - 3);
    CHECK(std::memcmp(&replay->final_state, &expected, sizeof(State)) == 0);

    SECTION("annuler un coup qui n'est pas le dernier est refusé") {
        game->undos[0].undone = {1};
        CHECK_FALSE(replay_game(board, *game).has_value());
    }
}

TEST_CASE("suivi de l'or : une annulation remet l'or d'avant les coups annulés", "[bots][view]") {
    GoldTracker gold;
    const auto recruit = [](int player, int cost) {
        return nlohmann::json::array({{{"_", "Recruited"}, {"player", player}, {"cost", cost}}});
    };
    const auto rewound = [](int undone) {
        return nlohmann::json::array({{{"_", "TurnRewound"}, {"player", 2}, {"all", false}, {"undone", undone}}});
    };
    const std::uint16_t start = gold.gold(2);
    gold.on_events(recruit(2, 1));
    gold.on_events(recruit(2, 1));
    gold.on_events(recruit(2, 2));
    CHECK(gold.gold(2) == start - 4);
    gold.on_events(rewound(2));
    CHECK(gold.gold(2) == start - 1);
    gold.on_events(recruit(2, 1));
    gold.on_events(rewound(2));
    CHECK(gold.gold(2) == start);
    gold.on_events(rewound(5));  // plus que ce qui a été suivi : on ne touche à rien
    CHECK(gold.gold(2) == start);
}

TEST_CASE("bot réseau : l'état reconstruit depuis la vue d'un joueur colle à l'état réel", "[bots][view]") {
    // Des bots au hasard achètent des créatures (Griffon, Sphinx, Moires changent l'or) ; le suivi de
    // l'or par les événements doit rester exact, et seul l'ordre des cartes cachées peut différer.
    const auto hide = [](nlohmann::json snap) {
        snap.erase("creature_draw");
        snap.erase("gods_hidden");
        return snap;
    };
    unsigned checked = 0;
    for (const unsigned players : {2U, 3U, 5U}) {
        const Board board = board_for(players);
        auto bots = seats(players, "heuristic", "random");
        Pcg32Rng rng(7 + players), thinking(99 + players), guess(5);
        EventLog log;
        auto created = new_game(board, rng, log);
        REQUIRE(created.has_value());
        State state = *created;
        GoldTracker gold;
        std::string history;
        for (unsigned count = 0; state.phase != Phase::finished && count < 1500; ++count) {
            nlohmann::json events = nlohmann::json::array();
            for (const Event& event : log.events) events.push_back(event_to_json(board, event));
            gold.on_events(events);
            if (events.dump().find("\"kraken\"") != std::string::npos) {  // prix d'avance inconnu : on recale
                for (PlayerId id = 1; id <= players; ++id) gold.set(id, state.player(id).gold);
            }
            history += events.dump() + "\n";
            INFO(history);
            for (PlayerId seat = 1; seat <= players; ++seat) {
                const nlohmann::json view = nlohmann::json::parse(state_view(board, state, seat).dump());
                auto seen = state_from_view(board, view, seat, gold, guess);
                REQUIRE(seen.has_value());
                CHECK(seen->creature_draw.size() == state.creature_draw.size());
                CHECK(seen->gods_hidden.size() == state.gods_hidden.size());
                REQUIRE(hide(snapshot(board, *seen)) == hide(snapshot(board, state)));
                ++checked;
            }
            const PlayerId player = current_player(state);
            const Action action = bots[player - 1U]->choose(board, state, thinking);
            log.events.clear();
            REQUIRE(apply(board, state, action, rng, log) == ErrorCode::ok);
        }
    }
    CHECK(checked > 1000);
}

TEST_CASE("enchère cherchée (plan, drapeau 128) : tenir le premier dieu de la file quand un adversaire gagne avec", "[bots][offerings][auction]") {
    // Partie à 3 du 22/12/2026, cycle 6 : Zeus est en tête de file, la Chimère sur la piste, et un adversaire
    // (11 PO) gagne dans le cycle s'il obtient Zeus. Le bot en service a misé 12 sur Poséidon, qui ne bloquait
    // rien : Zeus passe devant. L'enchère cherchée doit tenir Zeus, à un prix que l'adversaire ne peut pas couvrir.
    std::ifstream in(std::filesystem::path(POSITIONS_DIR) / "trio-64.json");
    REQUIRE(in);
    const nlohmann::json position = nlohmann::json::parse(in);
    Board board = board_for(position.at("players").get<unsigned>());
    board.rules = *rules_from_json(position.at("rules"));
    const auto state = state_from_snapshot(board, position.at("state"));
    REQUIRE(state.has_value());
    REQUIRE(state->phase == Phase::offerings);
    const std::string weights = std::string(WEIGHTS_DIR) + "/tuned-n3.json#" + WEIGHTS_DIR + "/value-v8.bin";
    const auto searched = make_bot("plan:100000:171@" + weights);
    REQUIRE(searched);
    for (std::uint64_t seed = 1; seed <= 3; ++seed) {
        Pcg32Rng thinking(seed);
        const PlaceBid bid = searched->choose(board, *state, thinking).get<PlaceBid>();
        CHECK(bid.god == God::zeus);
        CHECK(bid.amount >= 11);
    }
}

namespace {

/// La mise de l'enchère cherchée sur une position de test à 4 joueurs (profil et réseau partagés à 4 et 5 joueurs).
PlaceBid searched_bid_at(const char* name, std::uint64_t seed) {
    std::ifstream in(std::filesystem::path(POSITIONS_DIR) / name);
    REQUIRE(in);
    const nlohmann::json position = nlohmann::json::parse(in);
    Board board = board_for(position.at("players").get<unsigned>());
    board.rules = *rules_from_json(position.at("rules"));
    const auto state = state_from_snapshot(board, position.at("state"));
    REQUIRE(state.has_value());
    REQUIRE(state->phase == Phase::offerings);
    const auto searched = make_bot(std::string("plan:100000:171@") + WEIGHTS_DIR + "/tuned-v3.json#" + WEIGHTS_DIR + "/value-v3.bin");
    REQUIRE(searched);
    Pcg32Rng thinking(seed);
    return searched->choose(board, *state, thinking).get<PlaceBid>();
}

}  // namespace

TEST_CASE("encodage version 3 : les entrées de menace d'une position de raid", "[bots][features]") {
    // Partie à 4 du 22/12/2026 (llm-4b), cycle 7 : Pégase sur la piste, le joueur 4 a 29 PO (les autres 4, 4 et 5),
    // la Métropole du joueur 2 est gardée par une seule troupe. Le joueur 4 la prend au tour suivant.
    std::ifstream in(std::filesystem::path(POSITIONS_DIR) / "llm4b-105.json");
    REQUIRE(in);
    const nlohmann::json position = nlohmann::json::parse(in);
    Board board = board_for(position.at("players").get<unsigned>());
    board.rules = *rules_from_json(position.at("rules"));
    const auto state = state_from_snapshot(board, position.at("state"));
    REQUIRE(state.has_value());
    Features features{};
    encode(board, *state, 4, features);
    const std::size_t global = kFeatureCountV2, players = global + kThreatGlobalFeatures;
    CHECK(features[global] == 1.0F);       // Pégase à portée
    CHECK(features[global + 1] == 0.0F);   // pas le Cyclope
    // lui-même (relatif 0) : pas de Métropole, l'essentiel de l'or, surenchérit sur tout le monde
    CHECK(features[players + 0] == 0.0F);
    CHECK(features[players + 1] == 0.0F);
    CHECK(features[players + 2] > 0.6F);
    CHECK(features[players + 3] == 1.0F);
    CHECK(features[players + 4] > 0.5F);
    // le joueur 2 (relatif 2) : une Métropole, une troupe dessus, ne peut pas suivre
    const std::size_t opus = players + 2 * kThreatPlayerFeatures;
    CHECK(features[opus + 0] == 0.25F);
    CHECK(features[opus + 1] == 1.0F);
    CHECK(features[opus + 3] == 0.0F);
    CHECK(features[opus + 4] < 0.0F);
}

TEST_CASE("enchère cherchée : la victoire par raid n'est pas cachée par une surenchère sans fin des adversaires", "[bots][offerings][auction]") {
    // Partie à 4 du 22/12/2026 (llm-4), cycle 7 : le joueur 1 gagne dans le cycle (Chimère ou Pégase sur une
    // Métropole vide, puis sa propre Métropole par quatre bâtiments), avec Arès (repris au joueur 4, qui le tient à 6) ou
    // avec Zeus. Avant la correction, les adversaires prolongeaient l'enchère au-delà de la profondeur explorée et
    // le réseau jugeait une enchère inachevée : la victoire disparaissait, le bot misait comme si de rien n'était.
    for (std::uint64_t seed = 1; seed <= 3; ++seed) {
        const PlaceBid bid = searched_bid_at("llm4-109.json", seed);
        const bool wins = bid.god == God::zeus || (bid.god == God::ares && bid.amount >= 7);
        CHECK(wins);
    }
}

TEST_CASE("enchère cherchée : la victoire de bâtisseur est vue par celui qui peut la prendre", "[bots][offerings][auction]") {
    // Partie à 4 du 22/12/2026 (llm-4b), cycle 8 : le joueur 4 (12 PO, Forteresse et Port sur son île, le Cyclope
    // sur la piste) gagne dans le cycle avec Athéna (deux Universités, le Cyclope en change une en Temple : quatrième
    // type de bâtiment, seconde Métropole) ou avec Zeus (deux Temples et le Cyclope). Délogé de l'un, il prend
    // l'autre : aucun adversaire ne peut tenir les deux. Dans la partie : Athéna à 7.
    for (std::uint64_t seed = 1; seed <= 3; ++seed) {
        const PlaceBid bid = searched_bid_at("llm4b-129.json", seed);
        const bool wins = bid.god == God::athena || bid.god == God::zeus;
        CHECK(wins);
    }
}
