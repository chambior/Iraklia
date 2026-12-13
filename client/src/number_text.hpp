// Nombres centrés dans les petits ronds (cases d'enchère, pions, pastilles du plateau).
//
// Un chiffre décentré d'un pixel se voit dans un rond de 25 px. Centrer la boîte de l'encre ne suffit pas :
// le drapeau du « 1 » élargit sa boîte vers la gauche (la barre paraît à droite), le « 4 » et le « 9 »
// pèsent à droite. On centre donc, à l'horizontale, le centre de masse de l'encre (ce que l'œil prend pour
// le milieu), à la verticale le milieu de sa boîte, et on n'arrondit qu'une fois au pixel (texte net, au
// plus un demi-pixel d'écart). La mesure est faite une fois par texte, dans une petite image hors écran.
// Mesures et choix de la police : client/tests/number_sheet.cpp (--measure).
#pragma once
#include <SFML/Graphics/RenderTexture.hpp>
#include <SFML/Graphics/Text.hpp>

#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <tuple>

namespace iraklia {

// Resserrement des nombres de plusieurs chiffres (facteur d'espacement SFML : 1 = celui de la police) :
// les chiffres à chasse fixe laissent un grand blanc autour du « 1 » (« 14 », « 24 »).
constexpr float kNumberSpacing = 0.f;

// Milieu optique du texte dans son repère local (origine et position à zéro).
inline sf::Vector2f number_mid(const sf::Text& txt) {
    using Key = std::tuple<const sf::Font*, unsigned, std::uint32_t, float, float, std::u32string>;
    static std::map<Key, sf::Vector2f> cache;
    const Key key{&txt.getFont(), txt.getCharacterSize(), txt.getStyle(), txt.getOutlineThickness(), txt.getLetterSpacing(),
                  txt.getString().toUtf32()};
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
        for (unsigned y = 0; y < size.y; ++y) {
            bool solid = false;
            for (unsigned x = 0; x < size.x; ++x) {
                const auto a = img.getPixel({x, y}).a;
                mass += a;
                mx += (x + 0.5) * a;
                solid = solid || a >= 128;
            }
            if (solid) { if (top < 0) top = static_cast<int>(y); bottom = static_cast<int>(y); }
        }
        if (mass > 0.0 && top >= 0) mid = {static_cast<float>(mx / mass), (static_cast<float>(top) + static_cast<float>(bottom) + 1.f) / 2.f};
    }
    cache.emplace(key, mid);
    return mid;
}

// Place `txt` (déjà muni de sa police, sa taille et ses couleurs) pour que le nombre soit centré sur `center`.
inline void center_number(sf::Text& txt, sf::Vector2f center) {
    txt.setLetterSpacing(txt.getString().getSize() > 1 ? kNumberSpacing : 1.f);
    const sf::Vector2f mid = number_mid(txt);
    txt.setOrigin({0.f, 0.f});
    txt.setPosition({std::round(center.x - mid.x), std::round(center.y - mid.y)});
}

}  // namespace iraklia
