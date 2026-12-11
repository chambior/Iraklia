// Compare le pathfinding du client avec celui du serveur (client/tests/data/paths.json, généré par
// le serveur Python à partir de l'état de référence) et vérifie la validité des chemins produits.
#include "game_view.hpp"
#include "pathfinding.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>

#include <set>
#include <map>
using namespace iraklia;

#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

static bool adjacent(Hex a, Hex b) {
    const int dx = b.x - a.x, dy = b.y - a.y;
    return (dx == 1 && dy == 0) || (dx == -1 && dy == 0) || (dx == 0 && dy == 1) ||
           (dx == 0 && dy == -1) || (dx == 1 && dy == 1) || (dx == -1 && dy == -1);
}

int main() {
    std::ifstream bin(MAP_5P), sin(STATE_FIXTURE), pin(PATHS_FIXTURE);
    CHECK(bin.good() && sin.good() && pin.good());
    const Board board = board_from_json(nlohmann::json::parse(bin));
    const GameView view = game_view_from_json(nlohmann::json::parse(sin));
    const auto expected = nlohmann::json::parse(pin);

    int checked = 0;
    for (const auto& e : expected.at("fleets")) {
        const Hex from{e.at("from").at(0).get<int>(), e.at("from").at(1).get<int>()};
        const int player = e.at("player").get<int>();
        std::set<Hex> enemies;
        for (const auto& [pos, f] : view.fleets) if (f.first != player) enemies.insert(pos);
        const auto reach = reachable_in(board, from, 3, enemies);
        std::set<Hex> want;
        std::map<Hex, std::size_t> shortest;  // longueurs des plus courts chemins calculées par le serveur
        for (std::size_t i = 0; i < e.at("reach").size(); ++i) {
            const auto& c = e.at("reach")[i];
            const Hex h{c.at(0).get<int>(), c.at(1).get<int>()};
            want.insert(h);
            shortest[h] = e.at("lengths")[i].get<std::size_t>();
        }
        std::set<Hex> got;
        for (const auto& [cell, path] : reach) {
            got.insert(cell);
            CHECK(!path.empty() && path.size() <= 3 && path.back() == cell);
            CHECK(path.size() == shortest.at(cell));  // même longueur que le plus court chemin du serveur
            Hex prev = from;
            for (const Hex& step : path) {  // chemin valide : cases voisines, en mer
                CHECK(adjacent(prev, step));
                CHECK(!board.tile_at(step)->land);
                prev = step;
            }
        }
        CHECK(got == want);
        ++checked;
    }
    for (const auto& e : expected.at("armies")) {
        const int player = e.at("player").get<int>();
        std::set<Hex> own;
        for (const auto& [pos, f] : view.fleets) if (f.first == player) own.insert(pos);
        const auto got = army_destinations(board, own, e.at("from").get<int>());
        const auto want = e.at("to").get<std::set<int>>();
        CHECK(got == want);
        ++checked;
    }
    CHECK(checked > 15);

    // Cas simples : ennemi sur la route et case bloquée.
    const Hex a{0, 0};
    std::set<Hex> none;
    CHECK(!reachable_in(board, a, 3).empty());  // (0,0) est en mer sur la carte 5p
    CHECK(reachable_in(board, {0, 1}, 3).empty());  // une île n'est pas un point de départ
    const auto open = reachable_in(board, {5, 5}, 2);
    CHECK(!open.empty());
    const Hex first = open.begin()->first;
    CHECK(reachable_in(board, {5, 5}, 2, {}, {first}).count(first) == 0);

    // Mini-plateau : mer en ligne (1..5, 0), île 1 à gauche en (0,0), île 2 à droite en (6,0).
    Board line;
    auto add_tile = [&](int x, bool land, int island = 0) { Tile t; t.pos = {x, 0}; t.land = land; t.island = island; line.tiles.push_back(t); };
    add_tile(0, true, 1);
    for (int x = 1; x <= 5; ++x) add_tile(x, false);
    add_tile(6, true, 2);
    line.islands[1] = {1, {{0, 0}}, 0, 0};
    line.islands[2] = {2, {{6, 0}}, 0, 0};

    const auto three = reachable_in(line, {3, 0}, 2);
    CHECK(three.size() == 4);  // 1..5 sauf le départ : 2 pas de chaque côté
    CHECK(three.at({5, 0}) == (Path{{4, 0}, {5, 0}}));
    CHECK(reachable_in(line, {3, 0}, 0).empty());                    // zéro pas : nulle part
    CHECK(reachable_in(line, {3, 0}, 1).size() == 2);
    CHECK(reachable_in(line, {99, 99}, 3).empty());                  // départ hors plateau
    CHECK(reachable_in(line, {0, 0}, 3).empty());                    // départ sur une île
    // Un ennemi arrête le mouvement : on peut entrer sur sa case, pas la traverser.
    const auto stopped = reachable_in(line, {1, 0}, 5, {{3, 0}});
    CHECK(stopped.count({3, 0}) == 1 && stopped.count({4, 0}) == 0 && stopped.count({5, 0}) == 0);
    // Un ennemi sur la case de départ ne bloque pas la sortie.
    CHECK(reachable_in(line, {1, 0}, 2, {{1, 0}}).size() == 2);
    // Une case bloquée (Kraken) est infranchissable : on ne la franchit ni n'y entre.
    const auto walled = reachable_in(line, {1, 0}, 5, {}, {{3, 0}});
    CHECK(walled.size() == 1 && walled.count({2, 0}) == 1);

    // Armées : il faut une flotte contiguë à l'île de départ, puis une chaîne jusqu'à l'île d'arrivée.
    CHECK(army_destinations(line, {}, 1).empty());                              // pas de flotte
    CHECK(army_destinations(line, {{1, 0}, {2, 0}}, 1).empty());                // chaîne trop courte
    CHECK(army_destinations(line, {{1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}}, 1) == std::set<int>{2});
    CHECK(army_destinations(line, {{2, 0}, {3, 0}, {4, 0}, {5, 0}}, 1).empty());  // pas contiguë à l'île 1
    CHECK(army_destinations(line, {{1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}}, 2) == std::set<int>{1});
    CHECK(army_destinations(line, {{1, 0}, {3, 0}, {4, 0}, {5, 0}}, 1).empty());  // trou dans la chaîne
    CHECK(army_destinations(line, {{1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}}, 42).empty());  // île inconnue
    CHECK(army_destinations(line, {{0, 0}, {50, 50}}, 1).empty());              // flottes hors mer ignorées
    std::puts("ok");
}
