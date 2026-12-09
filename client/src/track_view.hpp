// Piste des offrandes (dieux x mises), Apollon, ordre du tour et réserve du joueur.
// Même disposition que le plateau physique : bande verticale à gauche du plateau, dieux en
// colonnes, mises en lignes, réserve du joueur en bas. Formes simples : aucun asset requis.
#pragma once
#include "game_view.hpp"

#include <SFML/Graphics.hpp>

#include <optional>
#include <string>

namespace iraklia {

constexpr int kTrackLevels = 10;  // lignes 1..10 ; au-delà de 10, la mise reste sur la ligne 10

struct TrackHit { std::string god; int amount = 0; };  // Apollon : amount = 0

// Case de la piste sous `p`, s'il y en a une.
std::optional<TrackHit> track_hit(const GameView& view, sf::FloatRect area, sf::Vector2f p);

// `seat` : notre joueur (sa réserve s'affiche en bas). `hover` : case survolée. `can_bid` : c'est
// à nous de miser (les cases impossibles sont alors grisées).
void draw_track(sf::RenderTarget& target, const GameView& view, int seat, sf::FloatRect area,
                const sf::Font* font, bool can_bid, std::optional<TrackHit> hover);

// Pièces et pions restants en réserve (hors plateau) : utilisé par l'affichage et testé.
struct Reserve { int fleets = 0; int troops = 0; };
Reserve reserve_of(const GameView& view, int player);

}  // namespace iraklia
