// Toasts: lifetime, hover, closing, stacking and animation (no window).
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
    // Entry: off screen to the right and transparent, then in place and opaque; exit is symmetric.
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

    // Disappears on its own after its lifetime; a hovered toast does not age.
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

    // A click dismisses it: it plays its exit, then disappears.
    {
        Toasts toasts;
        toasts.push(Toast::Kind::announce, "Griffon");
        run(toasts, 1.f);
        toasts.dismiss(toasts.items()[0].id);
        CHECK(toasts.items().size() == 1 && Toasts::alpha(toasts.items()[0]) > 0.9f);
        run(toasts, Toasts::kExit + 0.05f);
        CHECK(toasts.empty());

        // the click happens with the mouse over it: the hovered toast must still leave
        toasts.push(Toast::Kind::error, "refus");
        run(toasts, 1.f);
        toasts.items()[0].hovered = true;
        toasts.dismiss(toasts.items()[0].id);
        run(toasts, Toasts::kExit + 0.05f);
        CHECK(toasts.empty());
    }

    // Same message repeated: a single toast, "x2", restarted.
    {
        Toasts toasts;
        toasts.push(Toast::Kind::error, "erreur réseau");
        run(toasts, 3.f);
        toasts.push(Toast::Kind::error, "erreur réseau");
        CHECK(toasts.items().size() == 1 && toasts.items()[0].count == 2 && toasts.items()[0].age <= Toasts::kEnter);
        toasts.push(Toast::Kind::info, "erreur réseau");  // different kind: different toast
        CHECK(toasts.items().size() == 2);
    }

    // Stacking: each below the previous; when the first leaves, the others slide up smoothly.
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
        CHECK(mid > 0.f);  // no jump: it moves up gradually
        run(toasts, 1.f);
        CHECK(toasts.items()[0].y < 0.5f && toasts.items()[1].y > 57.f && toasts.items()[1].y < 59.f);
    }

    // At most kMax toasts: the oldest leave.
    {
        Toasts toasts;
        for (int i = 0; i < 8; ++i) toasts.push(Toast::Kind::info, std::to_string(i));
        CHECK(toasts.items().size() == Toasts::kMax && toasts.items().back().text == "7");
        CHECK(toasts.items().front().text == std::to_string(8 - Toasts::kMax));
    }
    // History: each toast goes in once (illustration included), even if pushed out before being shown;
    // a repeated message (x2) does not go in twice.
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

    // Turn undo: toasts of undone moves are marked, both shown and in the history;
    // the undo's own toast is not, and an undone move counts only once.
    {
        Toasts toasts;
        toasts.begin_group();
        toasts.push(Toast::Kind::announce, "début de tour");  // another player's move, before
        toasts.end_group();
        toasts.push(Toast::Kind::error, "refus hors groupe");  // server error: no group
        for (const char* text : {"coup 1", "coup 2", "coup 3"}) {
            toasts.begin_group();
            toasts.push(Toast::Kind::info, text);
            toasts.end_group();
            run(toasts, 0.05f);  // the first ones are already copied to the history
        }
        toasts.begin_group();  // the undo's update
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
            CHECK(t.undone == (t.text == "coup 2" || t.text == "coup 3"));  // the shown ones too
        toasts.begin_group();
        CHECK(toasts.mark_undone(1) == 1);  // the next move to undo is "coup 1"
        toasts.end_group();
        CHECK(undone("coup 1") && !undone("début de tour"));
    }
    // Persistent toasts (Civilization 5 style): they enter, then stay until closed;
    // switched back to normal mode, they resume aging.
    {
        Toasts toasts;
        toasts.set_persistent(true);
        toasts.push(Toast::Kind::info, "reste");
        run(toasts, 60.f);
        CHECK(toasts.items().size() == 1);
        CHECK(Toasts::slide(toasts.items()[0]) == 0.f && Toasts::alpha(toasts.items()[0]) == 1.f);  // fully entered
        toasts.dismiss(toasts.items()[0].id);  // right click
        run(toasts, Toasts::kExit + 0.1f);
        CHECK(toasts.empty());
        toasts.push(Toast::Kind::info, "puis s'efface");
        run(toasts, 30.f);
        toasts.set_persistent(false);
        run(toasts, Toasts::default_life(Toast::Kind::info) + 0.1f);
        CHECK(toasts.empty());
        CHECK(toasts.history().size() == 2);  // both stayed in the history
    }
    std::printf("toasts : OK\n");
    return 0;
}
