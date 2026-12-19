// Quotes (1.0.6): drawing without repetition, toast text, and the shipped file (assets/quotes.json).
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
    // Drawing: each quote once before any comes back; reset starts over.
    {
        QuoteDeck deck;
        deck.load(json{{"priest", json::array({{{"text", "a"}}, {{"text", "b"}}, {{"text", "c"}}})}});
        CHECK(deck.size("priest") == 3 && deck.empty("philosopher"));
        std::mt19937 rng(7);
        std::set<std::string> seen;
        for (int i = 0; i < 3; ++i) seen.insert(deck.draw("priest", rng)->text);
        CHECK(seen.size() == 3);
        CHECK(deck.draw("priest", rng) != nullptr);  // all used: drawing starts over
        CHECK(deck.draw("philosopher", rng) == nullptr);
        deck.reset();
        seen.clear();
        for (int i = 0; i < 3; ++i) seen.insert(deck.draw("priest", rng)->text);
        CHECK(seen.size() == 3);
    }
    {  // spoken quote (1.0.7): optional file
        QuoteDeck deck;
        deck.load(json{{"priest", json::array({{{"text", "a"}, {"voice", "pretre_01.ogg"}}})}, {"philosopher", json::array({{{"text", "b"}}})}});
        std::mt19937 rng(1);
        CHECK(deck.draw("priest", rng)->voice == "pretre_01.ogg");
        CHECK(deck.draw("philosopher", rng)->voice.empty());
    }
    // Toast: the purchase, the quote in guillemets, its source.
    {
        const Quote q{"Texte.", "Homère, Iliade, chant I, trad. Leconte de Lisle"};
        CHECK(quote_toast("priest", 1, q) == "Vous avez obtenu un prêtre.\n« Texte. »\n— Homère, Iliade, chant I, trad. Leconte de Lisle");
        CHECK(quote_toast("philosopher", 2, q).rfind("Vous avez obtenu 2 philosophes.", 0) == 0);
        CHECK(quote_toast("priest", 1, Quote{"T", ""}) == "Vous avez obtenu un prêtre.\n« T »");
        CHECK(quote_toast("philosopher", 1, Quote{"une vie sans examen n’est pas une vie", ""}) ==
              "Vous avez obtenu un philosophe.\n« … une vie sans examen n’est pas une vie … »");  // sentence excerpt
        CHECK(quote_toast("philosopher", 1, Quote{"les lois ressemblent à des toiles.", ""}) ==
              "Vous avez obtenu un philosophe.\n« … les lois ressemblent à des toiles. »");
    }
    {   // English (1.1.1): the "en" version, no voice; French text (no voice) when a quote has none; English toast.
        QuoteDeck deck;
        deck.load(json{{"priest", json::array({{{"text", "Texte."}, {"source", "Homère"}, {"url", "https://fr"}, {"voice", "priest_01.ogg"},
                                                {"en", {{"text", "Text."}, {"source", "Homer"}, {"url", "https://en"}}}}})},
                       {"philosopher", json::array({{{"text", "Seul."}, {"voice", "philosopher_01.ogg"}}})}});
        std::mt19937 rng(3);
        i18n::set_lang(i18n::Lang::en);
        const Quote* q = deck.draw("priest", rng);
        CHECK(q->text == "Text." && q->source == "Homer" && q->url == "https://en" && q->voice.empty());
        const Quote* p = deck.draw("philosopher", rng);
        CHECK(p->text == "Seul." && p->voice.empty());
        CHECK(quote_toast("priest", 1, *q) == "You got a Priest.\n“Text.”\n— Homer");
        CHECK(quote_toast("philosopher", 3, *q).rfind("You got 3 Philosophers.\n", 0) == 0);
        CHECK(quote_toast("priest", 1, Quote{"the unexamined life is not worth living", ""}) ==
              "You got a Priest.\n“… the unexamined life is not worth living …”");
        CHECK(quote_toast("priest", 1, Quote{"One whom heaven befriends is in himself a host", ""}) ==
              "You got a Priest.\n“One whom heaven befriends is in himself a host …”");  // cut before the end
        i18n::set_lang(i18n::Lang::fr);
        deck.reset();
        q = deck.draw("priest", rng);
        CHECK(q->text == "Texte." && q->voice == "priest_01.ogg");
        CHECK(quote_toast("priest", 1, *q) == "Vous avez obtenu un prêtre.\n« Texte. »\n— Homère");
    }
    {   // Konami code: the whole sequence, only once; a mistake starts over; an extra "up" is forgiven.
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
    // The shipped file: enough quotes, each with a source and a link to the copied text.
    if (argc > 1) {
        std::ifstream in(argv[1]);
        CHECK(in);
        const json j = json::parse(in);
        QuoteDeck deck;
        deck.load(j);
        CHECK(deck.size("priest") >= 18 && deck.size("philosopher") >= 17);  // at most 18 Priests, 17 Philosophers per game
        CHECK(deck.size("virtue") >= 1);  // Konami code
        for (const char* kind : {"priest", "philosopher", "virtue"})
            for (const auto& q : j[kind]) {
                CHECK(!q.value("text", "").empty() && !q.value("source", "").empty());
                CHECK(q.value("url", "").rfind("https://", 0) == 0);
                CHECK(q.value("text", "").size() <= 320);  // a sentence, not a paragraph
                if (const std::string voice = q.value("voice", ""); !voice.empty())  // spoken quote (1.0.7)
                    CHECK(std::filesystem::exists(std::filesystem::path(argv[1]).parent_path() / "sounds" / "citations" / voice));
                // English (1.1.1): the same passage in an English translation, with its source and link, no voice.
                CHECK(q.contains("en") && q["en"].is_object());
                const json& en = q["en"];
                CHECK(!en.value("text", "").empty() && !en.value("source", "").empty());
                CHECK(en.value("url", "").rfind("https://", 0) == 0);
                CHECK(en.value("text", "").size() <= 320);
                CHECK(!en.contains("voice"));
            }
        i18n::set_lang(i18n::Lang::en);  // in English, every drawn quote is the English one, without a voice
        for (const char* kind : {"priest", "philosopher", "virtue"}) {
            deck.reset();
            std::mt19937 rng(5);
            std::set<std::string> texts;
            for (std::size_t i = 0; i < deck.size(kind); ++i) {
                const Quote* q = deck.draw(kind, rng);
                CHECK(q->voice.empty() && q->url.find("fr.wikisource.org") == std::string::npos);
                texts.insert(q->text);
            }
            CHECK(texts.size() == deck.size(kind));
        }
        i18n::set_lang(i18n::Lang::fr);
    }
    std::printf("quotes : ok\n");
    return 0;
}
