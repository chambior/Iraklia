// Piste des offrandes (dieux x mises), Apollon, ordre du tour et réserve du joueur.
// Même disposition que le plateau physique : bande verticale à gauche du plateau, un dieu par
// ligne, les mises 1 à 10 puis la case « +10 » en colonnes, réserve du joueur en bas. Formes simples : aucun asset requis.
#pragma once
#include "game_view.hpp"

#include <SFML/Graphics.hpp>

#include <optional>
#include <string>

namespace iraklia {

constexpr int kTrackLevels = 10;  // cases 1..10 d'un dieu ; la case « +10 » vient après (mise max 20)

// Case de la piste : une case numérotée (`plus10` faux, `amount` = 1..10), la case « +10 » d'un dieu
// (`plus10` vrai, `amount` = 0) ou Apollon (`god` = "apollo", `amount` = 0).
struct TrackHit { std::string god; int amount = 0; bool plus10 = false; };

// Case de la piste sous `p`, s'il y en a une.
std::optional<TrackHit> track_hit(const GameView& view, sf::FloatRect area, sf::Vector2f p);

// Police des titres (noms des dieux, des créatures, réserve) ; sans appel, la police courante sert partout.
// Dossier des illustrations (<id>.png : dieux et créatures) ; sans appel ou sans fichier, formes simples.
void set_art_dir(const std::string& dir);
// Texture d'une illustration ou icône (nullptr si absente) : pour les boutons ImGui.
const sf::Texture* art_texture(const std::string& id);
void set_title_font(const sf::Font* font);
// Police des mots (Marcellus). Les nombres gardent la police passée à draw_track (chiffres alignés).
void set_text_font(const sf::Font* font);

// Zone des créatures, au-dessus des dieux : 3 cartes (coût 4/3/2), pioche et défausse.
struct CreatureHit {
    enum class Kind { Slot, Draw, Discard } kind = Kind::Slot;
    int slot = 0;  // 0..2 pour Slot
};
std::optional<CreatureHit> creature_hit(sf::FloatRect area, sf::Vector2f p);

// Zone des lignes de dieux (Zeus à Apollon) de la piste dessinée dans `area`.
sf::FloatRect gods_area(sf::FloatRect area);

// `seat` : notre joueur (sa réserve s'affiche en bas). `hover` : case survolée. `can_bid` : c'est
// à nous de miser (les cases impossibles sont alors grisées). `plus10_god` : dieu dont on a armé
// la case « +10 » (la prochaine case numérotée donnera 10 + n).
void draw_track(sf::RenderTarget& target, const GameView& view, int seat, sf::FloatRect area,
                const sf::Font* font, bool can_bid, std::optional<TrackHit> hover,
                const std::optional<std::string>& plus10_god = std::nullopt,
                const std::optional<CreatureHit>& creature_hover = std::nullopt,
                std::optional<int> income = std::nullopt);  // revenu attendu au prochain cycle, affiché à droite des PO

// La case « +10 » d'un dieu n'a de sens que si c'est à nous de miser, que ce dieu peut encore être
// surenchéri jusqu'à 11 au moins et que nous pouvons payer 11 (prêtres déduits).
bool plus10_available(const GameView& view, int seat, const std::string& god);

// Pourquoi le moteur refuserait la mise `amount` de `seat` sur `god` (mêmes règles que `place_bid`
// dans core/src/engine.cpp : dieu qu'on vient de perdre, mise à dépasser, offrandes payables, prêtres
// déduits) ; rien si elle est permise. Apollon (`amount` 0) est toujours permis à celui qui mise.
std::optional<std::string> bid_refusal(const GameView& view, int seat, const std::string& god, int amount);

// Mise (1..20) que donne un clic sur la case numérotée `n`, la case « +10 » étant armée ou non.
inline int bid_amount(int n, bool plus10_armed) { return plus10_armed ? 10 + n : n; }

// Pièces et pions restants en réserve (hors plateau) : utilisé par l'affichage et testé.
struct Reserve { int fleets = 0; int troops = 0; };
Reserve reserve_of(const GameView& view, int player);

}  // namespace iraklia
