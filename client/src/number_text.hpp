// Numbers centered in the small circles (bid boxes, pawns, board badges).
//
// A digit one pixel off-center shows in a 25 px circle, and the font does not center its digits well
// enough within their advance (the "1", two-digit numbers). So we measure the ink actually
// drawn, once per text in a small offscreen image, and center the middle of its edges
// (the leftmost and rightmost colored pixel, to sub-pixel precision), vertically the middle of
// its box. No rounding to the pixel: rounding shifted each digit by a different fraction of a pixel
// (up to 0.5 px, which shows); without rounding, centring is exact and edges barely softened,
// as in a browser. Choice approved by the user on test sheets (13/12/2026); measurements and
// experiments: client/tests/number_sheet.cpp (--measure, --mass, --round, --font-only).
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

// Tightening of multi-digit numbers (SFML spacing factor: 1 = the font's own):
// fixed-width digits leave a large gap around the "1" ("14", "24").
// Multi-digit numbers (fixed-width font, Courier Prime Bold): 2 points more than the
// size given by the caller, and spacing halfway between tight (0) and the font's own (1).
// Chosen by the user on test sheets (13/12/2026); experiments: number_sheet --multi-bonus, --spacing.
inline float g_number_spacing = 0.5f;
inline unsigned g_number_multi_bonus = 2;

// Offset shared by all numbers, added before rounding to the pixel (experiments: number_sheet --nudge-x).
// +0.5 in x: numbers falling between two pixels move to the right pixel, the others stay; +1:
// all one pixel to the right. The text stays sharp.
inline sf::Vector2f g_number_nudge{0.f, 0.f};
// Chosen method: `edges` and `subpixel` true. number_sheet can switch back to the others to compare:
// `edges` false, ink center of mass (--mass); `subpixel` false, rounding to the pixel (--round);
// `font`, the advance given by the font, without measuring the ink (--font-only).
inline bool g_number_edges = true;
inline bool g_number_subpixel = true;
inline bool g_number_font = false;

// Optical middle of the text in its local frame (origin and position at zero).
inline sf::Vector2f number_mid(const sf::Text& txt) {
    using Key = std::tuple<const sf::Font*, unsigned, std::uint32_t, float, float, std::u32string, int>;
    static std::map<Key, sf::Vector2f> cache;
    const Key key{&txt.getFont(), txt.getCharacterSize(), txt.getStyle(), txt.getOutlineThickness(), txt.getLetterSpacing(),
                  txt.getString().toUtf32(), g_number_edges || g_number_font ? (g_number_font ? 2 : 1) : 0};
    if (const auto it = cache.find(key); it != cache.end()) return it->second;
    const sf::FloatRect b = txt.getLocalBounds();
    sf::Vector2f mid = b.position + b.size / 2.f;  // fallback: the ink's box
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
        std::vector<double> column(size.x, 0.0);  // ink of each column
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
        // Ink edges, to sub-pixel precision: the leftmost (and rightmost) column that carries
        // ink, counted for the fraction of a pixel it covers (its opacity).
        double left = 0.0, right = 0.0;
        for (unsigned x = 0; x < size.x; ++x)
            if (column[x] > 0.0) { left = x + 1.0 - column[x] / 255.0; break; }
        for (unsigned x = size.x; x-- > 0;)
            if (column[x] > 0.0) { right = x + column[x] / 255.0; break; }
        if (mass > 0.0 && top >= 0) {
            double cx = g_number_edges ? (left + right) / 2.0 : mx / mass;
            if (g_number_font) {  // the advance: from the first digit's origin to the end of the last
                const sf::Text plain(probe);
                cx = (plain.findCharacterPos(plain.getString().getSize()).x - plain.findCharacterPos(0).x) / 2.0;
            }
            mid = {static_cast<float>(cx), (static_cast<float>(top) + static_cast<float>(bottom) + 1.f) / 2.f};
        }
    }
    cache.emplace(key, mid);
    return mid;
}

// Positions `txt` (already given its font, size and colors) so that the number is centered on `center`.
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
