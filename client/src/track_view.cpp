#include "track_view.hpp"

#include "board_view.hpp"

#include <algorithm>
#include <array>

namespace iraklia {
namespace {

constexpr int kMaxFleets = 8, kMaxTroops = 8;  // docs/rules.md : 8 flottes, 8 troupes par joueur
constexpr std::array<const char*, 4> kGods = {"zeus", "athena", "poseidon", "ares"};

struct Geo {
    sf::FloatRect apollo;                       // case d'Apollon (disque)
    float gods_y = 0, rows_y = 0, row_h = 0;    // en-têtes des dieux, première ligne, hauteur
    float col_x0 = 0, col_w = 0;                // première colonne de dieu, largeur
    float reserve_y = 0;                        // haut de la zone de réserve
    float label_x = 0;                          // colonne des numéros de mise
};

Geo geometry(sf::FloatRect a) {
    Geo g;
    const float pad = 10.f;
    g.apollo = {{a.position.x + pad, a.position.y + pad}, {a.size.x - 2 * pad, 56.f}};
    g.gods_y = g.apollo.position.y + g.apollo.size.y + 36.f;  // laisse la place à l'ordre du tour
    g.rows_y = g.gods_y + 52.f;
    g.reserve_y = a.position.y + a.size.y - 190.f;
    g.row_h = (g.reserve_y - 8.f - g.rows_y) / kTrackLevels;
    g.label_x = a.position.x + pad;
    g.col_x0 = a.position.x + pad + 30.f;
    g.col_w = (a.size.x - 2 * pad - 30.f) / 4.f;
    return g;
}

sf::Color god_color(const std::string& god) {
    if (god == "zeus") return {150, 100, 215};
    if (god == "athena") return {225, 228, 240};
    if (god == "poseidon") return {60, 165, 205};
    if (god == "ares") return {218, 98, 52};
    return {236, 192, 70};  // Apollon
}

const char* god_name(const std::string& god) {
    if (god == "zeus") return "Zeus";
    if (god == "athena") return "Athéna";
    if (god == "poseidon") return "Poséidon";
    if (god == "ares") return "Arès";
    return "Apollon";
}

void text(sf::RenderTarget& t, const sf::Font* font, const std::string& s, sf::Vector2f center,
          unsigned size, sf::Color color = sf::Color::White, bool left = false) {
    if (!font) return;
    sf::Text txt(*font, sf::String::fromUtf8(s.begin(), s.end()), size);
    txt.setFillColor(color);
    const auto b = txt.getLocalBounds();
    txt.setOrigin({b.position.x + (left ? 0.f : b.size.x / 2.f), b.position.y + b.size.y / 2.f});
    txt.setPosition(center);
    t.draw(txt);
}

void disc(sf::RenderTarget& t, sf::Vector2f c, float r, sf::Color fill, sf::Color line, float w = 2.f) {
    sf::CircleShape s(r);
    s.setOrigin({r, r});
    s.setPosition(c);
    s.setFillColor(fill);
    s.setOutlineColor(line);
    s.setOutlineThickness(w);
    t.draw(s);
}

void rect(sf::RenderTarget& t, sf::FloatRect r, sf::Color fill, sf::Color line = sf::Color::Transparent) {
    sf::RectangleShape s(r.size);
    s.setPosition(r.position);
    s.setFillColor(fill);
    s.setOutlineColor(line);
    s.setOutlineThickness(line.a ? 1.f : 0.f);
    t.draw(s);
}

sf::Vector2f cell_center(const Geo& g, int god_index, int level) {  // level 1..10
    return {g.col_x0 + (static_cast<float>(god_index) + 0.5f) * g.col_w,
            g.rows_y + (static_cast<float>(level) - 0.5f) * g.row_h};
}

bool god_in_play(const GameView& v, const std::string& god) {
    return std::find(v.gods_visible.begin(), v.gods_visible.end(), god) != v.gods_visible.end();
}

}  // namespace

Reserve reserve_of(const GameView& view, int player) {
    int fleets = 0, troops = 0;
    for (const auto& [pos, f] : view.fleets) if (f.first == player) fleets += f.second;
    for (const auto& [isl, t] : view.troops) if (t.first == player) troops += t.second;
    return {std::max(0, kMaxFleets - fleets), std::max(0, kMaxTroops - troops)};
}

std::optional<TrackHit> track_hit(const GameView& view, sf::FloatRect area, sf::Vector2f p) {
    const Geo g = geometry(area);
    if (g.apollo.contains(p)) return TrackHit{"apollo", 0};
    for (int i = 0; i < 4; ++i) {
        if (!god_in_play(view, kGods[static_cast<std::size_t>(i)])) continue;
        for (int level = 1; level <= kTrackLevels; ++level) {
            const auto c = cell_center(g, i, level);
            if (std::abs(p.x - c.x) <= g.col_w / 2.f && std::abs(p.y - c.y) <= g.row_h / 2.f)
                return TrackHit{kGods[static_cast<std::size_t>(i)], level};
        }
    }
    return std::nullopt;
}

void draw_track(sf::RenderTarget& t, const GameView& v, int seat, sf::FloatRect area,
                const sf::Font* font, bool can_bid, std::optional<TrackHit> hover) {
    const Geo g = geometry(area);
    const sf::Color wood(44, 32, 26), wood2(62, 46, 36), gold(222, 180, 64);
    rect(t, area, wood, {90, 66, 44});

    // --- Apollon (gratuit) et ordre du tour --------------------------------------------------
    const bool apollo_hover = hover && hover->god == "apollo";
    rect(t, g.apollo, wood2, apollo_hover && can_bid ? sf::Color::White : gold);
    disc(t, {g.apollo.position.x + 30.f, g.apollo.position.y + 28.f}, 20.f, god_color("apollo"), gold);
    text(t, font, "Apollon", {g.apollo.position.x + 62.f, g.apollo.position.y + 18.f}, 15, gold, true);
    text(t, font, "gratuit", {g.apollo.position.x + 62.f, g.apollo.position.y + 38.f}, 12, {170, 150, 120}, true);
    float ax = g.apollo.position.x + g.apollo.size.x - 22.f;
    for (auto it = v.apollo_order.rbegin(); it != v.apollo_order.rend(); ++it, ax -= 30.f) {
        disc(t, {ax, g.apollo.position.y + 28.f}, 12.f, player_color(*it), sf::Color::White, 1.5f);
        text(t, font, std::to_string(*it), {ax, g.apollo.position.y + 27.f}, 13);
    }

    text(t, font, "Ordre du tour", {area.position.x + 12.f, g.apollo.position.y + g.apollo.size.y + 12.f}, 12,
         {170, 150, 120}, true);
    float tx = area.position.x + 112.f;
    const auto bidder = v.bidder(), actor = v.actor();
    for (std::size_t i = 0; i < v.turn_order.size(); ++i, tx += 28.f) {
        const int pl = v.turn_order[i];
        const bool now = (bidder && *bidder == pl) || (!bidder && actor && *actor == pl);
        disc(t, {tx, g.apollo.position.y + g.apollo.size.y + 12.f}, 11.f, player_color(pl),
             now ? sf::Color(120, 255, 120) : sf::Color(30, 30, 30), now ? 3.f : 1.5f);
        text(t, font, std::to_string(pl), {tx, g.apollo.position.y + g.apollo.size.y + 11.f}, 12);
    }

    // --- Dieux (en-têtes) et grille des mises --------------------------------------------------
    for (int i = 0; i < 4; ++i) {
        const std::string god = kGods[static_cast<std::size_t>(i)];
        const bool in_play = god_in_play(v, god);
        const float cx = g.col_x0 + (static_cast<float>(i) + 0.5f) * g.col_w;
        const sf::Color gc = in_play ? god_color(god) : sf::Color(70, 70, 70);
        disc(t, {cx, g.gods_y + 20.f}, 19.f, gc, gold, 2.5f);
        text(t, font, god == "athena" ? "At" : god == "ares" ? "Ar" : std::string(god_name(god)).substr(0, 1), {cx, g.gods_y + 19.f}, 18, {30, 20, 40});
        text(t, font, god_name(god), {cx, g.gods_y + 46.f}, 11, in_play ? sf::Color(230, 220, 200) : sf::Color(110, 110, 110));
        if (!in_play) continue;
        for (int level = 1; level <= kTrackLevels; ++level) {
            const auto c = cell_center(g, i, level);
            const auto bid = v.bids.find(god);
            const bool taken_below = bid != v.bids.end() && level <= bid->second.amount;
            const auto me = v.player(seat);
            const bool unaffordable = me && me->gold && level > *me->gold;
            const bool usable = can_bid && !taken_below && !unaffordable;
            const bool hot = hover && hover->god == god && hover->amount == level && usable;
            sf::Color ring = hot ? sf::Color::White : sf::Color(105, 82, 58);
            sf::Color fill = usable ? sf::Color(26, 20, 18) : sf::Color(34, 28, 25);
            disc(t, c, std::min(g.col_w, g.row_h) * 0.36f, fill, ring, hot ? 3.f : 2.f);
            if (hot) disc(t, c, std::min(g.col_w, g.row_h) * 0.22f, god_color(god), god_color(god), 0.f);
        }
        // Le jeton de mise sur sa ligne (10 si > 10, avec le montant réel au centre).
        if (const auto bid = v.bids.find(god); bid != v.bids.end()) {
            const int level = std::clamp(bid->second.amount, 1, kTrackLevels);
            const auto c = cell_center(g, i, level);
            const float r = std::min(g.col_w, g.row_h) * 0.42f;
            disc(t, c, r, player_color(bid->second.player), sf::Color::White, 2.f);
            text(t, font, std::to_string(bid->second.amount), c, 14);
        }
    }
    for (int level = 1; level <= kTrackLevels; ++level) {  // numéros des lignes
        const float y = g.rows_y + (static_cast<float>(level) - 0.5f) * g.row_h;
        disc(t, {g.label_x + 11.f, y}, 11.f, {70, 52, 32}, gold, 1.5f);
        text(t, font, level == kTrackLevels ? "10" : std::to_string(level), {g.label_x + 11.f, y - 1.f}, 11, gold);
    }

    // --- Réserve du joueur --------------------------------------------------------------------
    const float ry = g.reserve_y;
    rect(t, {{area.position.x + 8.f, ry}, {area.size.x - 16.f, 182.f}}, {52, 62, 38}, {110, 126, 78});
    text(t, font, std::string("Votre réserve - joueur ") + std::to_string(seat),
         {area.position.x + 18.f, ry + 14.f}, 13, {225, 230, 205}, true);
    const auto me = v.player(seat);
    const Reserve res = reserve_of(v, seat);
    struct Item { std::string name; std::string value; sf::Color color; };
    const std::array<Item, 5> items = {{
        {"PO", me && me->gold ? std::to_string(*me->gold) : "?", gold},
        {"Flottes", std::to_string(res.fleets) + "/" + std::to_string(kMaxFleets), player_color(seat)},
        {"Troupes", std::to_string(res.troops) + "/" + std::to_string(kMaxTroops), player_color(seat)},
        {"Prêtres", me ? std::to_string(me->priests) : "?", {235, 235, 235}},
        {"Philos.", me ? std::to_string(me->philosophers) : "?", {170, 120, 220}},
    }};
    for (std::size_t i = 0; i < items.size(); ++i) {
        const float cx = area.position.x + 18.f + (static_cast<float>(i % 3) + 0.5f) * ((area.size.x - 36.f) / 3.f);
        const float cy = ry + 62.f + static_cast<float>(i / 3) * 74.f;
        const auto& it = items[i];
        if (i == 0) disc(t, {cx, cy}, 20.f, it.color, {150, 110, 30});               // pièce
        else if (i == 1) {                                                           // flotte : triangle
            sf::ConvexShape s(3);
            s.setPoint(0, {cx, cy - 20.f}); s.setPoint(1, {cx + 20.f, cy + 16.f}); s.setPoint(2, {cx - 20.f, cy + 16.f});
            s.setFillColor(it.color); s.setOutlineColor(sf::Color::White); s.setOutlineThickness(1.5f);
            t.draw(s);
        } else if (i == 2) rect(t, {{cx - 16.f, cy - 16.f}, {32.f, 32.f}}, it.color, sf::Color::White);  // troupe
        else disc(t, {cx, cy}, 17.f, it.color, {60, 60, 60});                        // prêtre / philosophe
        text(t, font, it.value, {cx, i == 1 ? cy + 6.f : cy}, 16, (i == 0 || i == 3) ? sf::Color(30, 20, 10) : sf::Color::White);
        text(t, font, it.name, {cx, cy + 32.f}, 12, {225, 230, 205});
    }
}

}  // namespace iraklia
