// Affichage du plateau avec SFML (formes simples : aucun asset requis).
#pragma once
#include "board.hpp"
#include "game_view.hpp"

#include <SFML/Graphics.hpp>

#include <optional>
#include <string>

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

// Dossier des textures de terrain (terrain_sea.png, terrain_land.png, répétables) ; facultatif.
void set_terrain_dir(const std::string& dir);
// Cornes d'abondance (plateau, case d'Apollon) : lingots d'or au lieu de la corne (réglage du menu F1).
void set_prosperity_ingots(bool ingots);
bool prosperity_ingots();

// `with_start_pieces` : dessine les pions de départ de la carte (mode hors-ligne) ; en partie, on
// utilise plutôt draw_game qui dessine l'état courant.
void draw_board(sf::RenderTarget& target, const Board& board, const HexLayout& layout,
                std::optional<Hex> highlight = std::nullopt, bool with_start_pieces = true, bool island_horns = true);

// Cornes d'abondance d'une île : jusqu'à 3 en éventail, puis la dernière porte le total (`font` nul : sans nombre).
void draw_island_horns(sf::RenderTarget& target, const Board& board, const HexLayout& layout, int island, int count,
                       const sf::Font* font);

// Revenu d'un joueur au prochain cycle : cornes de ses îles (+ marqueurs d'Apollon) et cornes de mer sous ses flottes.
int income(const Board& board, const GameView& view, int player);

// Plateau + état de partie : propriétaires, bâtiments, troupes, flottes, Kraken, combat en cours.
// `font` peut être nul (les nombres et lettres sont alors omis).
void draw_game(sf::RenderTarget& target, const Board& board, const GameView& view,
               const HexLayout& layout, const sf::Font* font,
               std::optional<Hex> highlight = std::nullopt);

// Médaillon d'une armée ou d'une flotte de `count` unités de `player`, centré en `c` (`r` : taille d'une case).
void draw_army(sf::RenderTarget& target, sf::Vector2f c, float r, int player, int count, const sf::Font* font);
void draw_fleet(sf::RenderTarget& target, sf::Vector2f c, float r, int player, int count, const sf::Font* font);
// Combat en cours sur une case : un emblème coupé en diagonale, moitié à la couleur de l'attaquant (en haut à
// gauche), moitié à celle du défenseur, le navire ou le casque par-dessus, sans effectif.
void draw_battle_emblem(sf::RenderTarget& target, sf::Vector2f c, float r, int attacker, int defender, bool sea);
// Le Kraken centré en `c` (l'illustration dans l'hexagone) ; `scale` et `alpha` pour son animation.
void draw_kraken(sf::RenderTarget& target, const HexLayout& layout, sf::Vector2f c, const sf::Font* font, float scale = 1.f, float alpha = 1.f);
// Où se dessine l'armée d'une île (coin de sa première case).
inline sf::Vector2f army_spot(const Board& board, const HexLayout& layout, int island) {
    const auto it = board.islands.find(island);
    if (it == board.islands.end() || it->second.tiles.empty()) return {};
    const float r = layout.size;
    return layout.to_screen(it->second.tiles.front()) + sf::Vector2f{-r * 0.2f, -r * 0.25f};
}

sf::Color player_color(int player);  // couleur choisie par le joueur (1.0.9), sinon celle du siège
sf::Color seat_color(int player);    // couleur par défaut du siège
// Fond des pions du joueur (navires, soldats) : le sien s'il l'a choisi, sinon sombre ou clair selon sa couleur.
sf::Color player_back(int player);
// Place de la future Métropole sur `island` (ses deux premières cases) : liseré blanc en pointillés, d'opacité
// `alpha` (0..1). Montrée quand on peut construire sur cette île (main.cpp).
void draw_city_hint(sf::RenderTarget& target, const HexLayout& layout, const Board& board, int island, float alpha);
// Couleur choisie par un joueur (message lobby, 1.0.9) ; nullopt : celle de son siège.
void set_player_style(int player, std::optional<sf::Color> color, bool light_backdrop);

// Icône d'un bâtiment (port, fortress, temple, university, metropolis) sur la case `tile`, comme draw_game ;
// `scale`, `alpha` et `degrees` pour les animations. Faux si l'illustration manque.
bool draw_building(sf::RenderTarget& target, const HexLayout& layout, Hex tile, const std::string& kind,
                   float scale = 1.f, float alpha = 1.f, float degrees = 0.f);

// Fond des médaillons d'armée et de flotte : sombre, ou clair pour une couleur très sombre.
sf::Color emblem_back(sf::Color c);

}  // namespace iraklia
