#include "board_view.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace iraklia {

namespace {
constexpr float kSqrt3 = 1.7320508f;

sf::Vector2f unit_pos(Hex h) { return {kSqrt3 * (static_cast<float>(h.x) - 0.5f * static_cast<float>(h.y)),
                                       1.5f * static_cast<float>(h.y)}; }

sf::Color island_color(int id) {
    static constexpr std::array<sf::Color, 6> palette{{
        {196, 170, 112}, {160, 182, 112}, {204, 148, 104}, {140, 170, 140}, {188, 160, 140}, {170, 150, 96}}};
    return palette[static_cast<std::size_t>(id) % palette.size()];
}

void hexagon(sf::RenderTarget& t, sf::Vector2f c, float radius, sf::Color fill, sf::Color outline,
             float thickness) {
    sf::CircleShape shape(radius, 6);  // 6 points : hexagone pointe en haut
    shape.setOrigin({radius, radius});
    shape.setPosition(c);
    shape.setFillColor(fill);
    shape.setOutlineColor(outline);
    shape.setOutlineThickness(thickness);
    t.draw(shape);
}
}  // namespace

sf::Color player_color(int player) {
    switch (player) {
        case 1: return {45, 45, 50};     // noir
        case 2: return {236, 200, 40};   // jaune
        case 3: return {60, 110, 220};   // bleu
        case 4: return {210, 55, 55};    // rouge
        case 5: return {60, 170, 80};    // vert
        default: return {200, 200, 200};
    }
}

sf::Vector2f HexLayout::to_screen(Hex h) const {
    const auto u = unit_pos(h);
    return {origin.x + size * u.x, origin.y + size * u.y};
}

std::optional<Hex> HexLayout::from_screen(const Board& board, sf::Vector2f p) const {
    std::optional<Hex> best;
    float best_d2 = (size * 0.9f) * (size * 0.9f);
    for (const auto& t : board.tiles) {
        const auto c = to_screen(t.pos);
        const float d2 = (c.x - p.x) * (c.x - p.x) + (c.y - p.y) * (c.y - p.y);
        if (d2 < best_d2) { best_d2 = d2; best = t.pos; }
    }
    return best;
}

HexLayout HexLayout::fit(const Board& board, sf::Vector2f area, float margin) {
    float min_x = std::numeric_limits<float>::max(), max_x = std::numeric_limits<float>::lowest();
    float min_y = min_x, max_y = max_x;
    for (const auto& t : board.tiles) {
        const auto u = unit_pos(t.pos);
        min_x = std::min(min_x, u.x - kSqrt3 / 2); max_x = std::max(max_x, u.x + kSqrt3 / 2);
        min_y = std::min(min_y, u.y - 1.f);        max_y = std::max(max_y, u.y + 1.f);
    }
    HexLayout l;
    if (board.tiles.empty()) return l;
    const float w = max_x - min_x, h = max_y - min_y;
    l.size = std::max(4.f, std::min((area.x - 2 * margin) / w, (area.y - 2 * margin) / h));
    l.origin = {area.x / 2 - l.size * (min_x + max_x) / 2, area.y / 2 - l.size * (min_y + max_y) / 2};
    return l;
}

void draw_board(sf::RenderTarget& target, const Board& board, const HexLayout& layout,
                std::optional<Hex> highlight) {
    const float r = layout.size;
    const sf::Color sea{24, 70, 118}, sea_line{44, 100, 150};

    for (const auto& t : board.tiles) {
        const auto c = layout.to_screen(t.pos);
        if (!t.land) {
            hexagon(target, c, r, sea, sea_line, -1.f);
            if (t.horn) hexagon(target, c, r * 0.25f, {240, 200, 60}, {120, 90, 20}, 1.f);
        } else {
            sf::Color outline{60, 50, 30};
            if (const auto it = board.islands.find(t.island); it != board.islands.end() && it->second.owner > 0)
                outline = player_color(it->second.owner);
            hexagon(target, c, r, island_color(t.island), outline, -std::max(2.f, r * 0.12f));
        }
    }

    // Cornes d'abondance des îles : points dorés sur les premières cases de l'île.
    for (const auto& [id, isl] : board.islands)
        for (int i = 0; i < isl.horns && i < static_cast<int>(isl.tiles.size()); ++i)
            hexagon(target, layout.to_screen(isl.tiles[static_cast<std::size_t>(i)]) + sf::Vector2f{0.f, r * 0.45f},
                    r * 0.2f, {240, 200, 60}, {120, 90, 20}, 1.f);

    // Armées : carré sur la première case de l'île.
    for (const auto& a : board.armies) {
        const auto it = board.islands.find(a.island);
        if (it == board.islands.end() || it->second.tiles.empty()) continue;
        const auto c = layout.to_screen(it->second.tiles.front()) - sf::Vector2f{0.f, r * 0.15f};
        sf::RectangleShape sq({r * 0.55f, r * 0.55f});
        sq.setOrigin({r * 0.275f, r * 0.275f});
        sq.setPosition(c);
        sq.setFillColor(player_color(a.player));
        sq.setOutlineColor(sf::Color::White);
        sq.setOutlineThickness(1.5f);
        target.draw(sq);
    }

    // Flottes : disque dans la couleur du joueur.
    for (const auto& f : board.fleets) {
        sf::CircleShape d(r * 0.38f);
        d.setOrigin({r * 0.38f, r * 0.38f});
        d.setPosition(layout.to_screen(f.pos));
        d.setFillColor(player_color(f.player));
        d.setOutlineColor(sf::Color::White);
        d.setOutlineThickness(2.f);
        target.draw(d);
    }

    if (highlight) hexagon(target, layout.to_screen(*highlight), r, sf::Color::Transparent, sf::Color::White, -2.5f);
}

}  // namespace iraklia
