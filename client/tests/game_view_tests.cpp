// Lit l'état de référence produit par le serveur Python (client/tests/data/state_p1.json).
#include "game_view.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>

using namespace iraklia;

#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

int main() {
    std::ifstream in(STATE_FIXTURE);
    CHECK(in.good());
    const auto json = nlohmann::json::parse(in);
    const GameView v = game_view_from_json(json);

    CHECK(v.cycle == 18 && v.phase == "offerings");
    CHECK(v.players.size() == 5);
    CHECK(v.player(1) && v.player(1)->gold.has_value());           // mon or est visible
    CHECK(v.player(2) && !v.player(2)->gold.has_value());          // celui des autres est masqué
    CHECK(v.island_owner.size() == 13 && v.island_owner.at(1) == 3);
    CHECK(v.buildings.at(1).size() == 3 && v.buildings.at(1)[0] == "port" && !v.buildings.at(1)[1]);
    CHECK(v.fleets.at(Hex{0, 0}) == std::make_pair(3, 1));
    CHECK(v.troops.at(1) == std::make_pair(3, 5));
    CHECK(v.creature_track.size() == 3 && v.creature_track[0] == "fates");
    CHECK(v.creature_draw == 13 && v.creature_discard.size() == 1);
    CHECK(v.gods_visible.size() == 4 && v.bids.at("athena").player == 5 && v.bids.at("athena").amount == 2);
    CHECK(v.turn_order == (std::vector<int>{5, 3, 2, 1, 4}));
    CHECK(v.bidder() && *v.bidder() == 1);                         // bid_cursor = 3 -> joueur 1
    CHECK(!v.actor() && !v.battle && !v.kraken && v.winners.empty());

    // États synthétiques : phase d'actions avec un combat à trancher.
    auto j = json;
    j["phase"] = "actions";
    j["action_order"] = {{2, "ares"}, {4, "apollo"}};
    j["action_cursor"] = 0;
    CHECK(*game_view_from_json(j).actor() == 2 && *game_view_from_json(j).acting_god() == "ares");
    j["battle"] = {{"_", "Battle"}, {"kind", "sea"}, {"where", {3, 4}}, {"attacker", 2},
                   {"attackers", 2}, {"defender", 3}, {"deciding", 3}};
    const auto fight = game_view_from_json(j);
    CHECK(*fight.actor() == 3 && fight.battle->sea_where == Hex(3, 4));
    j["battle"]["kind"] = "land";
    j["battle"]["where"] = 6;
    j["battle"]["deciding"] = nullptr;
    CHECK(game_view_from_json(j).battle->island == 6 && *game_view_from_json(j).actor() == 2);

    // Un état mal formé lève une exception, il ne plante pas.
    auto bad = json;
    bad["phase"] = "dance";
    bool threw = false;
    try { (void)game_view_from_json(bad); } catch (const std::exception&) { threw = true; }
    CHECK(threw);
    bad = json;
    bad.erase("fleets");
    threw = false;
    try { (void)game_view_from_json(bad); } catch (const std::exception&) { threw = true; }
    CHECK(threw);
    std::puts("ok");
}
