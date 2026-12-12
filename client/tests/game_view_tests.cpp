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
    CHECK(v.player(1)->temples_used == 0);
    {
        auto with_used = json;
        with_used["players"][0]["temples_used"] = 2;
        CHECK(game_view_from_json(with_used).players[0].temples_used == 2);
        with_used["players"][0].erase("temples_used");                // serveur d'avant la 1.0.4 : 0
        CHECK(game_view_from_json(with_used).players[0].temples_used == 0);
    }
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

    // Corne d'abondance : seul le premier pion d'Apollon la pose, et seulement s'il a une île
    // (salle42 : un joueur sans île, premier sur Apollon, était bloqué).
    j["battle"] = nullptr;
    j["action_order"] = {{2, "ares"}, {4, "apollo"}, {1, "apollo"}};
    j["action_cursor"] = 1;
    CHECK(game_view_from_json(j).islands_of(4) == 2 && game_view_from_json(j).places_cornucopia(4));
    CHECK(!game_view_from_json(j).places_cornucopia(1));           // pas son tour
    j["action_cursor"] = 2;
    CHECK(!game_view_from_json(j).places_cornucopia(1));           // second pion d'Apollon
    j["action_cursor"] = 1;
    for (auto& pair : j["island_owner"]) if (pair[1] == 4) pair[1] = 3;   // le joueur 4 perd ses îles
    CHECK(game_view_from_json(j).islands_of(4) == 0 && !game_view_from_json(j).places_cornucopia(4));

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

    // bidder() : seulement pendant les offrandes ; un joueur délogé passe avant le curseur.
    GameView g = v;
    CHECK(*g.bidder() == 1);
    g.displaced = std::pair{4, std::string("zeus")};
    CHECK(*g.bidder() == 4);
    g.displaced.reset();
    g.bid_cursor = -1;
    CHECK(!g.bidder());
    g.bid_cursor = static_cast<int>(g.turn_order.size());
    CHECK(!g.bidder());
    g.bid_cursor = 0;
    g.phase = "actions";
    CHECK(!g.bidder());

    // actor() / acting_god() : curseur hors limites ou phase différente => personne.
    g.action_order = {{2, "ares"}, {4, "apollo"}};
    g.action_cursor = 1;
    CHECK(*g.actor() == 4 && *g.acting_god() == "apollo");
    g.action_cursor = 2;
    CHECK(!g.actor() && !g.acting_god());
    g.action_cursor = -1;
    CHECK(!g.actor() && !g.acting_god());
    g.action_cursor = 0;
    g.battle = BattleInfo{};
    CHECK(*g.actor() == 2);  // combat sans décision en cours : c'est le joueur du dieu
    g.battle->deciding = 5;
    CHECK(*g.actor() == 5 && *g.acting_god() == "ares");
    g.phase = "finished";
    CHECK(!g.actor() && !g.acting_god());
    CHECK(v.player(99) == nullptr);

    // Champs facultatifs de l'état : délogé, Kraken, figurines, gagnants.
    auto k = json;
    k["displaced"] = {3, "athena", 4};
    k["kraken"] = {2, 1};
    k["figurines"] = {{{"creature", "medusa"}, {"player", 2}, {"island", 5}}};
    k["winners"] = {2, 4};
    const auto kv = game_view_from_json(k);
    CHECK(kv.displaced && kv.displaced->first == 3 && kv.displaced->second == "athena" && kv.displaced_amount == 4);
    CHECK(*kv.bidder() == 3);
    CHECK(kv.kraken == Hex(2, 1));
    CHECK(kv.figurines.size() == 1 && kv.figurines[0].creature == "medusa" && kv.figurines[0].island == 5);
    CHECK(kv.winners == (std::vector<int>{2, 4}));
    CHECK(v.turn_recruited >= 0 && v.turn_temple_used >= 0);

    // Chaque champ obligatoire manquant fait échouer l'analyse (aucune valeur par défaut silencieuse).
    for (const char* key : {"cycle", "phase", "players", "island_owner", "buildings", "extra_prosperity",
                            "fleets", "troops", "creature_track", "creature_draw", "creature_discard",
                            "gods_visible", "bids", "turn", "turn_order", "bid_cursor", "displaced",
                            "action_order", "action_cursor", "apollo_order", "battle", "figurines",
                            "kraken", "winners"}) {
        auto miss = json;
        miss.erase(key);
        bool t = false;
        try { (void)game_view_from_json(miss); } catch (const std::exception&) { t = true; }
        if (!t) std::printf("pas d'erreur sans le champ %s\n", key);
        CHECK(t);
    }
    std::puts("ok");
}
