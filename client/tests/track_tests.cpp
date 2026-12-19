// Offerings track: click geometry (no window) and amounts up to 20.
#include "board_view.hpp"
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

    // Gallery (discard pile, Chimera): all cards fit in the window, without overlapping.
    for (const std::size_t n : {std::size_t{0}, std::size_t{1}, std::size_t{7}, std::size_t{18}}) {
        const sf::Vector2f win{1600.f, 900.f};
        const auto rects = gallery_layout(win, n);
        CHECK(rects.size() == n);
        for (std::size_t i = 0; i < n; ++i) {
            const auto& r = rects[i];
            CHECK(r.position.x >= 0.f && r.position.y >= 0.f && r.position.x + r.size.x <= win.x && r.position.y + r.size.y <= win.y);
            for (std::size_t j = i + 1; j < n; ++j) CHECK(!r.findIntersection(rects[j]).has_value());
            CHECK(gallery_hit(win, n, r.position + r.size / 2.f) == i);
        }
        CHECK(!gallery_hit(win, n, {2.f, 2.f}).has_value());  // a click on empty space: nothing (closes, or cancels the Chimera)
    }
    // A god's row (the "your turn" darkening): inside the gods area, without overlap,
    // and a click in the middle of a box of that row hits that god.
    {
        const sf::FloatRect gods = gods_area(area);
        std::vector<sf::FloatRect> rows;
        for (const auto& god : view.gods_visible) {
            const sf::FloatRect r = god_row(view, area, god);
            CHECK(r.size.x > 0.f && r.size.y > 0.f);
            constexpr float eps = 0.5f;  // fully inside the gods area (to within half a pixel: floating-point math)
            CHECK(r.position.x >= gods.position.x - eps && r.position.y >= gods.position.y - eps &&
                  r.position.x + r.size.x <= gods.position.x + gods.size.x + eps &&
                  r.position.y + r.size.y <= gods.position.y + gods.size.y + eps);
            for (const auto& other : rows) CHECK(!other.findIntersection(r).has_value() || other.findIntersection(r)->size.y < 1.f);
            rows.push_back(r);
            bool hit = false;  // some box of the row hits this god
            for (float x = r.position.x; x < r.position.x + r.size.x && !hit; x += 2.f)
                for (float y = r.position.y; y < r.position.y + r.size.y && !hit; y += 2.f)
                    if (const auto h = track_hit(view, area, {x, y}); h && h->god == god) hit = true;
            CHECK(hit || !god_row(view, area, god).size.x);
        }
        const sf::FloatRect apollo = god_row(view, area, "apollo");
        CHECK(apollo.size.y > 0.f && gods.findIntersection(apollo).has_value());
        CHECK(god_row(view, area, "dragon").size.x == 0.f);
    }
    // Temple discounts left: the player's Temples and Metropolises, minus those used this round
    // (players[].temples_used), or this turn for the acting player with a server older than 1.0.4.
    {
        GameView tv;
        tv.players = {PlayerInfo{1, 10, 0, 0, 1}, PlayerInfo{2, std::nullopt, 0, 0, 0}};
        tv.island_owner = {{1, 1}, {2, 1}, {3, 2}};
        tv.buildings[1] = {std::string("temple"), std::nullopt};
        tv.buildings[2] = {std::string("metropolis"), std::nullopt};
        tv.buildings[3] = {std::string("temple")};
        int owned = 0;
        CHECK(temple_discounts_left(tv, 1, &owned) == 1 && owned == 2);
        CHECK(temple_discounts_left(tv, 2, &owned) == 1 && owned == 1);
        tv.phase = "actions";
        tv.action_order = {{2, "zeus"}};
        tv.action_cursor = 0;
        tv.turn_temple_used = 1;  // server 1.0.3: count for the acting player's turn
        CHECK(temple_discounts_left(tv, 2) == 0);
        CHECK(temple_discounts_left(tv, 1) == 1);
    }
    CHECK(bid_amount(3, false) == 3 && bid_amount(3, true) == 13 && bid_amount(10, true) == 20);
    CHECK(bid_amount(5, 3) == 35);
    CHECK(bid_tens(10) == 0 && bid_tens(11) == 1 && bid_tens(20) == 1 && bid_tens(35) == 3);

    // Cost of a bid: Priests deducted from our total offerings, 1 gold minimum per offering; at 2 players, our
    // other bid has already used part of the Priests (like offerings_cost in the engine).
    {
        GameView two;
        two.phase = "offerings";
        two.turn_order = {1, 2, 1, 2};
        two.players = {PlayerInfo{1, 20, 3, 0}};  // 3 Priests
        CHECK(offering_cost(two, 1, "zeus", 5) == 2);   // only bid: 5 - 3
        CHECK(offering_cost(two, 1, "zeus", 2) == 1);   // never below 1
        two.bids["ares"] = BidInfo{1, 2};               // our other bid: 2, which only uses 1 of the 3 Priests... seemingly
        // total with Zeus at 5: max(2, 7 - 3) = 4; without: max(1, 2 - 3) = 1; so Zeus costs 3 (not 2)
        CHECK(offering_cost(two, 1, "zeus", 5) == 3);
        CHECK(offering_cost(two, 1, "zeus", 1) == 1);   // total max(2, 0) = 2, without 1: 1 gold
        two.bids["ares"] = BidInfo{1, 6};
        CHECK(offering_cost(two, 1, "zeus", 4) == 4);   // the 3 Priests already taken by Ares (6 -> 3)
        CHECK(offering_cost(two, 1, "ares", 7) == 4);   // changing one's own bid: the old one does not count
        two.bids["zeus"] = BidInfo{2, 9};               // another player's bid: ignored
        CHECK(offering_cost(two, 1, "athena", 4) == 4);
    }

    // Offerings beyond 20: no cap (official rule), "+10" arms by tens as long
    // as we can pay; a variant's cap bounds the bid.
    {
        GameView offer;
        offer.phase = "offerings";
        offer.turn_order = {1};
        offer.players = {PlayerInfo{1, 34, 0, 0}};
        CHECK(plus10_available(offer, 1, "zeus", 3));         // 31: affordable
        CHECK(!plus10_available(offer, 1, "zeus", 4));        // 41: too expensive
        CHECK(!bid_refusal(offer, 1, "zeus", 33));
        CHECK(bid_refusal(offer, 1, "zeus", 35));             // 35 gold to pay, 34 in hand
        offer.bids["zeus"] = BidInfo{2, 30};
        CHECK(!plus10_available(offer, 1, "zeus", 2));        // 21..30 do not beat 30
        CHECK(plus10_available(offer, 1, "zeus", 3));
        offer.rules.bid_cap = 20;                             // variant (and server 1.0.2)
        CHECK(!plus10_available(offer, 1, "zeus", 2));
        CHECK(plus10_available(offer, 1, "athena", 1));
        CHECK(bid_refusal(offer, 1, "athena", 21));
        CHECK(!bid_refusal(offer, 1, "athena", 20));
        CHECK(RoomRules::from_json(nlohmann::json::object()).bid_cap == 20);  // server older than 1.0.3
        CHECK(!RoomRules::from_json(nlohmann::json::object()).polyphemus_blocks_passage);
        CHECK(RoomRules::from_json({{"version", "1.0.3"}, {"bid_cap", 0}}).bid_cap == 0);
        CHECK(RoomRules::from_json({{"version", "1.0.3"}}).variants().empty());
        CHECK(RoomRules::from_json({{"zephyr_jump", true}, {"bid_cap", 25}}).variants().size() == 2);
        // Texts: French by default, English when chosen (1.1.1).
        CHECK(bid_refusal(offer, 1, "athena", 21) == "Offrande plafonnée à 20 dans cette partie.");
        const auto mat = RoomRules::from_json({{"version", "1.0.3"}, {"bid_cap", 20}, {"priests", 3}}).variants();
        CHECK(mat.size() == 2 && mat[0] == "offrande plafonnée à 20" && mat[1] == "matériel : 3 Prêtres, sans limite de Philosophes");
        i18n::set_lang(i18n::Lang::en);
        CHECK(bid_refusal(offer, 1, "athena", 21) == "Offerings are capped at 20 in this game.");
        CHECK(bid_refusal(offer, 1, "zeus", 0) == "Invalid bid.");
        const auto mat_en = RoomRules::from_json({{"version", "1.0.3"}, {"bid_cap", 20}, {"priests", 3}}).variants();
        CHECK(mat_en.size() == 2 && mat_en[0] == "offerings capped at 20" && mat_en[1] == "components: 3 Priests, unlimited Philosophers");
        i18n::set_lang(i18n::Lang::fr);
    }

    // Every box of every god in play can be found, and only it: we sweep the area.
    int numbered = 0, plus10 = 0, apollo = 0;
    for (float y = 0; y < 750.f; y += 2.f)
        for (float x = 340.f; x < 820.f; x += 2.f)
            if (const auto h = track_hit(view, area, {x, y})) {
                if (h->god == "apollo") ++apollo;
                else if (h->plus10) { CHECK(h->amount == 0); ++plus10; }
                else { CHECK(h->amount >= 1 && h->amount <= 10); ++numbered; }
            }
    CHECK(apollo > 0 && plus10 > 0 && numbered > plus10);
    CHECK(!track_hit(view, area, {5.f, 5.f}));  // off the track
    // Rows follow the draw order (gods_visible), top to bottom.
    GameView shuffled = view;
    shuffled.gods_visible = {"ares", "poseidon", "athena", "zeus"};
    std::vector<std::string> seen;
    for (float y = 0; y < 750.f; y += 2.f)
        if (const auto h = track_hit(shuffled, area, {480.f, y}); h && h->god != "apollo" && (seen.empty() || seen.back() != h->god))
            seen.push_back(h->god);
    CHECK((seen == std::vector<std::string>{"ares", "poseidon", "athena", "zeus"}));
    // The reserve is computed from the state: never negative, never above 8.
    for (const auto& p : view.players) {
        const auto r = reserve_of(view, p.id);
        CHECK(r.fleets >= 0 && r.fleets <= 8 && r.troops >= 0 && r.troops <= 8);
    }
    // Next round's income: same values as the server's `cycle.income` on this state (island cornucopias,
    // Apollo markers, sea cornucopias under fleets).
    std::ifstream map_in(MAP_5P);
    CHECK(map_in.good());
    const Board board = board_from_json(nlohmann::json::parse(map_in));
    const int expected[] = {8, 6, 7, 3, 5};
    for (int p = 1; p <= 5; ++p) CHECK(income(board, view, p) == expected[p - 1]);

    // Bids: the client refuses before sending what the engine would refuse (game salle2: bid of 9
    // without being able to pay it, re-bid on the god one was just displaced from).
    GameView bids;
    bids.phase = "offerings";
    bids.turn_order = {3, 2, 1};
    bids.bid_cursor = 0;
    bids.players = {{1, std::nullopt, 0, 0}, {2, 6, 0, 0}, {3, 8, 1, 0}};
    bids.bids["ares"] = {1, 4};
    CHECK(!bid_refusal(bids, 3, "zeus", 9));          // 9 - 1 Priest = 8 gold: affordable
    CHECK(bid_refusal(bids, 3, "zeus", 10));          // 9 gold with 8
    CHECK(bid_refusal(bids, 3, "ares", 4));           // must beat 4
    CHECK(!bid_refusal(bids, 3, "ares", 5));
    CHECK(!bid_refusal(bids, 3, "apollo", 0));
    CHECK(bid_refusal(bids, 2, "zeus", 1));           // not their turn
    bids.displaced = std::pair{2, std::string("ares")};
    bids.displaced_amount = 4;
    CHECK(bid_refusal(bids, 2, "ares", 6));           // displaced from Ares: another god
    CHECK(!bid_refusal(bids, 2, "zeus", 6));
    CHECK(bid_refusal(bids, 2, "zeus", 7));           // 7 gold with 6
    CHECK(!bid_refusal(bids, 2, "apollo", 0));
    bids.displaced.reset();                           // at 2 players, all of one's offerings count
    bids.bid_cursor = 2;
    bids.players[0] = {1, 5, 0, 0};
    CHECK(bid_refusal(bids, 1, "zeus", 2));           // 4 (Ares) + 2 = 6 gold with 5
    CHECK(!bid_refusal(bids, 1, "zeus", 1));
    std::puts("ok");
}
