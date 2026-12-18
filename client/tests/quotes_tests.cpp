// Citations (1.0.6) : tirage sans répétition, texte du toast, et le fichier livré (assets/quotes.json).
#include "quotes.hpp"

#include <cstdio>
#include <filesystem>
#include <cstdlib>
#include <fstream>
#include <set>

using namespace iraklia;
using nlohmann::json;

#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

int main(int argc, char** argv) {
    // Tirage : chaque citation une fois avant qu'une autre ne revienne ; reset repart de zéro.
    {
        QuoteDeck deck;
        deck.load(json{{"priest", json::array({{{"text", "a"}}, {{"text", "b"}}, {{"text", "c"}}})}});
        CHECK(deck.size("priest") == 3 && deck.empty("philosopher"));
        std::mt19937 rng(7);
        std::set<std::string> seen;
        for (int i = 0; i < 3; ++i) seen.insert(deck.draw("priest", rng)->text);
        CHECK(seen.size() == 3);
        CHECK(deck.draw("priest", rng) != nullptr);  // tout est passé : le tirage recommence
        CHECK(deck.draw("philosopher", rng) == nullptr);
        deck.reset();
        seen.clear();
        for (int i = 0; i < 3; ++i) seen.insert(deck.draw("priest", rng)->text);
        CHECK(seen.size() == 3);
    }
    {  // citation lue (1.0.7) : fichier facultatif
        QuoteDeck deck;
        deck.load(json{{"priest", json::array({{{"text", "a"}, {"voice", "pretre_01.ogg"}}})}, {"philosopher", json::array({{{"text", "b"}}})}});
        std::mt19937 rng(1);
        CHECK(deck.draw("priest", rng)->voice == "pretre_01.ogg");
        CHECK(deck.draw("philosopher", rng)->voice.empty());
    }
    // Toast : l'achat, la citation entre guillemets, sa source.
    {
        const Quote q{"Texte.", "Homère, Iliade, chant I, trad. Leconte de Lisle"};
        CHECK(quote_toast("priest", 1, q) == "Vous avez obtenu un prêtre.\n« Texte. »\n— Homère, Iliade, chant I, trad. Leconte de Lisle");
        CHECK(quote_toast("philosopher", 2, q).rfind("Vous avez obtenu 2 philosophes.", 0) == 0);
        CHECK(quote_toast("priest", 1, Quote{"T", ""}) == "Vous avez obtenu un prêtre.\n« T »");
        CHECK(quote_toast("philosopher", 1, Quote{"une vie sans examen n’est pas une vie", ""}) ==
              "Vous avez obtenu un philosophe.\n« … une vie sans examen n’est pas une vie … »");  // extrait de phrase
        CHECK(quote_toast("philosopher", 1, Quote{"les lois ressemblent à des toiles.", ""}) ==
              "Vous avez obtenu un philosophe.\n« … les lois ressemblent à des toiles. »");
    }
    {   // Code Konami : la suite entière, une seule fois ; une erreur repart de zéro ; « haut » en trop pardonné.
        const auto run = [](KonamiCode& k, std::string_view keys) {
            int hits = 0;
            for (const char c : keys) hits += k.feed(c) ? 1 : 0;
            return hits;
        };
        KonamiCode k;
        CHECK(run(k, "UUDDLRLRBA") == 1);
        CHECK(run(k, "UUDDLRLRB") == 0 && run(k, "A") == 1);
        CHECK(run(k, "UUDDLRLRAB") == 0);
        CHECK(run(k, "UUUUDDLRLRBA") == 1);
        CHECK(run(k, "UUDDLRLRBUUDDLRLRBA") == 1);
        CHECK(run(k, "UUD0DLRLRBA") == 0);
    }
    // Le fichier livré : assez de citations, chacune avec une source et un lien vers le texte copié.
    if (argc > 1) {
        std::ifstream in(argv[1]);
        CHECK(in);
        const json j = json::parse(in);
        QuoteDeck deck;
        deck.load(j);
        CHECK(deck.size("priest") >= 18 && deck.size("philosopher") >= 17);  // 18 prêtres, 17 philosophes au plus par partie
        CHECK(deck.size("virtue") >= 1);  // code Konami
        for (const char* kind : {"priest", "philosopher", "virtue"})
            for (const auto& q : j[kind]) {
                CHECK(!q.value("text", "").empty() && !q.value("source", "").empty());
                CHECK(q.value("url", "").rfind("https://", 0) == 0);
                CHECK(q.value("text", "").size() <= 320);  // une phrase, pas un paragraphe
                if (const std::string voice = q.value("voice", ""); !voice.empty())  // citation lue (1.0.7)
                    CHECK(std::filesystem::exists(std::filesystem::path(argv[1]).parent_path() / "sounds" / "citations" / voice));
            }
    }
    std::printf("quotes : ok\n");
    return 0;
}
