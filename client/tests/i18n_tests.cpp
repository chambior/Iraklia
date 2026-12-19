// Game language: tag parsing, setting resolution, lookup and formatting (i18n.hpp).

#include "i18n.hpp"

#include <cstdio>
#include <cstring>
#include <string>

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        ++failures;
    }
}

}  // namespace

int main() {
    using namespace iraklia::i18n;

    // Tags
    check(parse("fr") == Lang::fr, "fr");
    check(parse("fr-FR") == Lang::fr, "fr-FR");
    check(parse("fr_CA.UTF-8") == Lang::fr, "fr_CA.UTF-8");
    check(parse("EN-us") == Lang::en, "EN-us");
    check(parse("en") == Lang::en, "en");
    check(!parse("de-DE"), "de-DE unsupported");
    check(!parse("C"), "C locale");
    check(!parse(""), "empty");
    check(!parse("french"), "a word is not a tag");

    // Setting: explicit choice, otherwise the system's (French or English in any case)
    check(resolve("fr") == Lang::fr, "setting fr");
    check(resolve("en") == Lang::en, "setting en");
    const Lang sys = resolve("");
    check(sys == Lang::fr || sys == Lang::en, "system language is supported");

    // Lookup: French by default, English once selected, French when the catalog lacks the text
    check(lang() == Lang::fr, "French by default");
    check(std::strcmp(tr("Langue"), "Langue") == 0, "fr: text unchanged");
    set_lang(Lang::en);
    check(std::strcmp(tr("Langue"), "Language") == 0, "en: catalog entry");
    check(std::strcmp(tr("Langue##settings"), "Language##settings") == 0, "en: ImGui id suffix kept");
    check(tr("Langue##settings") == tr("Langue##settings"), "en: suffixed label interned once");
    check(std::strcmp(tr("Texte absent du catalogue"), "Texte absent du catalogue") == 0, "en: missing entry falls back");
    check(tr(std::string("Langue")) == "Language", "std::string overload");
    set_lang(Lang::fr);

    // Formatting
    check(format("{} PO, joueur {}", {"3", "Ana"}) == "3 PO, joueur Ana", "sequential placeholders");
    check(format("{1} before {0}", {"a", "b"}) == "b before a", "positional placeholders");
    check(format("{{literal}} {}", {"x"}) == "{literal} x", "escaped braces");
    check(format("{} {}", {"only"}) == "only {}", "missing argument stays visible");
    check(format("{x}", {"a"}) == "{x}", "named placeholder stays visible");
    check(trf("{} et {}", {"a", "b"}) == "a et b", "trf in French");

    if (failures == 0) std::printf("i18n: OK\n");
    return failures == 0 ? 0 : 1;
}
