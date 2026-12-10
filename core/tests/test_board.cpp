#include <fstream>

#include "helpers.hpp"

using namespace testing_helpers;

TEST_CASE("les quatre cartes du serveur se chargent") {
    struct Expected {
        int players;
        std::size_t sea, islands, fleets, horns;
    };
    for (const Expected e : {Expected{2, 30, 8, 4, 4}, Expected{3, 30, 8, 6, 4},
                             Expected{4, 46, 10, 8, 6}, Expected{5, 61, 13, 10, 6}}) {
        CAPTURE(e.players);
        const Board board = load_map(e.players);
        CHECK(board.players == e.players);
        CHECK(board.sea.size() == e.sea);
        CHECK(board.island_ids.size() == e.islands);
        CHECK(board.fleets.size() == e.fleets);
        CHECK(board.armies.size() == e.fleets);
        CHECK(board.horns_at_sea.count() == e.horns);
        CHECK(std::ranges::is_sorted(board.sea));
        CHECK(std::ranges::is_sorted(board.land));
    }
}

TEST_CASE("recherche d'une case de mer ou de terre") {
    const Board board = load_map(5);
    for (std::size_t i = 0; i < board.sea.size(); ++i) {
        REQUIRE(board.sea_index(board.sea[i]) == i);
        CHECK(board.island_at(board.sea[i]) == 0);
    }
    for (const auto& [hex, id] : board.land) {
        CHECK(board.island_at(hex) == id);
        CHECK_FALSE(board.sea_index(hex).has_value());
    }
    CHECK_FALSE(board.sea_index(Hex{99, 99}).has_value());
    CHECK(board.island_at(Hex{99, 99}) == 0);
}

TEST_CASE("les îles de la carte à 5 joueurs") {
    const Board board = load_map(5);
    const Island& first = board.islands[1];
    CHECK(first.id == 1);
    CHECK(first.size == 3);
    CHECK(first.owner == 3);
    CHECK(first.tiles[0] == Hex{0, 1});
    CHECK(board.islands[0].id == 0);  // la case 0 reste vide
}

TEST_CASE("les voisins d'une case") {
    const auto n = Hex{0, 0}.neighbors();
    CHECK(n[0] == Hex{1, 0});
    CHECK(n[1] == Hex{1, 1});
    CHECK(n[2] == Hex{0, 1});
    CHECK(n[3] == Hex{-1, 0});
    CHECK(n[4] == Hex{-1, -1});
    CHECK(n[5] == Hex{0, -1});
}

namespace {

nlohmann::json valid() {
    return {{"version", 1},
            {"players", 2},
            {"tiles", {{{"x", 0}, {"y", 0}, {"kind", "sea"}},
                       {{"x", 1}, {"y", 0}, {"kind", "land"}, {"island", 1}}}},
            {"islands", {{{"id", 1}, {"tiles", {{1, 0}}}, {"horns", 1}, {"owner", 0}}}},
            {"fleets", {{{"player", 1}, {"x", 0}, {"y", 0}}}},
            {"armies", {{{"player", 1}, {"island", 1}}}}};
}

}  // namespace

TEST_CASE("cartes invalides") {
    REQUIRE(board_from_json(valid()).has_value());

    auto data = valid();
    data["version"] = 2;
    CHECK_FALSE(board_from_json(data).has_value());

    data = valid();
    data["players"] = 1;
    CHECK_FALSE(board_from_json(data).has_value());

    data = valid();
    data["tiles"].push_back({{"x", 0}, {"y", 0}, {"kind", "sea"}});  // case dupliquée
    CHECK_FALSE(board_from_json(data).has_value());

    data = valid();
    data["tiles"][0]["kind"] = "lava";
    CHECK_FALSE(board_from_json(data).has_value());

    data = valid();
    data["fleets"][0]["x"] = 1;  // flotte sur la terre
    CHECK_FALSE(board_from_json(data).has_value());

    data = valid();
    data["armies"][0]["island"] = 7;  // île inconnue
    CHECK_FALSE(board_from_json(data).has_value());

    data = valid();
    data["tiles"][1]["island"] = 2;  // terre rattachée à une île absente
    CHECK_FALSE(board_from_json(data).has_value());

    data = valid();
    data["islands"][0]["tiles"] = {{1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}};  // trop grande
    CHECK_FALSE(board_from_json(data).has_value());

    data = valid();
    data["islands"][0]["id"] = 16;  // identifiant hors limites
    CHECK_FALSE(board_from_json(data).has_value());

    data = valid();
    data.erase("fleets");  // champ manquant
    CHECK_FALSE(board_from_json(data).has_value());
}

TEST_CASE("fichier de carte absent ou illisible") {
    CHECK_FALSE(load_board("n'existe/pas.json").has_value());
    const auto garbage = std::filesystem::temp_directory_path() / "iraklia_garbage.json";
    {
        std::ofstream out(garbage);
        out << "{ pas du json";
    }
    CHECK_FALSE(load_board(garbage).has_value());
    std::filesystem::remove(garbage);
}
