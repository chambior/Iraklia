// Charge la carte du serveur (même fichier que les tests Python) et vérifie ses faits.
#include "board.hpp"
#include "protocol.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>

using namespace iraklia;

#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

int main() {
    std::ifstream in(MAP_5P);
    CHECK(in.good());
    const auto json = nlohmann::json::parse(in);
    const Board b = board_from_json(json);

    CHECK(b.players == 5);
    CHECK(b.tiles.size() == 91);
    CHECK(b.islands.size() == 13);
    CHECK(b.fleets.size() == 10);
    CHECK(b.armies.size() == 10);
    CHECK(b.tile_at({0, 1}) && b.tile_at({0, 1})->land && b.tile_at({0, 1})->island == 1);
    CHECK(b.tile_at({0, 5}) == nullptr || !b.tile_at({0, 5})->land);
    CHECK(b.tile_at({99, 99}) == nullptr);

    // Aller-retour par le protocole, comme le ferait le serveur.
    const auto bytes = protocol::encode(protocol::BoardMsg{json});
    const auto msg = protocol::decode(bytes.data(), bytes.size());
    CHECK(msg && std::holds_alternative<protocol::BoardMsg>(*msg));
    CHECK(board_from_json(std::get<protocol::BoardMsg>(*msg).board).tiles.size() == 91);

    const auto get = protocol::encode(protocol::GetBoard{5});
    const auto g = protocol::decode(get.data(), get.size());
    CHECK(g && std::holds_alternative<protocol::GetBoard>(*g) && std::get<protocol::GetBoard>(*g).players == 5);

    bool threw = false;
    try { board_from_json(nlohmann::json{{"version", 2}}); } catch (const std::runtime_error&) { threw = true; }
    CHECK(threw);

    // Détails de la carte : cornes en mer, propriétaires, îles faites de cases voisines.
    int horns = 0;
    for (const auto& t : b.tiles) if (!t.land && t.horn) ++horns;
    CHECK(horns > 0);
    for (const auto& [id, isl] : b.islands) {
        CHECK(id == isl.id && !isl.tiles.empty());
        for (const auto& c : isl.tiles) CHECK(b.tile_at(c) && b.tile_at(c)->land && b.tile_at(c)->island == id);
    }
    for (const auto& f : b.fleets) CHECK(b.tile_at(f.pos) && !b.tile_at(f.pos)->land);
    for (const auto& a : b.armies) CHECK(b.islands.count(a.island) == 1);
    CHECK(Hex(1, 2) == Hex(1, 2) && Hex(1, 2) < Hex(1, 3) && Hex(0, 9) < Hex(1, 0));

    // Cartes mal formées : toujours std::runtime_error.
    auto throws = [&](nlohmann::json bad) {
        try { (void)board_from_json(bad); } catch (const std::runtime_error&) { return true; }
        return false;
    };
    CHECK(throws(nlohmann::json::object()));                              // pas de version
    CHECK(throws({{"version", "1"}}));                                    // version non numérique
    auto broken = json;
    broken["tiles"][0]["kind"] = "lave";
    CHECK(throws(broken));
    broken = json;
    broken["tiles"][0].erase("x");
    CHECK(throws(broken));
    broken = json;
    broken.erase("fleets");
    CHECK(throws(broken));
    broken = json;
    broken.erase("armies");
    CHECK(throws(broken));
    broken = json;
    broken["islands"][0].erase("owner");
    CHECK(throws(broken));
    broken = json;
    for (auto& t : broken["tiles"]) if (t["kind"] == "land") { t.erase("island"); break; }
    CHECK(throws(broken));
    std::puts("ok");
}
