// Affichage du plateau avec SFML (formes simples : aucun asset requis).
#pragma once
#include "board.hpp"

#include <SFML/Graphics.hpp>

#include <optional>

namespace iraklia {

// Convertit les coordonnées de plateau en pixels (hexagones pointe en haut, voir docs/board.md).
struct HexLayout {
    float size = 20.f;
    sf::Vector2f origin{0.f, 0.f};

    sf::Vector2f to_screen(Hex h) const;
    std::optional<Hex> from_screen(const Board& board, sf::Vector2f p) const;
    // Ajuste `size` et `origin` pour que tout le plateau tienne dans `area`.
    static HexLayout fit(const Board& board, sf::Vector2f area, float margin = 24.f);
};

void draw_board(sf::RenderTarget& target, const Board& board, const HexLayout& layout,
                std::optional<Hex> highlight = std::nullopt);

sf::Color player_color(int player);

}  // namespace iraklia
