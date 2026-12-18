// Piste des offrandes (dieux x mises), Apollon, ordre du tour et réserve du joueur.
// Même disposition que le plateau physique : bande verticale à gauche du plateau, un dieu par
// ligne, les mises 1 à 10 puis la case « +10 » en colonnes, réserve du joueur en bas. Formes simples : aucun asset requis.
#pragma once
#include "game_view.hpp"

#include <SFML/Graphics.hpp>

#include <optional>
#include <string>
#include <vector>

namespace iraklia {

constexpr int kTrackLevels = 10;  // cases 1..10 d'un dieu ; la case « +10 » vient après (cliquée k fois : +10k)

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

// Galerie de cartes en surimpression (voile sombre sur toute la fenêtre) : la défausse, ou le choix
// de la créature que copie la Chimère. `enabled` faux : carte grisée, pas cliquable.
struct GalleryCard { std::string id; bool enabled = true; };
// Rectangles des cartes, centrés dans une fenêtre de taille `window`, en lignes.
std::vector<sf::FloatRect> gallery_layout(sf::Vector2f window, std::size_t count);
std::optional<std::size_t> gallery_hit(sf::Vector2f window, std::size_t count, sf::Vector2f p);
// Les infobulles (pouvoir de la carte survolée) passent par hover_spots().
void draw_gallery(sf::RenderTarget& target, sf::Vector2f window, const std::vector<GalleryCard>& cards,
                  std::optional<std::size_t> hover, const std::string& title, const std::string& hint, const sf::Font* font);

// Zone des lignes de dieux (Zeus à Apollon) de la piste dessinée dans `area`.
sf::FloatRect gods_area(sf::FloatRect area);
// Ligne d'un dieu (portrait, cases et aides ; Apollon : sa case) ; vide si le dieu n'a pas de ligne.
sf::FloatRect god_row(const GameView& view, sf::FloatRect area, const std::string& god);
// Centre du pion d'offrande posé sur `god` (sa case numérotée), s'il y en a un ; jamais pour Apollon.
std::optional<sf::Vector2f> bid_pawn_center(const GameView& view, sf::FloatRect area, const std::string& god);

// Animation d'une recrue de l'aide de `god` (main.cpp), case `cell`.
// - `hidden` : les premières pièces du prix déjà parties (elles s'envolent ailleurs), plus dessinées ;
// - `pending` : pièces suivantes encore dessinées sur une recrue achetée, en attente de leur départ ;
// - `grey` : opacité du gris posé sur la recrue (0..1) ; négatif : gris plein si achetée, rien sinon ;
// - `appear` : fin du tour, progression (0..1) du retour de chaque pièce du prix, en fondu et en grossissant.
struct RecapCoins {
    std::string god;
    int cell = 0;
    int hidden = 0;
    int pending = 0;
    float grey = -1.f;
    std::vector<float> appear;
};
// Centres des pièces du prix de la recrue `cell` (0 : la 1re du tour) dans l'aide de `god`, et leur taille.
std::vector<sf::Vector2f> recruit_coin_centers(const GameView& view, sf::FloatRect area, const std::string& god, int cell,
                                               float* size = nullptr);

// `seat` : notre joueur (sa réserve s'affiche en bas). `hover` : case survolée. `can_bid` : c'est
// à nous de miser (les cases impossibles sont alors grisées). `plus10_god` : dieu dont on a armé
// la case « +10 », `plus_tens` fois (la prochaine case numérotée donnera 10 x plus_tens + n).
void draw_track(sf::RenderTarget& target, const GameView& view, int seat, sf::FloatRect area,
                const sf::Font* font, bool can_bid, std::optional<TrackHit> hover,
                const std::optional<std::string>& plus10_god = std::nullopt,
                const std::optional<CreatureHit>& creature_hover = std::nullopt,
                std::optional<int> income = std::nullopt,  // revenu attendu au prochain cycle, affiché à droite des PO
                int plus_tens = 1,
                float shuffle = -1.f,   // 0..1 : animation du remélange (défausse -> pioche) ; < 0 : aucune
                std::optional<int> gold_shown = std::nullopt,  // PO affichées si elles diffèrent de l'état (pièces gagnées en vol)
                const std::vector<RecapCoins>& recap = {});    // pièces des aides parties avec un recrutement

// Centre de la pièce de notre réserve (en bas de la piste), où atterrissent les pièces gagnées.
sf::Vector2f reserve_coin_center(sf::FloatRect area);

// Armer la case « +10 » d'un dieu pour la `tens`-ième fois (mises de 10 x tens + 1 à 10 x tens + 10)
// n'a de sens que si c'est à nous de miser, que le plafond de la partie (view.rules.bid_cap)
// permet 10 x tens + 1, qu'une mise de cette dizaine dépasse celle en place et que nous pouvons
// la payer (prêtres déduits).
bool plus10_available(const GameView& view, int seat, const std::string& god, int tens = 1);

// Pourquoi le moteur refuserait la mise `amount` de `seat` sur `god` (mêmes règles que `place_bid`
// dans core/src/engine.cpp : dieu qu'on vient de perdre, mise à dépasser, offrandes payables, prêtres
// déduits) ; rien si elle est permise. Apollon (`amount` 0) est toujours permis à celui qui mise.
std::optional<std::string> bid_refusal(const GameView& view, int seat, const std::string& god, int amount);

// Ce que coûterait de miser `amount` sur `god` : Prêtres déduits du total de nos offrandes (partagés à 2 joueurs
// avec notre autre mise), jamais moins de 1 PO par offrande ; comme le moteur (offerings_cost).
int offering_cost(const GameView& v, int seat, const std::string& god, int amount);

// Mise que donne un clic sur la case numérotée `n`, la case « +10 » étant armée `tens` fois.
inline int bid_amount(int n, int tens) { return 10 * tens + n; }
// Dizaines d'une mise posée sur la piste : le pion va sur la case amount - 10 x dizaines (1..10),
// le marqueur « +10 x dizaines » sur la case « +10 ».
inline int bid_tens(int amount) { return amount > 0 ? (amount - 1) / 10 : 0; }

// Réductions de Temple qui restent à `player` (docs/rules.md §5, Temple) : ses Temples et Métropoles,
// moins celles déjà utilisées (ce cycle en 1.0.4 : players[].temples_used ; ce tour avant, quand il agit).
// `owned` reçoit le nombre de Temples (Métropoles comprises).
int temple_discounts_left(const GameView& view, int player, int* owned = nullptr);

// Pièces et pions restants en réserve (hors plateau) : utilisé par l'affichage et testé.
struct Reserve { int fleets = 0; int troops = 0; };
Reserve reserve_of(const GameView& view, int player);

}  // namespace iraklia
