// Piste des offrandes : géométrie des clics (sans fenêtre) et montants jusqu'à 20.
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

    // Galerie (défausse, Chimère) : toutes les cartes tiennent dans la fenêtre, sans se chevaucher.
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
        CHECK(!gallery_hit(win, n, {2.f, 2.f}).has_value());  // un clic dans le vide : rien (ferme, ou annule la Chimère)
    }
    // Ligne d'un dieu (assombrissement « c'est ton tour ») : dans la zone des dieux, sans chevauchement,
    // et un clic au milieu d'une case de cette ligne tombe sur ce dieu.
    {
        const sf::FloatRect gods = gods_area(area);
        std::vector<sf::FloatRect> rows;
        for (const auto& god : view.gods_visible) {
            const sf::FloatRect r = god_row(view, area, god);
            CHECK(r.size.x > 0.f && r.size.y > 0.f);
            constexpr float eps = 0.5f;  // entièrement dans la zone des dieux (au demi-pixel près : calculs en flottants)
            CHECK(r.position.x >= gods.position.x - eps && r.position.y >= gods.position.y - eps &&
                  r.position.x + r.size.x <= gods.position.x + gods.size.x + eps &&
                  r.position.y + r.size.y <= gods.position.y + gods.size.y + eps);
            for (const auto& other : rows) CHECK(!other.findIntersection(r).has_value() || other.findIntersection(r)->size.y < 1.f);
            rows.push_back(r);
            bool hit = false;  // une case de la ligne, quelque part, tombe sur ce dieu
            for (float x = r.position.x; x < r.position.x + r.size.x && !hit; x += 2.f)
                for (float y = r.position.y; y < r.position.y + r.size.y && !hit; y += 2.f)
                    if (const auto h = track_hit(view, area, {x, y}); h && h->god == god) hit = true;
            CHECK(hit || !god_row(view, area, god).size.x);
        }
        const sf::FloatRect apollo = god_row(view, area, "apollo");
        CHECK(apollo.size.y > 0.f && gods.findIntersection(apollo).has_value());
        CHECK(god_row(view, area, "dragon").size.x == 0.f);
    }
    // Réductions de Temple qui restent : Temples et Métropoles du joueur, moins celles du cycle
    // (players[].temples_used), ou du tour pour le joueur qui agit face à un serveur d'avant la 1.0.4.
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
        tv.turn_temple_used = 1;  // serveur 1.0.3 : compte du tour du joueur qui agit
        CHECK(temple_discounts_left(tv, 2) == 0);
        CHECK(temple_discounts_left(tv, 1) == 1);
    }
    CHECK(bid_amount(3, false) == 3 && bid_amount(3, true) == 13 && bid_amount(10, true) == 20);
    CHECK(bid_amount(5, 3) == 35);
    CHECK(bid_tens(10) == 0 && bid_tens(11) == 1 && bid_tens(20) == 1 && bid_tens(35) == 3);

    // Coût d'une mise : Prêtres déduits du total de nos offrandes, 1 PO minimum par offrande ; à 2 joueurs, notre
    // autre mise a déjà consommé une part des Prêtres (comme offerings_cost dans le moteur).
    {
        GameView two;
        two.phase = "offerings";
        two.turn_order = {1, 2, 1, 2};
        two.players = {PlayerInfo{1, 20, 3, 0}};  // 3 Prêtres
        CHECK(offering_cost(two, 1, "zeus", 5) == 2);   // seule mise : 5 - 3
        CHECK(offering_cost(two, 1, "zeus", 2) == 1);   // jamais sous 1
        two.bids["ares"] = BidInfo{1, 2};               // notre autre mise : 2, qui n'use que 1 des 3 Prêtres... en apparence
        // total avec Zeus à 5 : max(2, 7 - 3) = 4 ; sans : max(1, 2 - 3) = 1 ; Zeus coûte donc 3 (et non 2)
        CHECK(offering_cost(two, 1, "zeus", 5) == 3);
        CHECK(offering_cost(two, 1, "zeus", 1) == 1);   // total max(2, 0) = 2, sans 1 : 1 PO
        two.bids["ares"] = BidInfo{1, 6};
        CHECK(offering_cost(two, 1, "zeus", 4) == 4);   // les 3 Prêtres déjà pris par Arès (6 -> 3)
        CHECK(offering_cost(two, 1, "ares", 7) == 4);   // changer sa propre mise : l'ancienne ne compte pas
        two.bids["zeus"] = BidInfo{2, 9};               // mise d'un autre joueur : ignorée
        CHECK(offering_cost(two, 1, "athena", 4) == 4);
    }

    // Offrandes au-delà de 20 : sans plafond (règle officielle), « +10 » s'arme par dizaines tant
    // qu'on peut payer ; le plafond d'une variante borne la mise.
    {
        GameView offer;
        offer.phase = "offerings";
        offer.turn_order = {1};
        offer.players = {PlayerInfo{1, 34, 0, 0}};
        CHECK(plus10_available(offer, 1, "zeus", 3));         // 31 : payable
        CHECK(!plus10_available(offer, 1, "zeus", 4));        // 41 : trop cher
        CHECK(!bid_refusal(offer, 1, "zeus", 33));
        CHECK(bid_refusal(offer, 1, "zeus", 35));             // 35 PO à payer, 34 en main
        offer.bids["zeus"] = BidInfo{2, 30};
        CHECK(!plus10_available(offer, 1, "zeus", 2));        // 21..30 ne dépassent pas 30
        CHECK(plus10_available(offer, 1, "zeus", 3));
        offer.rules.bid_cap = 20;                             // variante (et serveur 1.0.2)
        CHECK(!plus10_available(offer, 1, "zeus", 2));
        CHECK(plus10_available(offer, 1, "athena", 1));
        CHECK(bid_refusal(offer, 1, "athena", 21));
        CHECK(!bid_refusal(offer, 1, "athena", 20));
        CHECK(RoomRules::from_json(nlohmann::json::object()).bid_cap == 20);  // serveur d'avant la 1.0.3
        CHECK(!RoomRules::from_json(nlohmann::json::object()).polyphemus_blocks_passage);
        CHECK(RoomRules::from_json({{"version", "1.0.3"}, {"bid_cap", 0}}).bid_cap == 0);
        CHECK(RoomRules::from_json({{"version", "1.0.3"}}).variants().empty());
        CHECK(RoomRules::from_json({{"zephyr_jump", true}, {"bid_cap", 25}}).variants().size() == 2);
    }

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
        if (const auto h = track_hit(shuffled, area, {480.f, y}); h && h->god != "apollo" && (seen.empty() || seen.back() != h->god))
            seen.push_back(h->god);
    CHECK((seen == std::vector<std::string>{"ares", "poseidon", "athena", "zeus"}));
    // La réserve est calculée depuis l'état : jamais négative, jamais au-delà de 8.
    for (const auto& p : view.players) {
        const auto r = reserve_of(view, p.id);
        CHECK(r.fleets >= 0 && r.fleets <= 8 && r.troops >= 0 && r.troops <= 8);
    }
    // Revenu du prochain cycle : mêmes valeurs que `cycle.income` du serveur sur cet état (cornes d'île,
    // marqueurs d'Apollon, cornes de mer sous les flottes).
    std::ifstream map_in(MAP_5P);
    CHECK(map_in.good());
    const Board board = board_from_json(nlohmann::json::parse(map_in));
    const int expected[] = {8, 6, 7, 3, 5};
    for (int p = 1; p <= 5; ++p) CHECK(income(board, view, p) == expected[p - 1]);

    // Mises : le client refuse avant l'envoi ce que le moteur refuserait (partie salle2 : mise de 9
    // sans pouvoir la payer, re-mise sur le dieu dont on vient d'être délogé).
    GameView bids;
    bids.phase = "offerings";
    bids.turn_order = {3, 2, 1};
    bids.bid_cursor = 0;
    bids.players = {{1, std::nullopt, 0, 0}, {2, 6, 0, 0}, {3, 8, 1, 0}};
    bids.bids["ares"] = {1, 4};
    CHECK(!bid_refusal(bids, 3, "zeus", 9));          // 9 - 1 prêtre = 8 PO : payable
    CHECK(bid_refusal(bids, 3, "zeus", 10));          // 9 PO pour 8
    CHECK(bid_refusal(bids, 3, "ares", 4));           // il faut dépasser 4
    CHECK(!bid_refusal(bids, 3, "ares", 5));
    CHECK(!bid_refusal(bids, 3, "apollo", 0));
    CHECK(bid_refusal(bids, 2, "zeus", 1));           // pas son tour
    bids.displaced = std::pair{2, std::string("ares")};
    bids.displaced_amount = 4;
    CHECK(bid_refusal(bids, 2, "ares", 6));           // délogé d'Arès : un autre dieu
    CHECK(!bid_refusal(bids, 2, "zeus", 6));
    CHECK(bid_refusal(bids, 2, "zeus", 7));           // 7 PO pour 6
    CHECK(!bid_refusal(bids, 2, "apollo", 0));
    bids.displaced.reset();                           // à 2 joueurs, toutes ses offrandes comptent
    bids.bid_cursor = 2;
    bids.players[0] = {1, 5, 0, 0};
    CHECK(bid_refusal(bids, 1, "zeus", 2));           // 4 (Arès) + 2 = 6 PO pour 5
    CHECK(!bid_refusal(bids, 1, "zeus", 1));
    std::puts("ok");
}
