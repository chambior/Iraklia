// Fiche des créatures : 17 cartes, identifiants uniques, recherche par identifiant.
#include "creature_info.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>

using namespace iraklia;

#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

int main() {
    constexpr std::size_t n = sizeof kCreatures / sizeof kCreatures[0];
    CHECK(n == 17);
    std::set<std::string> ids, names;
    int figurines = 0;
    for (const auto& c : kCreatures) {
        CHECK(c.id && *c.id && c.name && *c.name && c.effect && *c.effect);
        CHECK(ids.insert(c.id).second);    // identifiants uniques
        CHECK(names.insert(c.name).second);  // noms uniques
        CHECK(creature_info(c.id) == &c);
        CHECK(creature_name(c.id) == c.name);
        figurines += c.figurine ? 1 : 0;
    }
    CHECK(figurines == 5);  // Minotaure, Méduse, Chiron, Polyphème, Kraken

    CHECK(creature_info("nope") == nullptr);
    CHECK(creature_info("") == nullptr);
    CHECK(creature_name("nope") == "nope");  // inconnue : on affiche l'identifiant tel quel
    CHECK(std::strcmp(creature_info("fates")->name, "Les Grées") == 0);
    CHECK(creature_info("kraken")->figurine && !creature_info("harpy")->figurine);
    std::puts("ok");
}
