// Vérifie que les actions construites par le client sont celles du fichier de référence partagé
// avec les tests Python (client/tests/data/actions.json).
#include "actions.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>

using namespace iraklia;
namespace a = iraklia::actions;

#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

int main() {
    std::ifstream in(ACTIONS_FIXTURE);
    CHECK(in.good());
    std::map<std::string, nlohmann::json> expected;
    for (const auto& e : nlohmann::json::parse(in)) expected[e.at("name")] = e.at("action");

    const std::map<std::string, nlohmann::json> built{
        {"place_bid", a::place_bid(2, "zeus", 3)},
        {"end_turn", a::end_turn(1)},
        {"end_turn_apollo", a::end_turn(1, 4)},
        {"recruit_fleets", a::recruit_fleets(1, {{3, 4}, {0, 1}})},
        {"recruit_troops", a::recruit_troops(1, {2, 3})},
        {"recruit_priests", a::recruit_priests(1, 2)},
        {"recruit_philosophers", a::recruit_philosophers(1, 1, {})},
        {"build", a::build(1, 2, 0)},
        {"build_metropolis", a::build(1, 2, 1, 5)},
        {"move_fleets", a::move_fleets(3, {3, 4}, 2, {{{4, 5}, 1, 0}, {{5, 6}, 0, 1}})},
        {"move_troops", a::move_troops(2, 1, 6, 3)},
        {"retreat_sea", a::retreat_sea(2, {1, 2})},
        {"retreat_land", a::retreat_land(2, 7)},
        {"stand", a::stand(2)},
        {"replace_creature", a::replace_creature(4, 1)},
    };
    CHECK(built.size() == expected.size());
    for (const auto& [name, json] : built) {
        const auto it = expected.find(name);
        if (it == expected.end() || it->second != json) {
            std::printf("FAIL %s\n  attendu : %s\n  produit : %s\n", name.c_str(),
                        it == expected.end() ? "(absent)" : it->second.dump().c_str(), json.dump().c_str());
            return 1;
        }
    }
    std::puts("ok");
}
