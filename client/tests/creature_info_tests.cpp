// Creature table: 17 cards, unique ids, lookup by id.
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
        CHECK(ids.insert(c.id).second);    // unique ids
        CHECK(names.insert(c.name).second);  // unique names
        CHECK(creature_info(c.id) == &c);
        CHECK(creature_name(c.id) == c.name);
        figurines += c.figurine ? 1 : 0;
    }
    CHECK(figurines == 5);  // Minotaur, Medusa, Chiron, Polyphemus, Kraken

    CHECK(creature_info("nope") == nullptr);
    CHECK(creature_info("") == nullptr);
    CHECK(creature_name("nope") == "nope");  // unknown: the id is shown as is
    CHECK(std::strcmp(creature_info("fates")->name, "Les Grées") == 0);
    CHECK(creature_info("kraken")->figurine && !creature_info("harpy")->figurine);
    CHECK(std::strcmp(creature_effect(*creature_info("fates")), "Touche de nouveau ses revenus.") == 0);

    // English (1.1.1): every name and effect has a translation; unknown ids stay as they are.
    i18n::set_lang(i18n::Lang::en);
    std::set<std::string> en_names;
    for (const auto& c : kCreatures) {
        CHECK(creature_name(c.id) != c.name || std::strcmp(c.name, "Sphinx") == 0 || std::strcmp(c.name, "Chiron") == 0 ||
              std::strcmp(c.name, "Kraken") == 0 || std::strcmp(c.name, "Pan") == 0);
        CHECK(std::strcmp(creature_effect(c), c.effect) != 0);
        CHECK(en_names.insert(creature_name(c.id)).second);
    }
    CHECK(creature_name("fates") == "The Graeae" && creature_name("sylph") == "Zephyr" && creature_name("satyr") == "Pan");
    CHECK(creature_name("nope") == "nope");
    i18n::set_lang(i18n::Lang::fr);
    CHECK(creature_name("fates") == "Les Grées");
    std::puts("ok");
}
