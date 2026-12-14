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
inline json build(int player, int island, int slot, std::optional<int> metropolis_island = std::nullopt,
                  const std::vector<std::pair<int, int>>& remove = {}) {
    json j = make("Build", player, {{"island", island}, {"slot", slot}});
    if (metropolis_island) j["metropolis_island"] = *metropolis_island;
    if (!remove.empty()) {
        j["remove"] = json::array();
        for (const auto& [i, sl] : remove) j["remove"].push_back(json::array({i, sl}));
    }
    return j;
}

// Métropole due après une conquête qui réunit les 4 types (`pending_metropolis` de l'état) :
// `remove` vide si chaque type n'existe qu'une fois, sinon un emplacement par type.
inline json found_metropolis(int player, int metropolis_island, const std::vector<std::pair<int, int>>& remove = {}) {
    json j = make("FoundMetropolis", player, {{"metropolis_island", metropolis_island}});
    j["remove"] = json::array();
    for (const auto& [i, sl] : remove) j["remove"].push_back(json::array({i, sl}));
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


// --- Créatures : BuyCreature(player, slot, effet) ; chaque effet est un objet {"_": "...Effect", ...}.
inline json effect(const char* type, json fields = json::object()) {
    json j = std::move(fields);
    j["_"] = type;
    return j;
}
inline json buy_creature(int player, int slot, json effect_json) {
    return make("BuyCreature", player, {{"slot", slot}, {"effect", std::move(effect_json)}});
}
inline json fates_effect() { return effect("FatesEffect"); }
// Achat sans effet (règles 1.0.4) : seulement si l'effet de la carte est impossible, ou facultatif (Sphinx, Zéphyr).
inline json no_effect() { return effect("NoEffect"); }
inline json griffin_effect(int target) { return effect("GriffinEffect", {{"target", target}}); }
inline json dryad_effect(int target) { return effect("DryadEffect", {{"target", target}}); }
inline json satyr_effect(int target, std::optional<int> metropolis_island = std::nullopt) {
    json j = effect("SatyrEffect", {{"target", target}});
    if (metropolis_island) j["metropolis_island"] = *metropolis_island;
    return j;
}
inline json harpy_effect(int island) { return effect("HarpyEffect", {{"island", island}}); }
inline json giant_effect(int island, int slot) { return effect("GiantEffect", {{"island", island}, {"slot", slot}}); }
inline json figurine_effect(const std::string& creature, int island) {
    return effect("FigurineEffect", {{"creature", creature}, {"island", island}});
}
inline json pegasus_effect(int origin, int destination, int count) {
    return effect("PegasusEffect", {{"origin", origin}, {"destination", destination}, {"count", count}});
}
inline json siren_effect(Hex target, std::optional<Hex> take_from = std::nullopt) {
    json j = effect("SirenEffect", {{"target", hex(target)}});
    if (take_from) j["take_from"] = hex(*take_from);
    return j;
}
inline json kraken_effect(Hex start, const std::vector<Hex>& path = {}) {
    json list = json::array();
    for (const auto& h : path) list.push_back(hex(h));
    return effect("KrakenEffect", {{"start", hex(start)}, {"path", list}});
}
inline json cyclops_effect(int island, int slot, const std::string& building,
                           std::optional<int> metropolis_island = std::nullopt,
                           const std::vector<std::pair<int, int>>& remove = {}) {
    json j = effect("CyclopsEffect", {{"island", island}, {"slot", slot}, {"building", building}});
    if (metropolis_island) j["metropolis_island"] = *metropolis_island;
    if (!remove.empty()) {
        json list = json::array();
        for (const auto& [i, sl] : remove) list.push_back(json::array({i, sl}));
        j["remove"] = list;
    }
    return j;
}
// Une entrée par flotte / troupe revendue.
inline json sphinx_effect(const std::vector<Hex>& fleets, const std::vector<int>& troops, int priests, int philosophers) {
    json f = json::array();
    for (const auto& h : fleets) f.push_back(hex(h));
    return effect("SphinxEffect", {{"fleets", f}, {"troops", troops}, {"priests", priests}, {"philosophers", philosophers}});
}
// Zéphyr : jusqu'à 10 pas d'une case, chacun emmène `count` navires de `from` vers la case voisine `to`.
struct SylphHop {
    Hex from{}, to{};
    int count = 1;
};
inline json sylph_effect(const std::vector<SylphHop>& hops) {
    json moves = json::array();
    for (const auto& h : hops) moves.push_back({{"from", hex(h.from)}, {"to", hex(h.to)}, {"count", h.count}});
    return effect("SylphEffect", {{"moves", moves}});
}
inline json chimera_effect(const std::string& pick, json inner) {
    return effect("ChimeraEffect", {{"pick", pick}, {"effect", std::move(inner)}});
}
// `pushes` : (origine, destination) ; destination nulle si la flotte ne peut aller nulle part.
inline json polyphemus_effect(int island, const std::vector<std::pair<Hex, std::optional<Hex>>>& pushes) {
    json list = json::array();
    for (const auto& [from, to] : pushes) list.push_back(json::array({hex(from), to ? hex(*to) : json(nullptr)}));
    return effect("PolyphemusEffect", {{"island", island}, {"pushes", list}});
}

}  // namespace iraklia::actions
