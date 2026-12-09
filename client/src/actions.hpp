// Construction des actions de jeu en JSON (miroir des dataclasses du serveur, voir docs/protocol.md).
// Les formes produites sont vérifiées contre client/tests/data/actions.json, que les tests Python
// décodent aussi : client et serveur ne peuvent pas diverger sans qu'un test échoue.
#pragma once
#include "board.hpp"

#include <nlohmann/json.hpp>

#include <optional>
#include <string>
#include <vector>

namespace iraklia::actions {

using nlohmann::json;

inline json hex(Hex h) { return json::array({h.x, h.y}); }

inline json make(const char* type, int player, json fields = json::object()) {
    fields["_"] = type;
    fields["player"] = player;
    return fields;
}

inline json place_bid(int player, const std::string& god, int amount) {
    return make("PlaceBid", player, {{"god", god}, {"amount", amount}});
}
inline json end_turn(int player, std::optional<int> apollo_island = std::nullopt) {
    json j = make("EndTurn", player);
    if (apollo_island) j["apollo_island"] = *apollo_island;
    return j;
}
inline json recruit_fleets(int player, const std::vector<Hex>& seas) {
    json list = json::array();
    for (const auto& s : seas) list.push_back(hex(s));
    return make("RecruitFleets", player, {{"seas", list}});
}
inline json recruit_troops(int player, const std::vector<int>& islands) {
    return make("RecruitTroops", player, {{"islands", islands}});
}
inline json recruit_priests(int player, int count = 1) {
    return make("RecruitPriests", player, {{"count", count}});
}
inline json recruit_philosophers(int player, int count, const std::vector<int>& metropolis_islands) {
    return make("RecruitPhilosophers", player,
                {{"count", count}, {"metropolis_islands", metropolis_islands}});
}
inline json build(int player, int island, int slot, std::optional<int> metropolis_island = std::nullopt) {
    json j = make("Build", player, {{"island", island}, {"slot", slot}});
    if (metropolis_island) j["metropolis_island"] = *metropolis_island;
    return j;
}

struct Step { Hex to; int pickup = 0; int drop = 0; };
inline json move_fleets(int player, Hex origin, int count, const std::vector<Step>& steps) {
    json list = json::array();
    for (const auto& s : steps)
        list.push_back({{"_", "FleetStep"}, {"to", hex(s.to)}, {"pickup", s.pickup}, {"drop", s.drop}});
    return make("MoveFleets", player, {{"origin", hex(origin)}, {"count", count}, {"steps", list}});
}
inline json move_troops(int player, int origin, int destination, int count) {
    return make("MoveTroops", player,
                {{"origin", origin}, {"destination", destination}, {"count", count}});
}
inline json retreat_sea(int player, Hex to) { return make("Retreat", player, {{"to", hex(to)}}); }
inline json retreat_land(int player, int island) { return make("Retreat", player, {{"to", island}}); }
inline json stand(int player) { return make("Stand", player); }
inline json replace_creature(int player, int slot) {
    return make("ReplaceCreature", player, {{"slot", slot}});
}

}  // namespace iraklia::actions
