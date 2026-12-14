// Toasts : durée de vie, survol, fermeture, empilement et animation (sans fenêtre).
#include "toasts.hpp"

#include <cstdio>
#include <cstdlib>

using namespace iraklia;

#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

namespace {
void run(Toasts& toasts, float seconds) {
    for (float t = 0.f; t < seconds; t += 1.f / 60.f) toasts.update(1.f / 60.f);
}
}  // namespace

int main() {
    // Entrée : hors champ à droite et transparent, puis en place et opaque ; sortie symétrique.
    {
        Toast t;
        t.life = 4.f;
        CHECK(Toasts::slide(t) == 1.f && Toasts::alpha(t) == 0.f);
        t.age = Toasts::kEnter;
        CHECK(Toasts::slide(t) == 0.f && Toasts::alpha(t) == 1.f);
        t.age = 2.f;
        CHECK(Toasts::slide(t) == 0.f && Toasts::alpha(t) == 1.f && Toasts::remaining(t) == 0.5f);
        t.age = t.life;
        CHECK(Toasts::slide(t) == 1.f && Toasts::alpha(t) == 0.f);
        CHECK(Toasts::ease_out(0.f) == 0.f && Toasts::ease_out(1.f) == 1.f && Toasts::ease_out(0.5f) > 0.5f);
    }

    // Disparaît seul après sa durée ; un toast survolé ne vieillit pas.
    {
        Toasts toasts;
        toasts.push(Toast::Kind::info, "a");
        toasts.push(Toast::Kind::error, "b");
        CHECK(toasts.items().size() == 2);
        toasts.items()[1].hovered = true;
        run(toasts, Toasts::default_life(Toast::Kind::info) + 0.1f);
        CHECK(toasts.items().size() == 1 && toasts.items()[0].text == "b");
        CHECK(toasts.items()[0].age == 0.f);
        toasts.items()[0].hovered = false;
        run(toasts, Toasts::default_life(Toast::Kind::error) + 0.1f);
        CHECK(toasts.empty());
    }

    // Un clic le fait partir : il joue sa sortie, puis disparaît.
    {
        Toasts toasts;
        toasts.push(Toast::Kind::announce, "Griffon");
        run(toasts, 1.f);
        toasts.dismiss(toasts.items()[0].id);
        CHECK(toasts.items().size() == 1 && Toasts::alpha(toasts.items()[0]) > 0.9f);
        run(toasts, Toasts::kExit + 0.05f);
        CHECK(toasts.empty());

        // le clic se fait souris dessus : le toast survolé doit quand même partir
        toasts.push(Toast::Kind::error, "refus");
        run(toasts, 1.f);
        toasts.items()[0].hovered = true;
        toasts.dismiss(toasts.items()[0].id);
        run(toasts, Toasts::kExit + 0.05f);
        CHECK(toasts.empty());
    }

    // Même message répété : un seul toast, « x2 », relancé.
    {
        Toasts toasts;
        toasts.push(Toast::Kind::error, "erreur réseau");
        run(toasts, 3.f);
        toasts.push(Toast::Kind::error, "erreur réseau");
        CHECK(toasts.items().size() == 1 && toasts.items()[0].count == 2 && toasts.items()[0].age <= Toasts::kEnter);
        toasts.push(Toast::Kind::info, "erreur réseau");  // autre genre : autre toast
        CHECK(toasts.items().size() == 2);
    }

    // Empilement : chacun sous le précédent ; quand le premier part, les autres remontent en douceur.
    {
        Toasts toasts;
        for (const char* s : {"1", "2", "3"}) toasts.push(Toast::Kind::info, s);
        for (auto& t : toasts.items()) t.height = 50.f;
        run(toasts, 1.f);
        CHECK(toasts.items()[1].y > 57.f && toasts.items()[1].y < 59.f);   // 50 + 8
        CHECK(toasts.items()[2].y > 115.f && toasts.items()[2].y < 117.f);  // 2 x 58
        toasts.dismiss(toasts.items()[0].id);
        run(toasts, Toasts::kExit + 0.05f);
        CHECK(toasts.items().size() == 2 && toasts.items()[0].text == "2");
        const float mid = toasts.items()[0].y;
        CHECK(mid > 0.f);  // pas de saut : il remonte progressivement
        run(toasts, 1.f);
        CHECK(toasts.items()[0].y < 0.5f && toasts.items()[1].y > 57.f && toasts.items()[1].y < 59.f);
    }

    // Au plus kMax toasts : les plus anciens partent.
    {
        Toasts toasts;
        for (int i = 0; i < 8; ++i) toasts.push(Toast::Kind::info, std::to_string(i));
        CHECK(toasts.items().size() == Toasts::kMax && toasts.items().back().text == "7");
        CHECK(toasts.items().front().text == std::to_string(8 - Toasts::kMax));
    }
    // Historique : chaque toast y entre une fois (illustration comprise), même chassé avant d'être affiché ;
    // un message répété (x2) n'y entre pas deux fois.
    {
        Toasts toasts;
        auto& g = toasts.push(Toast::Kind::announce, "Géant");
        g.creature = "giant";
        g.islands = {5};
        toasts.push(Toast::Kind::announce, "Géant");
        run(toasts, 0.1f);
        CHECK(toasts.history().size() == 1 && toasts.history()[0].creature == "giant" && toasts.history()[0].islands == std::vector<int>{5});
        for (int i = 0; i < 8; ++i) toasts.push(Toast::Kind::info, std::to_string(i));
        run(toasts, 0.1f);
        CHECK(toasts.history().size() == 9 && toasts.history().back().text == "7");
    }

    // Annulation du tour : les toasts des coups annulés sont marqués, affichés comme dans l'historique ;
    // le toast du retour en arrière, lui, ne l'est pas, et un coup annulé ne compte qu'une fois.
    {
        Toasts toasts;
        toasts.begin_group();
        toasts.push(Toast::Kind::announce, "début de tour");  // coup d'un autre joueur, avant
        toasts.end_group();
        toasts.push(Toast::Kind::error, "refus hors groupe");  // erreur du serveur : aucun groupe
        for (const char* text : {"coup 1", "coup 2", "coup 3"}) {
            toasts.begin_group();
            toasts.push(Toast::Kind::info, text);
            toasts.end_group();
            run(toasts, 0.05f);  // les premiers sont déjà copiés dans l'historique
        }
        toasts.begin_group();  // la mise à jour du retour en arrière
        CHECK(toasts.mark_undone(2) == 2);
        toasts.push(Toast::Kind::announce, "retour en arrière");
        toasts.end_group();
        run(toasts, 0.05f);
        const auto undone = [&](const std::string& text) {
            for (const Toast& t : toasts.history())
                if (t.text == text) return t.undone;
            return false;
        };
        CHECK(undone("coup 2") && undone("coup 3"));
        CHECK(!undone("coup 1") && !undone("début de tour") && !undone("refus hors groupe") && !undone("retour en arrière"));
        for (const Toast& t : toasts.items())
            CHECK(t.undone == (t.text == "coup 2" || t.text == "coup 3"));  // les affichés aussi
        toasts.begin_group();
        CHECK(toasts.mark_undone(1) == 1);  // le coup suivant à annuler est « coup 1 »
        toasts.end_group();
        CHECK(undone("coup 1") && !undone("début de tour"));
    }
    // Toasts persistants (façon Civilization 5) : ils entrent, puis restent jusqu'à leur fermeture ;
    // repassés en mode normal, ils reprennent leur vieillissement.
    {
        Toasts toasts;
        toasts.set_persistent(true);
        toasts.push(Toast::Kind::info, "reste");
        run(toasts, 60.f);
        CHECK(toasts.items().size() == 1);
        CHECK(Toasts::slide(toasts.items()[0]) == 0.f && Toasts::alpha(toasts.items()[0]) == 1.f);  // bien entré
        toasts.dismiss(toasts.items()[0].id);  // clic droit
        run(toasts, Toasts::kExit + 0.1f);
        CHECK(toasts.empty());
        toasts.push(Toast::Kind::info, "puis s'efface");
        run(toasts, 30.f);
        toasts.set_persistent(false);
        run(toasts, Toasts::default_life(Toast::Kind::info) + 0.1f);
        CHECK(toasts.empty());
        CHECK(toasts.history().size() == 2);  // les deux sont restés dans l'historique
    }
    std::printf("toasts : OK\n");
    return 0;
}
