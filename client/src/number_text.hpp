// Nombres centrés dans les petits ronds (cases d'enchère, pions, pastilles du plateau).
//
// Un chiffre décentré d'un pixel se voit dans un rond de 25 px, et la police ne centre pas assez bien ses
// chiffres dans leur chasse (le « 1 », les nombres de deux chiffres). On mesure donc l'encre réellement
// dessinée, une fois par texte dans une petite image hors écran, et on centre le milieu de ses bords
// (le pixel coloré le plus à gauche et le plus à droite, au sous-pixel près), à la verticale le milieu de
// sa boîte. Pas d'arrondi au pixel : arrondir décalait chaque chiffre d'une part différente d'un pixel
// (jusqu'à 0,5 px, ce qui se voit) ; sans arrondi, le centrage est exact et les bords à peine adoucis,
// comme dans un navigateur. Choix validé par l'utilisateur sur planches (13/12/2026) ; mesures et
// essais : client/tests/number_sheet.cpp (--measure, --mass, --round, --font-only).
#pragma once
#include <SFML/Graphics/RenderTexture.hpp>
#include <SFML/Graphics/Text.hpp>

#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <vector>
#include <algorithm>

namespace iraklia {

// Resserrement des nombres de plusieurs chiffres (facteur d'espacement SFML : 1 = celui de la police) :
// les chiffres à chasse fixe laissent un grand blanc autour du « 1 » (« 14 », « 24 »).
// Nombres de plusieurs chiffres (police à chasse fixe, DejaVu Sans Mono Bold) : 2 points de plus que la
// taille donnée par l'appelant, et un espacement à mi-chemin entre serré (0) et celui de la police (1).
// Choisi par l'utilisateur sur planches (13/12/2026) ; essais : number_sheet --multi-bonus, --spacing.
inline float g_number_spacing = 0.5f;
inline unsigned g_number_multi_bonus = 2;

// Décalage commun à tous les nombres, ajouté avant l'arrondi au pixel (essais : number_sheet --nudge-x).
// +0,5 en x : les nombres tombés entre deux pixels passent au pixel de droite, les autres restent ; +1 :
// tous un pixel à droite. Le texte reste net.
inline sf::Vector2f g_number_nudge{0.f, 0.f};
// Méthode retenue : `edges` et `subpixel` vrais. number_sheet peut revenir aux autres pour comparer :
// `edges` faux, centre de masse de l'encre (--mass) ; `subpixel` faux, arrondi au pixel (--round) ;
// `font`, la chasse prévue par la police, sans mesure de l'encre (--font-only).
inline bool g_number_edges = true;
inline bool g_number_subpixel = true;
inline bool g_number_font = false;

// Milieu optique du texte dans son repère local (origine et position à zéro).
inline sf::Vector2f number_mid(const sf::Text& txt) {
    using Key = std::tuple<const sf::Font*, unsigned, std::uint32_t, float, float, std::u32string, int>;
    static std::map<Key, sf::Vector2f> cache;
    const Key key{&txt.getFont(), txt.getCharacterSize(), txt.getStyle(), txt.getOutlineThickness(), txt.getLetterSpacing(),
                  txt.getString().toUtf32(), g_number_edges || g_number_font ? (g_number_font ? 2 : 1) : 0};
    if (const auto it = cache.find(key); it != cache.end()) return it->second;
    const sf::FloatRect b = txt.getLocalBounds();
    sf::Vector2f mid = b.position + b.size / 2.f;  // repli : la boîte de l'encre
    const sf::Vector2u size{static_cast<unsigned>(std::ceil(b.position.x + b.size.x)) + 4u,
                            static_cast<unsigned>(std::ceil(b.position.y + b.size.y)) + 4u};
    sf::RenderTexture rt;
    if (b.size.x > 0.f && rt.resize(size)) {
        rt.clear(sf::Color::Transparent);
        sf::Text probe(txt);
        probe.setOrigin({0.f, 0.f});
        probe.setPosition({0.f, 0.f});
        probe.setRotation(sf::degrees(0.f));
        probe.setScale({1.f, 1.f});
        probe.setFillColor(sf::Color::White);
        probe.setOutlineColor(sf::Color::White);
        rt.draw(probe);
        rt.display();
        const sf::Image img = rt.getTexture().copyToImage();
        double mass = 0.0, mx = 0.0;
        int top = -1, bottom = -1;
        std::vector<double> column(size.x, 0.0);  // encre de chaque colonne
        for (unsigned y = 0; y < size.y; ++y) {
            bool solid = false;
            for (unsigned x = 0; x < size.x; ++x) {
                const auto a = img.getPixel({x, y}).a;
                mass += a;
                mx += (x + 0.5) * a;
                column[x] = std::max(column[x], static_cast<double>(a));
                solid = solid || a >= 128;
            }
            if (solid) { if (top < 0) top = static_cast<int>(y); bottom = static_cast<int>(y); }
        }
        // Bords de l'encre, au sous-pixel près : la colonne la plus à gauche (et à droite) qui porte de
        // l'encre, comptée pour la part de pixel qu'elle couvre (son opacité).
        double left = 0.0, right = 0.0;
        for (unsigned x = 0; x < size.x; ++x)
            if (column[x] > 0.0) { left = x + 1.0 - column[x] / 255.0; break; }
        for (unsigned x = size.x; x-- > 0;)
            if (column[x] > 0.0) { right = x + column[x] / 255.0; break; }
        if (mass > 0.0 && top >= 0) {
            double cx = g_number_edges ? (left + right) / 2.0 : mx / mass;
            if (g_number_font) {  // la chasse : du point de départ du premier chiffre à la fin du dernier
                const sf::Text plain(probe);
                cx = (plain.findCharacterPos(plain.getString().getSize()).x - plain.findCharacterPos(0).x) / 2.0;
            }
            mid = {static_cast<float>(cx), (static_cast<float>(top) + static_cast<float>(bottom) + 1.f) / 2.f};
        }
    }
    cache.emplace(key, mid);
    return mid;
}

// Place `txt` (déjà muni de sa police, sa taille et ses couleurs) pour que le nombre soit centré sur `center`.
inline void center_number(sf::Text& txt, sf::Vector2f center) {
    const bool multi = txt.getString().getSize() > 1;
    if (multi && g_number_multi_bonus) txt.setCharacterSize(txt.getCharacterSize() + g_number_multi_bonus);
    txt.setLetterSpacing(multi ? g_number_spacing : 1.f);
    const sf::Vector2f mid = number_mid(txt);
    txt.setOrigin({0.f, 0.f});
    const sf::Vector2f at{center.x - mid.x + g_number_nudge.x, center.y - mid.y + g_number_nudge.y};
    txt.setPosition(g_number_subpixel ? at : sf::Vector2f{std::round(at.x), std::round(at.y)});
}

}  // namespace iraklia
