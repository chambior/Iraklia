// Piste des offrandes : géométrie des clics (sans fenêtre) et montants jusqu'à 20.
#include "game_view.hpp"
#include "track_view.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

using namespace iraklia;

#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

int main() {
    std::ifstream in(STATE_FIXTURE);
    CHECK(in.good());
    const GameView view = game_view_from_json(nlohmann::json::parse(in));
    const sf::FloatRect area({340.f, 0.f}, {480.f, 750.f});

    CHECK(bid_amount(3, false) == 3 && bid_amount(3, true) == 13 && bid_amount(10, true) == 20);

    // Chaque case de chaque dieu en jeu est trouvable, et seulement elle : on balaie la zone.
    int numbered = 0, plus10 = 0, apollo = 0;
    for (float y = 0; y < 750.f; y += 2.f)
        for (float x = 340.f; x < 820.f; x += 2.f)
            if (const auto h = track_hit(view, area, {x, y})) {
                if (h->god == "apollo") ++apollo;
                else if (h->plus10) { CHECK(h->amount == 0); ++plus10; }
                else { CHECK(h->amount >= 1 && h->amount <= 10); ++numbered; }
            }
    CHECK(apollo > 0 && plus10 > 0 && numbered > plus10);
    CHECK(!track_hit(view, area, {5.f, 5.f}));  // hors de la piste
    // Les lignes suivent l'ordre du tirage (gods_visible), de haut en bas.
    GameView shuffled = view;
    shuffled.gods_visible = {"ares", "poseidon", "athena", "zeus"};
    std::vector<std::string> seen;
    for (float y = 0; y < 750.f; y += 2.f)
        if (const auto h = track_hit(shuffled, area, {340.f + 10.f + 70.f + 18.f, y}); h && h->god != "apollo" && (seen.empty() || seen.back() != h->god))
            seen.push_back(h->god);
    CHECK((seen == std::vector<std::string>{"ares", "poseidon", "athena", "zeus"}));
    // La réserve est calculée depuis l'état : jamais négative, jamais au-delà de 8.
    for (const auto& p : view.players) {
        const auto r = reserve_of(view, p.id);
        CHECK(r.fleets >= 0 && r.fleets <= 8 && r.troops >= 0 && r.troops <= 8);
    }
    std::puts("ok");
}
