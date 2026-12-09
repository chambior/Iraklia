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
    std::puts("ok");
}
