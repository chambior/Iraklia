// Board rendering with SFML (simple shapes: no asset required).
#pragma once
#include "board.hpp"
#include "game_view.hpp"

#include <SFML/Graphics.hpp>

#include <optional>
#include <string>

namespace iraklia {

// Converts board coordinates to pixels (pointy-top hexagons, see docs/board.md).
struct HexLayout {
    float size = 20.f;
    sf::Vector2f origin{0.f, 0.f};

    sf::Vector2f to_screen(Hex h) const;
    std::optional<Hex> from_screen(const Board& board, sf::Vector2f p) const;
    // Adjusts `size` and `origin` so the whole board fits in `area`.
    static HexLayout fit(const Board& board, sf::Vector2f area, float margin = 24.f);
};

// Folder of terrain textures (terrain_sea.png, terrain_land.png, tileable); optional.
void set_terrain_dir(const std::string& dir);
// Cornucopias (board, Apollo box): gold ingots instead of the horn (setting in the F1 menu).
void set_prosperity_ingots(bool ingots);
bool prosperity_ingots();

// `with_start_pieces`: draws the map's starting pieces (offline mode); in a game,
// draw_game is used instead, which draws the current state.
void draw_board(sf::RenderTarget& target, const Board& board, const HexLayout& layout,
                std::optional<Hex> highlight = std::nullopt, bool with_start_pieces = true, bool island_horns = true);

// An island's cornucopias: up to 3 fanned out, then the last one carries the total (`font` null: no number).
void draw_island_horns(sf::RenderTarget& target, const Board& board, const HexLayout& layout, int island, int count,
                       const sf::Font* font);

// A player's income next round: cornucopias of their islands (+ Apollo markers) and sea cornucopias under their fleets.
int income(const Board& board, const GameView& view, int player);

// Board + game state: owners, buildings, troops, fleets, Kraken, ongoing battle.
// `font` may be null (numbers and letters are then omitted).
void draw_game(sf::RenderTarget& target, const Board& board, const GameView& view,
               const HexLayout& layout, const sf::Font* font,
               std::optional<Hex> highlight = std::nullopt);

// Medallion of an army or fleet of `count` units of `player`, centered on `c` (`r`: hex size).
void draw_army(sf::RenderTarget& target, sf::Vector2f c, float r, int player, int count, const sf::Font* font);
void draw_fleet(sf::RenderTarget& target, sf::Vector2f c, float r, int player, int count, const sf::Font* font);
// Ongoing battle on a hex: an emblem split diagonally, half in the attacker's color (top
// left), half in the defender's, the ship or helmet on top, without unit counts.
void draw_battle_emblem(sf::RenderTarget& target, sf::Vector2f c, float r, int attacker, int defender, bool sea);
// The Kraken centered on `c` (the illustration inside the hexagon); `scale` and `alpha` for its animation.
void draw_kraken(sf::RenderTarget& target, const HexLayout& layout, sf::Vector2f c, const sf::Font* font, float scale = 1.f, float alpha = 1.f);
// Where an island's army is drawn (corner of its first hex).
inline sf::Vector2f army_spot(const Board& board, const HexLayout& layout, int island) {
    const auto it = board.islands.find(island);
    if (it == board.islands.end() || it->second.tiles.empty()) return {};
    const float r = layout.size;
    return layout.to_screen(it->second.tiles.front()) + sf::Vector2f{-r * 0.2f, -r * 0.25f};
}

sf::Color player_color(int player);  // color chosen by the player (1.0.9), else the seat's
sf::Color seat_color(int player);    // the seat's default color
// Background of the player's pawns (ships, soldiers): their own if chosen, else dark or light depending on their color.
sf::Color player_back(int player);
// Spot of the future Metropolis on `island` (its first two hexes): dotted white outline, with opacity
// `alpha` (0..1). Shown when building on that island is possible (main.cpp).
void draw_city_hint(sf::RenderTarget& target, const HexLayout& layout, const Board& board, int island, float alpha);
// Color chosen by a player (lobby message, 1.0.9); nullopt: their seat's.
void set_player_style(int player, std::optional<sf::Color> color, bool light_backdrop);

// Icon of a building (port, fortress, temple, university, metropolis) on hex `tile`, like draw_game;
// `scale`, `alpha` and `degrees` for animations. False if the illustration is missing.
bool draw_building(sf::RenderTarget& target, const HexLayout& layout, Hex tile, const std::string& kind,
                   float scale = 1.f, float alpha = 1.f, float degrees = 0.f);

// Background of army and fleet medallions: dark, or light for a very dark color.
sf::Color emblem_back(sf::Color c);

}  // namespace iraklia
