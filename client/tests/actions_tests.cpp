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
        {"buy_fates", a::buy_creature(2, 0, a::fates_effect())},
        {"buy_griffin", a::buy_creature(2, 1, a::griffin_effect(3))},
        {"buy_dryad", a::buy_creature(2, 2, a::dryad_effect(4))},
        {"buy_satyr", a::buy_creature(2, 0, a::satyr_effect(4, 6))},
        {"buy_harpy", a::buy_creature(2, 1, a::harpy_effect(5))},
        {"buy_giant", a::buy_creature(2, 2, a::giant_effect(5, 1))},
        {"buy_medusa", a::buy_creature(2, 0, a::figurine_effect("medusa", 7))},
        {"buy_pegasus", a::buy_creature(2, 1, a::pegasus_effect(1, 2, 2))},
        {"buy_siren", a::buy_creature(2, 2, a::siren_effect({3, 4}, Hex{5, 6}))},
        {"buy_kraken", a::buy_creature(2, 0, a::kraken_effect({3, 4}, {{4, 4}, {5, 5}}))},
        {"buy_cyclops", a::buy_creature(2, 1, a::cyclops_effect(3, 0, "port"))},
        {"buy_cyclops_metropolis", a::buy_creature(2, 1, a::cyclops_effect(3, 0, "port", 5, {{3, 0}, {4, 1}, {4, 0}, {5, 1}}))},
        {"buy_sphinx", a::buy_creature(2, 2, a::sphinx_effect({{3, 4}}, {5, 6}, 1, 0))},
        {"buy_sylph", a::buy_creature(2, 0, a::sylph_effect({{{3, 4}, {4, 4}, 2}, {{4, 4}, {5, 4}, 1}}))},
        {"buy_chimera", a::buy_creature(2, 1, a::chimera_effect("harpy", a::harpy_effect(5)))},
        {"buy_polyphemus", a::buy_creature(2, 2, a::polyphemus_effect(4, {{Hex{1, 2}, Hex{2, 2}}, {Hex{3, 3}, std::nullopt}}))},
        {"buy_no_effect", a::buy_creature(2, 0, a::no_effect())},
        {"buy_chimera_no_effect", a::buy_creature(2, 1, a::chimera_effect("dryad", a::no_effect()))},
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
