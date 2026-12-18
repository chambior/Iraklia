#include "track_view.hpp"

#include "board_view.hpp"
#include "creature_info.hpp"
#include "hover_info.hpp"
#include "number_text.hpp"

#include <iraklia/prices.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <tuple>

namespace iraklia {
namespace {

constexpr int kMaxFleets = 8, kMaxTroops = 8;  // docs/rules.md : 8 flottes, 8 troupes par joueur
constexpr std::array<const char*, 4> kGods = {"zeus", "athena", "poseidon", "ares"};

struct Geo {
    sf::FloatRect apollo;                    // case d'Apollon
    float cards_y = 0, card_h = 0, order_y = 0;  // cartes créatures et ligne de l'ordre du tour
    float card_w = 0, piles_x = 0, cards_x = 0, order_x = 0;  // l'ordre du tour est une colonne à gauche des cartes
    float rows_y = 0, row_h = 0;             // première ligne de dieu et hauteur d'une ligne
    float cell_x0 = 0, cell_w = 0;           // première case numérotée, largeur d'une case
    float cell_r = 0, cell_dy = 0;           // rayon d'une case, centre des cases sous le haut de la ligne
    float hint_dy = 0, hint_h = 0;           // aides du dieu : sous les cases, jusqu'au bas de la ligne
    float portrait_x = 0;                    // bord droit du portrait du dieu
    float art_w = 0;                         // largeur de la zone du portrait
    float reserve_y = 0;                     // haut de la zone de réserve
    float pile_w = 84.f;                     // largeur de la pioche et de la défausse
};

Geo geometry(sf::FloatRect a) {
    Geo g;
    const float pad = 8.f;  // marge commune : cartes, dieux et réserve partagent les mêmes bords gauche et droit
    g.reserve_y = a.position.y + a.size.y - 60.f;
    g.cards_y = a.position.y + 8.f;
    g.card_h = 132.f;
    g.order_x = a.position.x + pad + 12.f;
    g.cards_x = a.position.x + pad + 32.f;
    g.order_y = g.cards_y;
    g.rows_y = g.cards_y + g.card_h + 10.f;  // les créatures, puis l'ordre du tour, puis les dieux
    // Apollon : une ligne plus basse que les dieux (pas d'aides dessous), sous les quatre autres.
    constexpr float kApolloShare = 0.5f;
    g.row_h = std::min(300.f, (g.reserve_y - 8.f - 24.f - g.rows_y) / (4.f + kApolloShare));
    // Chaque ligne de dieu cède 5 % de sa hauteur aux cartes des créatures, plus hautes d'autant.
    constexpr float kGiveToCards = 0.05f;
    const float given = g.row_h * kGiveToCards * (4.f + kApolloShare);
    g.card_h += given;
    g.rows_y += given;
    g.row_h *= 1.f - kGiveToCards;
    // Pioche et défausse : la carte du dessus garde le format du dos de carte couché (512 × 360), quelle
    // que soit la hauteur des cartes ; les créatures prennent le reste de la largeur.
    const float pile_h = (g.card_h - 8.f) / 2.f;
    g.pile_w = (pile_h - 7.5f) * 512.f / 360.f + 7.5f;  // 7,5 : décalage des cartes empilées (pile)
    g.piles_x = a.position.x + a.size.x - pad - g.pile_w;
    g.card_w = (g.piles_x - 8.f - g.cards_x - 12.f) / 3.f;
    g.apollo = {{a.position.x + 8.f, g.rows_y + 4.f * g.row_h + 2.f}, {a.size.x - 16.f, g.row_h * kApolloShare - 4.f}};
    // zone du portrait, à gauche : le dieu entier (portraits en 3:4 sur la hauteur de la ligne), sans manger les cases
    g.art_w = std::clamp((g.row_h - 4.f) * 0.75f, 0.16f * (a.size.x - 2 * pad), 0.26f * (a.size.x - 2 * pad));
    g.portrait_x = a.position.x + pad + g.art_w;
    g.cell_x0 = a.position.x + pad + g.art_w + 4.f;
    g.cell_w = (a.size.x - 2 * pad - g.art_w - 4.f) / (kTrackLevels + 1);  // 10 cases + « +10 »
    // Les cases d'offrande en haut de la ligne, les aides du dieu (prix, bâtiment, pouvoir) dessous.
    g.cell_r = std::min(g.cell_w * 0.32f, g.row_h * 0.115f);  // cases d'offrande compactes : la place va aux aides
    g.cell_dy = 4.f + g.cell_r + 2.f;
    g.hint_dy = g.cell_dy + g.cell_r + 3.f;
    g.hint_h = std::max(0.f, g.row_h - g.hint_dy - 7.f);
    return g;
}

}  // namespace

sf::FloatRect gods_area(sf::FloatRect area) {
    const Geo g = geometry(area);
    return {{area.position.x + 8.f, g.rows_y}, {area.size.x - 16.f, g.apollo.position.y + g.apollo.size.y + 2.f - g.rows_y}};
}

namespace {

sf::FloatRect card_rect(const Geo& g, sf::FloatRect /*a*/, int slot) {
    return {{g.cards_x + static_cast<float>(slot) * (g.card_w + 6.f), g.cards_y}, {g.card_w, g.card_h}};
}
sf::FloatRect draw_pile_rect(const Geo& g) { return {{g.piles_x, g.cards_y}, {g.pile_w, (g.card_h - 8.f) / 2.f}}; }
sf::FloatRect discard_pile_rect(const Geo& g) { return {{g.piles_x, g.cards_y + (g.card_h + 8.f) / 2.f}, {g.pile_w, (g.card_h - 8.f) / 2.f}}; }

sf::Color god_color(const std::string& god) {
    if (god == "zeus") return {150, 100, 215};
    if (god == "athena") return {225, 228, 240};
    if (god == "poseidon") return {60, 165, 205};
    if (god == "ares") return {196, 38, 36};  // rouge de sa cape
    return {236, 192, 70};  // Apollon
}

// Couleur du dieu, plus saturée et plus lumineuse : le liseré du dieu qui joue (Athéna, presque blanche,
// prend une teinte bleutée nette).
sf::Color vivid_god_color(const std::string& god) {
    const sf::Color c = god_color(god);
    float r = c.r / 255.f, g = c.g / 255.f, b = c.b / 255.f;
    const float mx = std::max({r, g, b}), mn = std::min({r, g, b});
    float h = 0.f;
    if (mx > mn) {
        const float d = mx - mn;
        if (mx == r) h = std::fmod((g - b) / d, 6.f);
        else if (mx == g) h = (b - r) / d + 2.f;
        else h = (r - g) / d + 4.f;
        if (h < 0.f) h += 6.f;
    }
    const float s = std::min(1.f, (mx > 0.f ? (mx - mn) / mx : 0.f) * 1.6f + 0.35f);
    const float v = std::max(mx, 0.95f);
    const float cc = v * s, x = cc * (1.f - std::fabs(std::fmod(h, 2.f) - 1.f)), m = v - cc;
    float rr = 0, gg = 0, bb = 0;
    if (h < 1.f) { rr = cc; gg = x; } else if (h < 2.f) { rr = x; gg = cc; } else if (h < 3.f) { gg = cc; bb = x; }
    else if (h < 4.f) { gg = x; bb = cc; } else if (h < 5.f) { rr = x; bb = cc; } else { rr = cc; bb = x; }
    const auto u8 = [](float f) { return static_cast<std::uint8_t>(std::clamp(f, 0.f, 1.f) * 255.f + 0.5f); };
    return {u8(rr + m), u8(gg + m), u8(bb + m), 190};  // un peu transparent : la bordure ne crie pas
}

const char* god_name(const std::string& god) {
    if (god == "zeus") return "Zeus";
    if (god == "athena") return "Athéna";
    if (god == "poseidon") return "Poséidon";
    if (god == "ares") return "Arès";
    return "Apollon";
}

// Illustrations (<dossier>/<id>.png, facultatives) : chargées à la demande, repli sur les formes.
std::string g_art_dir;
struct ArtEntry {
    std::unique_ptr<sf::Texture> tex;
    sf::IntRect trim;  // cadre des pixels visibles (alpha > 20)
};
// Chaque PNG n'est décodé qu'une fois : sf::Image (pour le cadre utile), puis la texture depuis l'image.
const ArtEntry& art_entry(const std::string& id) {
    static std::map<std::string, ArtEntry> cache;
    if (auto it = cache.find(id); it != cache.end()) return it->second;
    ArtEntry e;
    const std::string path = g_art_dir + "/" + id + ".png";
    sf::Image img;
    if (!g_art_dir.empty() && std::filesystem::exists(path) && img.loadFromFile(path)) {
        const auto sz = img.getSize();
        e.trim = {{0, 0}, {static_cast<int>(sz.x), static_cast<int>(sz.y)}};
        unsigned x0 = sz.x, y0 = sz.y, x1 = 0, y1 = 0;
        for (unsigned y = 0; y < sz.y; ++y)
            for (unsigned x = 0; x < sz.x; ++x)
                if (img.getPixel({x, y}).a > 20) { x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x); y1 = std::max(y1, y); }
        if (x1 >= x0 && y1 >= y0)
            e.trim = {{static_cast<int>(x0), static_cast<int>(y0)}, {static_cast<int>(x1 - x0 + 1), static_cast<int>(y1 - y0 + 1)}};
        e.tex = std::make_unique<sf::Texture>();
        e.tex->setSmooth(true);
        if (!e.tex->loadFromImage(img)) e.tex.reset();
        else (void)e.tex->generateMipmap();  // réduites à quelques dizaines de pixels : lissées comme celles du plateau
    }
    return cache.emplace(id, std::move(e)).first->second;
}

// Illustrations (<dossier>/<id>.png, facultatives) : chargées à la demande, repli sur les formes.
const sf::Texture* art(const std::string& id) { return art_entry(id).tex.get(); }

// Cadre utile d'une illustration : les icônes des aides s'y recadrent, sans marge vide à l'écran.
sf::IntRect art_trim(const std::string& id) { return art_entry(id).trim; }
// Union des cadres utiles de plusieurs calques d'une même icône (coque et voile, casque et crête).
sf::IntRect trim_union(std::initializer_list<const char*> ids) {
    std::optional<sf::IntRect> u;
    for (const char* id : ids) {
        if (!art(id)) continue;
        const auto r = art_trim(id);
        if (!u) { u = r; continue; }
        const int x0 = std::min(u->position.x, r.position.x), y0 = std::min(u->position.y, r.position.y);
        const int x1 = std::max(u->position.x + u->size.x, r.position.x + r.size.x), y1 = std::max(u->position.y + u->size.y, r.position.y + r.size.y);
        u = sf::IntRect{{x0, y0}, {x1 - x0, y1 - y0}};
    }
    return u.value_or(sf::IntRect{});
}

// Dessine la partie src de la texture aussi grande que possible dans ox (proportions gardées, centrée).
void draw_fit(sf::RenderTarget& t, const sf::Texture& tex, sf::IntRect src, sf::FloatRect box, sf::Color tint = sf::Color::White) {
    if (src.size.x <= 0 || src.size.y <= 0) return;
    const float k = std::min(box.size.x / static_cast<float>(src.size.x), box.size.y / static_cast<float>(src.size.y));
    const sf::Vector2f sz{static_cast<float>(src.size.x) * k, static_cast<float>(src.size.y) * k};
    sf::RectangleShape q(sz);
    q.setPosition({box.position.x + (box.size.x - sz.x) / 2.f, box.position.y + (box.size.y - sz.y) / 2.f});
    q.setTexture(&tex);
    q.setTextureRect(src);
    q.setFillColor(tint);
    t.draw(q);
}

// Icône recadrée sur son contenu, au plus grand dans le carré de côté size centré en c.
bool icon_fit(sf::RenderTarget& t, const std::string& id, sf::Vector2f c, float size) {
    const auto* tex = art(id);
    if (!tex) return false;
    draw_fit(t, *tex, art_trim(id), {{c.x - size / 2.f, c.y - size / 2.f}, {size, size}});
    return true;
}

// Dessine le haut de l'illustration (le visage) dans `r`, sans déformation.
void draw_art(sf::RenderTarget& t, const sf::Texture& tex, sf::FloatRect r, bool circle, float dim = 1.f, std::uint8_t alpha = 255) {  // cadrage centré : l'image est déjà recadrée par prepare_art
    const auto ts = tex.getSize();
    const int w = std::min(static_cast<int>(ts.x), static_cast<int>(static_cast<float>(ts.y) * r.size.x / r.size.y));
    const int h = std::min(static_cast<int>(ts.y), static_cast<int>(static_cast<float>(w) * r.size.y / r.size.x));
    const sf::IntRect crop({(static_cast<int>(ts.x) - w) / 2, (static_cast<int>(ts.y) - h) / 2}, {w, h});
    const auto shade = static_cast<std::uint8_t>(255.f * dim);
    if (circle) {
        sf::CircleShape c(r.size.x / 2.f, 48);
        c.setPosition(r.position);
        c.setTexture(&tex);
        c.setTextureRect(crop);
        c.setFillColor({shade, shade, shade, alpha});
        t.draw(c);
    } else {
        sf::RectangleShape q(r.size);
        q.setPosition(r.position);
        q.setTexture(&tex);
        q.setTextureRect(crop);
        q.setFillColor({shade, shade, shade, alpha});
        t.draw(q);
    }
}

// Opacité à la fraction f (0..1) de la largeur de la bande : pleine jusqu'à 62 %, puis une descente douce
// (smoothstep) jusqu'à 0 au bord. Les bandeaux sous les noms suivent la même courbe.
float fade_alpha(float f) {
    if (f <= 0.62f) return 1.f;
    const float u = (f - 0.62f) / 0.38f;
    return 1.f - u * u * (3.f - 2.f * u);
}

// Fondu des portraits des dieux : sur les 10 derniers % seulement, 0 pile au bord droit.
float portrait_alpha(float f) {
    if (f <= 0.9f) return 1.f;  // fondu sur les 10 derniers %
    const float u = (f - 0.9f) / 0.1f;
    return 1.f - u * u * (3.f - 2.f * u);
}

// Bandeau sombre horizontal qui suit le fondu du portrait (opaque à gauche, transparent à droite).
void draw_fade_band(sf::RenderTarget& t, sf::FloatRect r, std::uint8_t max_alpha) {
    constexpr int kN = 16;
    sf::VertexArray va(sf::PrimitiveType::TriangleStrip, 2 * (kN + 1));
    for (int i = 0; i <= kN; ++i) {
        const float f = static_cast<float>(i) / static_cast<float>(kN);
        const sf::Color c(10, 7, 6, static_cast<std::uint8_t>(static_cast<float>(max_alpha) * fade_alpha(f)));
        const float x = r.position.x + f * r.size.x;
        va[static_cast<std::size_t>(2 * i)] = {{x, r.position.y}, c};
        va[static_cast<std::size_t>(2 * i + 1)] = {{x, r.position.y + r.size.y}, c};
    }
    t.draw(va);
}

// Illustration en bande : visage en haut, opacité pleine sur 30 % de la largeur puis fondu jusqu'à 0 au bord droit.
void draw_fade_art(sf::RenderTarget& t, const sf::Texture& tex, sf::FloatRect r, float dim) {
    const auto ts = tex.getSize();
    // recadrage centré dans les deux sens : jamais d'image écrasée, quelle que soit la forme de la bande
    const float tw = std::min(static_cast<float>(ts.x), static_cast<float>(ts.y) * r.size.x / r.size.y);
    const float tx = (static_cast<float>(ts.x) - tw) / 2.f;
    const float th = std::min(static_cast<float>(ts.y), tw * r.size.y / r.size.x);
    const float ty = (static_cast<float>(ts.y) - th) / 2.f;
    const auto shade = static_cast<std::uint8_t>(255.f * dim);
    constexpr int kN = 16;
    sf::VertexArray va(sf::PrimitiveType::TriangleStrip, 2 * (kN + 1));
    for (int i = 0; i <= kN; ++i) {
        const float f = static_cast<float>(i) / static_cast<float>(kN);
        const sf::Color c(shade, shade, shade, static_cast<std::uint8_t>(255.f * portrait_alpha(f)));
        const float x = r.position.x + f * r.size.x;
        va[static_cast<std::size_t>(2 * i)] = {{x, r.position.y}, c, {tx + f * tw, ty}};
        va[static_cast<std::size_t>(2 * i + 1)] = {{x, r.position.y + r.size.y}, c, {tx + f * tw, ty + th}};
    }
    sf::RenderStates st;
    st.texture = &tex;
    t.draw(va, st);
}

const sf::Font* g_title_font = nullptr;  // police des titres (Cinzel), si chargée
const sf::Font* g_text_font = nullptr;   // police des mots (Marcellus), si chargée

// Marcellus et Cinzel ont des chiffres elzéviriens (le 1 ressemble à un I, le 0 à un O) : les nombres
// gardent la police passée à draw_track (DejaVu Sans Bold, voir main.cpp), centrés par number_text.hpp.
bool numeric(const std::string& s) {
    for (const char c : s) if (!(c >= '0' && c <= '9') && c != '+' && c != '/' && c != ' ') return false;
    return !s.empty();
}

void text(sf::RenderTarget& t, const sf::Font* body, const std::string& s, sf::Vector2f center,
          unsigned size, sf::Color color = sf::Color::White, bool left = false, bool title = false) {
    const sf::Font* font = numeric(s) ? body : title && g_title_font ? g_title_font : g_text_font ? g_text_font : body;
    if (!font) return;
    sf::Text txt(*font, sf::String::fromUtf8(s.begin(), s.end()), size);
    txt.setFillColor(color);
    if (numeric(s) && !left) {  // nombre centré (cases, pions, pastilles) : sur les dimensions de la police
        center_number(txt, center);
        t.draw(txt);
        return;
    }
    const auto b = txt.getLocalBounds();
    txt.setOrigin({std::round(b.position.x + (left ? 0.f : b.size.x / 2.f)), std::round(b.position.y + b.size.y / 2.f)});
    txt.setPosition({std::round(center.x), std::round(center.y)});  // pixels entiers : texte net
    t.draw(txt);
}

// Texte aligné à droite sur `right_x`, avec une ombre pour rester lisible sur une illustration.
void text_right(sf::RenderTarget& t, const sf::Font* body, const std::string& s, sf::Vector2f right_mid, unsigned size, sf::Color color, bool title = false) {
    const sf::Font* font = title && g_title_font ? g_title_font : g_text_font ? g_text_font : body;
    if (!font) return;
    sf::Text txt(*font, sf::String::fromUtf8(s.begin(), s.end()), size);
    const auto b = txt.getLocalBounds();
    txt.setOrigin({std::round(b.position.x + b.size.x), std::round(b.position.y + b.size.y / 2.f)});
    txt.setFillColor({0, 0, 0, 220});
    txt.setPosition({std::round(right_mid.x) + 1.f, std::round(right_mid.y) + 1.f});
    t.draw(txt);
    txt.setFillColor(color);
    txt.setPosition({std::round(right_mid.x), std::round(right_mid.y)});
    t.draw(txt);
}

void disc(sf::RenderTarget& t, sf::Vector2f c, float r, sf::Color fill, sf::Color line, float w = 2.f) {
    sf::CircleShape s(r, 64);
    s.setOrigin({r, r});
    s.setPosition(c);
    s.setFillColor(fill);
    s.setOutlineColor(line);
    s.setOutlineThickness(w);
    t.draw(s);
}

// Pion d'un joueur sur la piste : une colonne cannelée vue de haut (cercle bordé de cannelures arrondies,
// chapiteau intérieur), pour ne pas le confondre avec les cases violettes des réductions des Prêtres.
void column_pawn(sf::RenderTarget& t, sf::Vector2f c, float r, sf::Color fill, sf::Color edge, float thick) {
    constexpr int kFlutes = 12, kPer = 12, kN = kFlutes * kPer;
    const float depth = r * 0.16f;
    auto profile = [&](float a, float inset) {
        const float ph = std::fmod(a * kFlutes / 6.2831853f, 1.f);       // position dans la cannelure, 0..1
        const float u = (ph - 0.5f) / 0.36f;                             // creux sur 72 % de chaque cannelure
        const float notch = std::abs(u) < 1.f ? depth * std::sqrt(1.f - u * u) : 0.f;
        return r - inset - notch;
    };
    auto fan = [&](float inset, sf::Color col) {
        sf::VertexArray va(sf::PrimitiveType::TriangleFan, kN + 2);
        va[0] = {c, col};
        for (int i = 0; i <= kN; ++i) {
            const float a = 6.2831853f * static_cast<float>(i) / kN;
            const float rr = profile(a, inset);
            va[static_cast<std::size_t>(i + 1)] = {{c.x + rr * std::cos(a), c.y + rr * std::sin(a)}, col};
        }
        t.draw(va);
    };
    fan(0.f, edge);
    fan(thick, fill);
    const sf::Color dark(static_cast<std::uint8_t>(fill.r * 0.7f), static_cast<std::uint8_t>(fill.g * 0.7f),
                         static_cast<std::uint8_t>(fill.b * 0.7f), fill.a);
    disc(t, c, r * 0.58f, dark, sf::Color(edge.r, edge.g, edge.b, static_cast<std::uint8_t>(edge.a * 0.6f)), 1.f);
}

void rect(sf::RenderTarget& t, sf::FloatRect r, sf::Color fill, sf::Color line = sf::Color::Transparent, float width = 1.f) {
    sf::RectangleShape s(r.size);
    s.setPosition(r.position);
    s.setFillColor(fill);
    s.setOutlineColor(line);
    s.setOutlineThickness(line.a ? width : 0.f);
    t.draw(s);
}

// Case numérotée de la piste, centrée en `c` : anneau, intérieur violet si nos Prêtres couvrent la mise,
// puis le chiffre `number` (0 : aucun, la case est sous un pion).
void bid_cell(sf::RenderTarget& t, const sf::Font* font, sf::Vector2f c, float cell_r, int number, bool usable, bool by_priests,
              sf::Color ring, bool hot) {
    disc(t, c, cell_r, usable ? sf::Color(26, 20, 18, 190) : sf::Color(36, 30, 27, 190), ring, hot ? 3.f : 2.f);
    if (by_priests)  // intérieur teinté de violet, l'anneau garde sa couleur (le violet plein est celui d'un joueur)
        disc(t, c, cell_r - 3.f, sf::Color(110, 60, 160, 150), sf::Color::Transparent, 0.f);
    if (number > 0)
        text(t, font, std::to_string(number), c, number < 10 ? 14 : 12,
             by_priests ? sf::Color(235, 215, 255) : usable ? sf::Color(210, 180, 110) : sf::Color(90, 76, 60));
}

// Centre de la case `col` (1..10 numérotées, 11 = « +10 ») de la ligne du dieu `god_index`.
sf::Vector2f cell_center(const Geo& g, int god_index, int col) {
    return {g.cell_x0 + (static_cast<float>(col) - 0.5f) * g.cell_w,
            g.rows_y + static_cast<float>(god_index) * g.row_h + g.cell_dy};
}

// Les dieux dans l'ordre du tirage de ce cycle (celui de la piste des dieux), puis ceux qui ne
// jouent pas (cachés à 3-4 joueurs), qui restent en bas, grisés.
std::array<std::string, 4> row_gods(const GameView& v) {
    std::array<std::string, 4> rows;
    std::size_t n = 0;
    for (const auto& g : v.gods_visible)
        if (n < rows.size()) rows[n++] = g;
    for (const char* g : kGods)
        if (n < rows.size() && std::find(rows.begin(), rows.begin() + static_cast<std::ptrdiff_t>(n), g) == rows.begin() + static_cast<std::ptrdiff_t>(n))
            rows[n++] = g;
    return rows;
}

bool god_in_play(const GameView& v, const std::string& god) {
    return std::find(v.gods_visible.begin(), v.gods_visible.end(), god) != v.gods_visible.end();
}

}  // namespace

sf::FloatRect god_row(const GameView& view, sf::FloatRect area, const std::string& god) {
    const Geo g = geometry(area);
    if (god == "apollo") return g.apollo;
    const auto rows = row_gods(view);
    for (std::size_t i = 0; i < rows.size(); ++i)
        if (rows[i] == god) return {{area.position.x + 8.f, g.rows_y + static_cast<float>(i) * g.row_h}, {area.size.x - 16.f, g.row_h}};
    return {};
}

std::optional<sf::Vector2f> bid_pawn_center(const GameView& view, sf::FloatRect area, const std::string& god) {
    const auto bid = view.bids.find(god);
    if (bid == view.bids.end() || god == "apollo") return std::nullopt;
    const Geo g = geometry(area);
    const auto rows = row_gods(view);
    for (std::size_t i = 0; i < rows.size(); ++i)
        if (rows[i] == god)
            return cell_center(g, static_cast<int>(i), std::clamp(bid->second.amount - 10 * bid_tens(bid->second.amount), 1, kTrackLevels));
    return std::nullopt;
}

Reserve reserve_of(const GameView& view, int player) {
    int fleets = 0, troops = 0;
    for (const auto& [pos, f] : view.fleets) if (f.first == player) fleets += f.second;
    for (const auto& [isl, t] : view.troops) if (t.first == player) troops += t.second;
    return {std::max(0, kMaxFleets - fleets), std::max(0, kMaxTroops - troops)};
}

int temple_discounts_left(const GameView& view, int player, int* owned) {
    int temples = 0;
    for (const auto& [island, slots] : view.buildings) {
        const auto o = view.island_owner.find(island);
        if (o == view.island_owner.end() || o->second != player) continue;
        for (const auto& b : slots) temples += b && (*b == "temple" || *b == "metropolis") ? 1 : 0;
    }
    if (owned) *owned = temples;
    const auto me = view.player(player);
    int used = me ? me->temples_used : 0;
    if (view.actor() == player) used = std::max(used, view.turn_temple_used);
    return std::max(0, temples - used);
}

void set_art_dir(const std::string& dir) { g_art_dir = dir; }
void set_title_font(const sf::Font* font) { g_title_font = font; }
void set_text_font(const sf::Font* font) { g_text_font = font; }

std::optional<CreatureHit> creature_hit(sf::FloatRect area, sf::Vector2f p) {
    const Geo g = geometry(area);
    for (int i = 0; i < 3; ++i)
        if (card_rect(g, area, i).contains(p)) return CreatureHit{CreatureHit::Kind::Slot, i};
    if (draw_pile_rect(g).contains(p)) return CreatureHit{CreatureHit::Kind::Draw, 0};
    if (discard_pile_rect(g).contains(p)) return CreatureHit{CreatureHit::Kind::Discard, 0};
    return std::nullopt;
}

bool plus10_available(const GameView& v, int seat, const std::string& god, int tens) {
    if (v.phase != "offerings" || v.bidder() != seat) return false;
    if (v.displaced && v.displaced->second == god) return false;  // un dieu qu'on vient de perdre est interdit
    const auto me = v.player(seat);
    if (!me || !me->gold) return false;
    const auto bid = v.bids.find(god);
    const int lowest = 10 * tens + 1;  // plus petite mise de cette dizaine
    if (v.rules.bid_cap != 0 && lowest > v.rules.bid_cap) return false;
    if (bid != v.bids.end() && bid->second.amount >= lowest + 9) return false;
    int sum = lowest, count = 1;  // toutes nos offrandes doivent rester payables (deux à 2 joueurs)
    for (const auto& [g, b] : v.bids)
        if (g != god && g != "apollo" && b.player == seat) sum += b.amount, ++count;
    return std::max(count, sum - me->priests) <= *me->gold;
}

int offering_cost(const GameView& v, int seat, const std::string& god, int amount) {
    // Le moteur fait payer le total des offrandes d'un joueur, moins 1 PO par Prêtre, jamais moins de 1 PO par
    // offrande (core/src/cycle.cpp, offerings_cost). À 2 joueurs, l'autre mise du joueur consomme donc une part
    // des Prêtres : ce que coûte celle-ci est la différence entre le total avec et sans elle.
    const auto me = v.player(seat);
    const int priests = me ? me->priests : 0;
    int sum = 0, count = 0;
    for (const auto& [g, b] : v.bids)
        if (g != god && g != "apollo" && b.player == seat) sum += b.amount, ++count;
    const auto total = [&](int s, int n) { return n == 0 ? 0 : std::max(n, s - priests); };
    return total(sum + amount, count + 1) - total(sum, count);
}

std::optional<std::string> bid_refusal(const GameView& v, int seat, const std::string& god, int amount) {
    if (v.phase != "offerings" || v.bidder() != seat) return "Ce n'est pas à vous de miser.";
    if (v.displaced && v.displaced->second == god)
        return "Votre mise vient d'être dépassée sur ce dieu : misez sur un autre dieu.";
    if (god == "apollo") return std::nullopt;
    if (amount < 1 || amount > 255) return "Mise impossible.";
    if (v.rules.bid_cap != 0 && amount > v.rules.bid_cap)
        return "Offrande plafonnée à " + std::to_string(v.rules.bid_cap) + " dans cette partie.";
    if (const auto bid = v.bids.find(god); bid != v.bids.end() && amount <= bid->second.amount)
        return "Il faut miser plus de " + std::to_string(bid->second.amount) + " sur ce dieu.";
    const auto me = v.player(seat);
    if (!me || !me->gold) return std::nullopt;  // or inconnu : le serveur tranchera
    int sum = amount, count = 1;  // toutes nos offrandes doivent rester payables (plusieurs à 2 joueurs)
    for (const auto& [g, b] : v.bids)
        if (g != god && b.player == seat) sum += b.amount, ++count;
    const int cost = std::max(count, sum - me->priests);
    if (cost > *me->gold)
        return "Offrande trop chère : " + std::to_string(cost) + " PO à payer, vous en avez " + std::to_string(*me->gold) + ".";
    return std::nullopt;
}

namespace {
// Fond de la case d'un dieu : le bois sombre légèrement teinté (Arès orange, Zeus violet, Athéna blanc, Apollon jaune, Poséidon cyan).
sf::Color god_back(const std::string& god, sf::Color base) {
    sf::Color tint = base;
    if (god == "ares") tint = {225, 45, 45};  // rouge de sa cape : moins brun, contraste proche des autres dieux
    else if (god == "zeus") tint = {170, 90, 230};
    else if (god == "athena") tint = {245, 245, 245};
    else if (god == "apollo") tint = {255, 220, 60};
    else if (god == "poseidon") tint = {50, 210, 230};
    const auto m = [](int a, int b) { return static_cast<std::uint8_t>(a + (b - a) * 0.17f); };
    return {m(base.r, tint.r), m(base.g, tint.g), m(base.b, tint.b)};
}

int apollo_slots(const GameView& v) { return std::max<int>(4, static_cast<int>(v.apollo_order.size())); }
// Mêmes ronds que les cases d'offrande des autres dieux, et même pion (rayon x 1,3).
float apollo_radius(const Geo& g) { return g.cell_r; }
float apollo_pawn_radius(const Geo& g) { return g.cell_r * 1.3f; }
// Disposition de la case d'Apollon (schéma de l'utilisateur, 13/12/2026) : un groupe centré dans la zone
// des cases — la corne d'abondance, la case 1 (la seule qui gagne la corne), un séparateur, les autres
// cases au pas des cases des autres dieux, un séparateur, puis « + » et le revenu (1 pièce, ou 4 pour un
// joueur qui n'a qu'une île). La place des 4 pièces est toujours réservée : le groupe ne bouge pas.
struct ApolloLayout {
    float cy = 0, r = 0, pitch = 0;
    float horn_x = 0, horn_size = 0;  // centre et taille de la corne
    float first_x = 0;                // case 1
    float sep1 = 0, sep2 = 0;         // séparateurs verticaux
    float others_x0 = 0;              // centre de la case 2
    float plus_x = 0, coin_x0 = 0, coin_size = 0;  // « + », centre de la première pièce
};
constexpr float kApolloCoinStep = 0.42f;  // pièces en rangée, comme celles des recrues (coin_row)
// Taille des pièces dans les aides des recrues (recruit_hint, cases du carré de 4 sous les cases d'offrande).
float recruit_icon_size(const Geo& g) {
    constexpr float kPlus = 14.f, kGap = 4.f, kCoin = 0.78f, kSpread = 1.f + 0.42f * 3.f;
    const float w = g.cell_w * (kTrackLevels + 1) * 2.f / 3.f / 2.f, h = g.hint_h / 2.f;
    return std::clamp(std::min(h * 0.86f, (w - kPlus - 2 * kGap) / (1.f + kCoin * kSpread)), 8.f, 44.f);
}
float recruit_coin_size(const Geo& g) { return recruit_icon_size(g) * 0.78f; }
// Taille du « + » des aides des recrues (recruit_hint).
unsigned recruit_plus_size(const Geo& g) { return static_cast<unsigned>(std::clamp(recruit_icon_size(g) * 0.55f, 10.f, 20.f)); }
ApolloLayout apollo_layout(const Geo& g) {
    ApolloLayout l;
    l.r = apollo_radius(g);
    l.pitch = g.cell_w;
    l.cy = g.apollo.position.y + g.apollo.size.y / 2.f;
    // corne grande, mais dans la case (ni le cadre ni la case 1 ne sont chevauchés)
    l.horn_size = std::min(l.pitch * 1.35f, g.apollo.size.y - 6.f);
    l.coin_size = recruit_coin_size(g);  // même taille que les pièces des recrues (soldats, navires)
    // largeurs du groupe, de gauche à droite (en partant du bord gauche de la corne)
    const float horn_to_first = std::max(l.pitch * 0.95f, l.horn_size / 2.f + apollo_pawn_radius(g) + 6.f), first_to_sep = l.pitch * 0.85f, sep_to_slot = l.pitch * 0.9f;
    const float slots = l.pitch * 2.f, slot_to_sep = l.pitch * 0.9f, sep_to_plus = l.pitch * 0.6f, plus_to_coin = l.pitch * 0.55f;
    const float coins = l.coin_size * (1.f + kApolloCoinStep * 3.f);  // toujours la place de 4 pièces
    const float width = l.horn_size / 2.f + horn_to_first + first_to_sep + sep_to_slot + slots + slot_to_sep + sep_to_plus +
                        plus_to_coin + coins - l.coin_size / 2.f;
    const float zone0 = g.cell_x0, zone1 = g.cell_x0 + g.cell_w * 11.f;
    const float x = zone0 + std::max(0.f, (zone1 - zone0 - width) / 2.f);
    l.horn_x = x + l.horn_size / 2.f;
    l.first_x = l.horn_x + horn_to_first;
    l.sep1 = l.first_x + first_to_sep;
    l.others_x0 = l.sep1 + sep_to_slot;
    l.sep2 = l.others_x0 + slots + slot_to_sep;
    l.plus_x = l.sep2 + sep_to_plus;
    l.coin_x0 = l.plus_x + plus_to_coin;
    return l;
}
sf::Vector2f apollo_center(const Geo& g, const GameView& v, int i) {
    const ApolloLayout l = apollo_layout(g);
    if (i == 0) return {l.first_x, l.cy};
    // au pas des cases des autres dieux ; au-delà de 3 cases de plus (5 joueurs), elles se resserrent
    const int others = apollo_slots(v) - 1;
    const float step = l.pitch * std::min(1.f, 3.f / static_cast<float>(others));
    return {l.others_x0 + static_cast<float>(i - 1) * step, l.cy};
}
// Séparateur fin et doré, plus clair au centre, qui s'estompe vers le haut et le bas.
void apollo_separator(sf::RenderTarget& t, float x, float y0, float h) {
    const auto column = [&](float cx, sf::Color c) {
        const float top = y0 + h * 0.1f, mid = y0 + h * 0.5f, bottom = y0 + h * 0.9f;
        sf::Color clear = c;
        clear.a = 0;
        sf::VertexArray va(sf::PrimitiveType::TriangleStrip, 6);
        va[0] = sf::Vertex{{cx, top}, clear};
        va[1] = sf::Vertex{{cx + 1.f, top}, clear};
        va[2] = sf::Vertex{{cx, mid}, c};
        va[3] = sf::Vertex{{cx + 1.f, mid}, c};
        va[4] = sf::Vertex{{cx, bottom}, clear};
        va[5] = sf::Vertex{{cx + 1.f, bottom}, clear};
        t.draw(va);
    };
    const float cx = std::round(x);
    column(cx - 1.f, {205, 165, 90, 90});
    column(cx, {225, 185, 105, 170});
    column(cx + 1.f, {205, 165, 90, 90});
}
}  // namespace

// --- Cartes créatures : dos, face, piles -----------------------------------------------------

// Illustration d'une carte. Une carte couchée (pioche, défausse : plus larges que hautes) montre son
// illustration en portrait tournée d'un quart de tour (haut de l'image à droite), au lieu d'en rogner le milieu.
void draw_card_art(sf::RenderTarget& t, const sf::Texture& tex, sf::FloatRect r, float dim = 1.f) {
    const auto ts = tex.getSize();
    if (!(r.size.x > r.size.y && ts.y > ts.x)) { draw_art(t, tex, r, false, dim); return; }
    // cadrage centré au rapport de la carte tournée : la hauteur de l'image court le long de la largeur
    const float tw = std::min(static_cast<float>(ts.x), static_cast<float>(ts.y) * r.size.y / r.size.x);
    const float th = std::min(static_cast<float>(ts.y), tw * r.size.x / r.size.y);
    const float tx = (static_cast<float>(ts.x) - tw) / 2.f, ty = (static_cast<float>(ts.y) - th) / 2.f;
    const float x0 = r.position.x, y0 = r.position.y, x1 = x0 + r.size.x, y1 = y0 + r.size.y;
    const auto shade = static_cast<std::uint8_t>(255.f * dim);
    const sf::Color c(shade, shade, shade);
    sf::VertexArray va(sf::PrimitiveType::TriangleStrip, 4);
    va[0] = {{x0, y0}, c, {tx, ty + th}};       // bas-gauche de l'image en haut à gauche
    va[1] = {{x0, y1}, c, {tx + tw, ty + th}};  // bas-droite en bas à gauche
    va[2] = {{x1, y0}, c, {tx, ty}};            // haut-gauche en haut à droite
    va[3] = {{x1, y1}, c, {tx + tw, ty}};       // haut-droite en bas à droite
    sf::RenderStates st;
    st.texture = &tex;
    t.draw(va, st);
}

// Dos d'une carte : l'illustration card_back si elle existe, sinon un motif (bordure dorée, médaillon).
void card_back(sf::RenderTarget& t, sf::FloatRect r) {
    if (const auto* tex = art("card_back")) { draw_card_art(t, *tex, r); rect(t, r, sf::Color::Transparent, {20, 14, 26}); return; }
    rect(t, r, {58, 34, 84}, {20, 14, 26});
    const float m = std::max(3.f, std::min(r.size.x, r.size.y) * 0.08f);
    rect(t, {{r.position.x + m, r.position.y + m}, {r.size.x - 2 * m, r.size.y - 2 * m}}, {74, 44, 104}, {200, 160, 80});
    const sf::Vector2f c = r.position + r.size / 2.f;
    const float rr = std::min(r.size.x, r.size.y) * 0.22f;
    disc(t, c, rr, {46, 26, 66}, {200, 160, 80}, 1.5f);
    sf::CircleShape gem(rr * 0.5f, 6);  // hexagone doré, comme les cornes du plateau
    gem.setOrigin({rr * 0.5f, rr * 0.5f});
    gem.setPosition(c);
    gem.setFillColor({222, 180, 64});
    t.draw(gem);
}

// Face d'une carte : illustration, nom et type sur un bandeau.
void card_face(sf::RenderTarget& t, const std::string& id, sf::FloatRect r, const sf::Font* font, float dim = 1.f) {
    rect(t, r, {70, 54, 86}, {20, 14, 26});
    if (const auto* tex = art(id)) draw_card_art(t, *tex, {{r.position.x + 2.f, r.position.y + 2.f}, {r.size.x - 4.f, r.size.y - 4.f}}, dim);
    const float band = std::clamp(r.size.y * 0.22f, 16.f, 40.f);
    rect(t, {{r.position.x + 2.f, r.position.y + r.size.y - band - 2.f}, {r.size.x - 4.f, band}}, sf::Color(20, 14, 26, 205));
    const auto* info = creature_info(id);
    const unsigned size = static_cast<unsigned>(std::clamp(band * 0.42f, 9.f, 16.f));
    const sf::Color white(255, 255, 255, static_cast<std::uint8_t>(255.f * std::max(dim, 0.5f)));
    if (band >= 28.f) {
        text(t, font, creature_name(id), {r.position.x + r.size.x / 2.f, r.position.y + r.size.y - band * 0.68f}, size, white, false, true);
        text(t, font, info && info->figurine ? "figurine" : "effet immédiat", {r.position.x + r.size.x / 2.f, r.position.y + r.size.y - band * 0.26f},
             std::max(9u, size - 3), info && info->figurine ? sf::Color(220, 170, 255) : sf::Color(200, 200, 180));
    } else {
        text(t, font, creature_name(id), {r.position.x + r.size.x / 2.f, r.position.y + r.size.y - 2.f - band / 2.f}, size, white, false, true);
    }
}

// Pile de `n` cartes dans `r` : quelques rectangles décalés, la carte du dessus en haut à gauche.
// Rend le rectangle de la carte du dessus.
sf::FloatRect pile(sf::RenderTarget& t, sf::FloatRect r, int n) {
    const int layers = std::clamp((n + 3) / 4, n > 0 ? 1 : 0, 4);
    constexpr float kStep = 2.5f;
    const sf::Vector2f size{r.size.x - kStep * 3.f, r.size.y - kStep * 3.f};
    for (int k = layers - 1; k >= 1; --k) {
        const sf::FloatRect under{{r.position.x + kStep * static_cast<float>(k), r.position.y + kStep * static_cast<float>(k)}, size};
        rect(t, under, {40, 26, 52}, {150, 120, 70});
    }
    return {r.position, size};
}

// --- Aides de jeu sous les cases d'un dieu : prix des recrues, bâtiment, pouvoir ----------------

const sf::Color kPurple(160, 90, 230);  // ce que paient les Prêtres (offrandes) et les Temples (créatures)
const char* const kPriestHelp = "Prêtres (Zeus) : chacun réduit de 1 PO vos offrandes, à chaque cycle.\nUne offrande coûte toujours au moins 1 PO.\nSur la piste, les cases en violet sont celles que vos Prêtres paient.";
const char* const kPhilosopherHelp = "Philosophes (Athéna) : au 4e, les 4 deviennent une Métropole,\nposée sur une de vos îles.";
const char* const kTempleHelp = "Temples : chacun réduit de 1 PO un achat de créature, une fois par cycle.\nUn Temple pris à un adversaire sert aussitôt ; une Métropole compte comme un Temple.\nUne créature coûte toujours au moins 1 PO. Les pièces en violet sont payées par vos Temples.";

// Pièce d'or ; `purple` : payée par un Prêtre ou un Temple.
void coin(sf::RenderTarget& t, sf::Vector2f c, float size, bool purple = false) {
    if (const auto* tex = art("icon_coin")) draw_art(t, *tex, {{c.x - size / 2.f, c.y - size / 2.f}, {size, size}}, false);
    else disc(t, c, size / 2.f - 1.f, {222, 180, 64}, {150, 110, 30}, 1.f);
    if (purple) disc(t, c, size / 2.f - 1.f, sf::Color(kPurple.r, kPurple.g, kPurple.b, 140), sf::Color(215, 170, 255), 1.5f);
}

// Pièce d'opacité `alpha` (0..1).
void coin_faded(sf::RenderTarget& t, sf::Vector2f c, float size, float alpha) {
    const auto a = static_cast<std::uint8_t>(255.f * std::clamp(alpha, 0.f, 1.f));
    if (const auto* tex = art("icon_coin")) draw_art(t, *tex, {{c.x - size / 2.f, c.y - size / 2.f}, {size, size}}, false, 1.f, a);
    else disc(t, c, size / 2.f - 1.f, {222, 180, 64, a}, {150, 110, 30, a}, 1.f);
}
// Pièce qui revient (fin du tour) : fondu en grossissant, `u` de 0 à 1 ; rien avant 0.
void coin_return(sf::RenderTarget& t, sf::Vector2f c, float size, float u) {
    if (u <= 0.f) return;
    if (u >= 1.f) { coin(t, c, size); return; }
    const float e = 1.f - (1.f - u) * (1.f - u);  // taille : vite au début, puis se pose
    coin_faded(t, c, size * (0.5f + 0.5f * e), u * u * (3.f - 2.f * u));  // opacité : fondu doux sur toute la durée
}

// Échange de place des lignes de dieux : le rang de chaque dieu et son trajet en cours, en rangs (pas en pixels :
// redimensionner la fenêtre ne fait rien bouger). Rend le décalage à appliquer à la ligne de `god`, dont le rang est
// maintenant `row` (lignes de `row_h` px) : nul hors animation.
sf::Vector2f row_shift(const std::string& god, int row, float row_h) {
    struct Trip { float from = 0.f, to = 0.f, start = -1.f; };
    static std::map<std::string, Trip> trips;
    static const sf::Clock clock;
    constexpr float kDuration = 0.8f;
    const float now = clock.getElapsedTime().asSeconds();
    const auto r = static_cast<float>(row);
    auto [it, fresh] = trips.try_emplace(god, Trip{r, r, -1.f});
    Trip& tr = it->second;
    const auto at = [&](float u) {  // rang affiché à la fraction u du trajet (accélère puis ralentit)
        const float e = u * u * (3.f - 2.f * u);
        return tr.from + (tr.to - tr.from) * e;
    };
    const float u = tr.start < 0.f ? 1.f : std::clamp((now - tr.start) / kDuration, 0.f, 1.f);
    if (!fresh && tr.to != r) {  // nouveau rang : on part d'où la ligne est affichée
        tr = {at(u), r, now};
        return {0.f, (tr.from - r) * row_h};
    }
    if (fresh || u >= 1.f) { tr = {r, r, -1.f}; return {}; }
    const float arc = std::sin(3.14159265f * u) * row_h * 0.35f * (tr.to < tr.from ? -1.f : 1.f);  // monte : à gauche
    return {arc, (at(u) - r) * row_h};
}

// Joueur qui réfléchit : 3/4 de cercle vert, estompé à ses deux bouts, qui tourne (un tour en 2,5 s) autour
// de sa pastille de rayon `r`, sur `w` px à l'extérieur.
void thinking_arc(sf::RenderTarget& t, sf::Vector2f c, float r, float w) {
    static const sf::Clock clock;
    constexpr int kSteps = 72;
    constexpr float kSpan = 0.75f * 6.2831853f, kFade = 0.3f;  // part de l'arc qui s'estompe à chaque bout
    const float spin = clock.getElapsedTime().asSeconds() * 6.2831853f / 2.5f;
    sf::VertexArray strip(sf::PrimitiveType::TriangleStrip, (kSteps + 1) * 2);
    for (int i = 0; i <= kSteps; ++i) {
        const float a = static_cast<float>(i) / kSteps;
        const float edge = std::min({1.f, a / kFade, (1.f - a) / kFade});
        const auto alpha = static_cast<std::uint8_t>(255.f * edge * edge * (3.f - 2.f * edge));
        const float ang = spin + a * kSpan;
        const sf::Vector2f dir{std::cos(ang), std::sin(ang)};
        const sf::Color col(120, 255, 120, alpha);
        strip[static_cast<std::size_t>(i) * 2] = sf::Vertex{c + dir * (r - 0.5f), col};
        strip[static_cast<std::size_t>(i) * 2 + 1] = sf::Vertex{c + dir * (r + w), col};
    }
    t.draw(strip);
}

// `n` pièces qui se chevauchent de gauche à droite, à partir de `left` ; rend le bord droit.
float coin_row(sf::RenderTarget& t, sf::Vector2f left, float size, int n) {
    const float step = size * 0.42f;
    for (int k = 0; k < n; ++k) coin(t, {left.x + size / 2.f + static_cast<float>(k) * step, left.y}, size);
    return n > 0 ? left.x + size + static_cast<float>(n - 1) * step : left.x;
}

// Icône d'une recrue ou d'un bâtiment, centrée en `c` : "fleet", "troop", "priest", "philosopher", "building_*".
void hint_icon(sf::RenderTarget& t, const std::string& id, sf::Vector2f c, float size, sf::Color player) {
    sf::RectangleShape q({size, size});
    q.setOrigin({size / 2.f, size / 2.f});
    q.setPosition(c);
    if (id == "fleet" || id == "troop") {
        // deux calques recadrés ensemble sur leur contenu commun : l'icône remplit le carré
        const bool fleet = id == "fleet";
        const char* body_id = fleet ? "icon_ship_body" : "icon_soldier_body";
        const char* paint_id = fleet ? "icon_ship_sail" : "icon_soldier_crest";
        const sf::IntRect src = trim_union({body_id, paint_id});
        const sf::FloatRect box{{c.x - size / 2.f, c.y - size / 2.f}, {size, size}};
        if (const auto* body = art(body_id)) draw_fit(t, *body, src, box);
        else { disc(t, c, size / 2.f - 1.f, player, sf::Color::White, 1.f); return; }
        if (const auto* paint = art(paint_id)) draw_fit(t, *paint, src, box, player);
    } else if (id == "priest" || id == "philosopher") {
        disc(t, c, size / 2.f, {30, 26, 24}, id == "priest" ? sf::Color(170, 120, 220) : sf::Color(235, 235, 235), 1.5f);
        if (const auto* bust = art(id == "priest" ? "icon_priest" : "icon_philosopher")) {
            sf::CircleShape face(size / 2.f - 1.f);
            face.setOrigin({size / 2.f - 1.f, size / 2.f - 1.f});
            face.setPosition(c);
            face.setTexture(bust);
            t.draw(face);
        }
    } else if (icon_fit(t, id, c, size)) {
    } else {
        rect(t, {{c.x - size / 2.f, c.y - size / 2.f}, {size, size}}, {90, 80, 70}, {160, 140, 110});
    }
}

// Flèche horizontale de `a` à `b` (déplacement, rotation).
void arrow(sf::RenderTarget& t, sf::Vector2f a, sf::Vector2f b, sf::Color color) {
    rect(t, {{a.x, a.y - 1.f}, {b.x - a.x - 5.f, 2.f}}, color);
    sf::ConvexShape head(3);
    head.setPoint(0, {b.x, b.y});
    head.setPoint(1, {b.x - 7.f, b.y - 5.f});
    head.setPoint(2, {b.x - 7.f, b.y + 5.f});
    head.setFillColor(color);
    t.draw(head);
}

// Triangle aux coins arrondis (rayon rc) : triangle rentré de rc, bords épaissis de rc, un disque à chaque coin.
void rounded_triangle(sf::RenderTarget& t, std::array<sf::Vector2f, 3> p, float rc, sf::Color color) {
    const sf::Vector2f g = (p[0] + p[1] + p[2]) / 3.f;
    for (auto& q : p) { const sf::Vector2f d = q - g; const float l = std::hypot(d.x, d.y); if (l > 2.f * rc) q -= d / l * (2.f * rc); }
    sf::ConvexShape tri(3);
    for (std::size_t i = 0; i < 3; ++i) tri.setPoint(i, p[i]);
    tri.setFillColor(color);
    t.draw(tri);
    for (std::size_t i = 0; i < 3; ++i) {
        const sf::Vector2f a = p[i], b = p[(i + 1) % 3];
        const sf::Vector2f e = b - a;
        const float l = std::hypot(e.x, e.y);
        if (l <= 0.f) continue;
        sf::Vector2f n{e.y / l, -e.x / l};
        if ((n.x * (g.x - a.x) + n.y * (g.y - a.y)) > 0.f) n = -n;  // normale vers l'extérieur
        sf::ConvexShape q(4);
        q.setPoint(0, a); q.setPoint(1, b); q.setPoint(2, b + n * rc); q.setPoint(3, a + n * rc);
        q.setFillColor(color);
        t.draw(q);
        sf::CircleShape c(rc, 16);
        c.setOrigin({rc, rc});
        c.setPosition(a);
        c.setFillColor(color);
        t.draw(c);
    }
}

// Deux flèches imbriquées sur un même cercle (centre c, rayon R, trait w), qui se suivent dans le sens des
// aiguilles d'une montre : vrais arcs de cercle, queue arrondie, pointe aux coins arrondis.
void rotation_arrows(sf::RenderTarget& t, sf::Vector2f c, float R, float w, sf::Color color) {
    constexpr float kPi = 3.14159265f;
    const float span = kPi * 0.62f;            // longueur de chaque arc (sans la pointe)
    const float head_len = w * 2.1f, head_w = w * 2.3f;
    for (int k = 0; k < 2; ++k) {
        const float a0 = -kPi * 0.92f + static_cast<float>(k) * kPi, a1 = a0 + span;
        constexpr int kN = 40;
        sf::VertexArray va(sf::PrimitiveType::TriangleStrip, 2 * (kN + 1));
        for (int i = 0; i <= kN; ++i) {
            const float a = a0 + (a1 - a0) * static_cast<float>(i) / kN;
            const sf::Vector2f u{std::cos(a), std::sin(a)};
            va[static_cast<std::size_t>(2 * i)] = {c + u * (R - w / 2.f), color};
            va[static_cast<std::size_t>(2 * i + 1)] = {c + u * (R + w / 2.f), color};
        }
        t.draw(va);
        sf::CircleShape cap(w / 2.f, 20);  // queue arrondie
        cap.setOrigin({w / 2.f, w / 2.f});
        cap.setPosition(c + sf::Vector2f{std::cos(a0), std::sin(a0)} * R);
        cap.setFillColor(color);
        t.draw(cap);
        // pointe : base sur le bout de l'arc, sommet un peu plus loin le long du cercle
        const sf::Vector2f u1{std::cos(a1), std::sin(a1)};
        const float at = a1 + head_len / R;
        const sf::Vector2f tip = c + sf::Vector2f{std::cos(at), std::sin(at)} * R;
        rounded_triangle(t, {c + u1 * (R - head_w / 2.f), c + u1 * (R + head_w / 2.f), tip}, std::max(1.f, w * 0.28f), color);
    }
}

const char* building_of(const std::string& god) {
    if (god == "poseidon") return "building_port";
    if (god == "ares") return "building_fortress";
    if (god == "zeus") return "building_temple";
    return "building_university";
}

const char* building_help(const std::string& god) {
    if (god == "poseidon") return "Construire un Port : 2 PO.\nUn Port donne +1 en combat naval sur les cases voisines de l'île.";
    if (god == "ares") return "Construire une Forteresse : 2 PO.\nUne Forteresse donne +1 en défense de l'île.";
    if (god == "zeus") return "Construire un Temple : 2 PO.\nChaque Temple réduit de 1 PO un achat de créature, une fois par cycle\n(jamais moins de 1 PO par créature).";
    return "Construire une Université : 2 PO.\nLes 4 types de bâtiments (Port, Forteresse, Temple, Université) réunis\ndeviennent une Métropole.";
}

// Trait horizontal de la couleur du dieu (assombrie), qui s'efface vers les deux bords.
void fade_rule(sf::RenderTarget& t, float x0, float x1, float y, sf::Color c) {
    constexpr int kN = 12;
    sf::VertexArray va(sf::PrimitiveType::TriangleStrip, 2 * (kN + 1));
    for (int i = 0; i <= kN; ++i) {
        const float f = static_cast<float>(i) / static_cast<float>(kN);
        const float a = std::sin(f * 3.14159f);  // 0 aux bords, plein au milieu
        const sf::Color col(c.r, c.g, c.b, static_cast<std::uint8_t>(230.f * a));
        const float x = x0 + f * (x1 - x0);
        va[static_cast<std::size_t>(2 * i)] = {{x, y - 1.f}, col};
        va[static_cast<std::size_t>(2 * i + 1)] = {{x, y + 1.f}, col};
    }
    t.draw(va);
}

// Une recrue dans la case `box` : « + », l'icône, puis son prix en pièces (ou « gratuit »), aussi grand
// que la case le permet, centré.
// Disposition d'une recrue dans sa case : taille de l'icône, coin gauche du groupe, milieu vertical.
struct RecruitBox { float s = 0, x = 0, cy = 0; };
RecruitBox recruit_box(sf::FloatRect box) {
    constexpr float kPlus = 14.f, kGap = 4.f, kCoin = 0.78f, kSpread = 1.f + 0.42f * 3.f;  // largeur d'une rangée de 4 pièces / taille
    // même taille d'icône dans toutes les cases : celle qui laisse la place à 4 pièces
    float s = std::min(box.size.y * 0.86f, (box.size.x - kPlus - 2 * kGap) / (1.f + kCoin * kSpread));
    s = std::clamp(s, 8.f, 44.f);
    // largeur fixe (celle de 4 pièces) quel que soit le prix : « + », icônes et 1re pièce alignés d'une case à l'autre
    const float total = kPlus + s + kGap + kCoin * kSpread * s;
    return {s, box.position.x + std::max(0.f, (box.size.x - total) / 2.f), box.position.y + box.size.y / 2.f};
}
std::vector<sf::Vector2f> recruit_coins_at(sf::FloatRect box, int price, float* size) {
    const RecruitBox b = recruit_box(box);
    const float cs = b.s * 0.78f, left = b.x + 14.f + b.s + 4.f;
    if (size) *size = cs;
    std::vector<sf::Vector2f> out;
    for (int k = 0; k < price; ++k) out.push_back({left + cs / 2.f + static_cast<float>(k) * cs * 0.42f, b.cy});
    return out;
}
// Gris d'une recrue déjà achetée, posé sur l'icône seule (pas sur le fond), d'opacité `a` (0..1).
void grey_icon(sf::RenderTarget& t, const std::string& unit, sf::Vector2f c, float size, float a) {
    if (a <= 0.f) return;
    const auto al = static_cast<std::uint8_t>(235.f * std::min(a, 1.f));
    const bool fleet = unit == "fleet";
    const char* body_id = fleet ? "icon_ship_body" : "icon_soldier_body";
    const char* paint_id = fleet ? "icon_ship_sail" : "icon_soldier_crest";
    const sf::FloatRect box{{c.x - size / 2.f, c.y - size / 2.f}, {size, size}};
    if ((unit == "fleet" || unit == "troop") && art(body_id)) {
        const sf::IntRect src = trim_union({body_id, paint_id});
        draw_fit(t, *art(body_id), src, box, {70, 68, 74, al});
        if (const auto* paint = art(paint_id)) draw_fit(t, *paint, src, box, {125, 123, 128, al});
    } else {
        disc(t, c, size / 2.f, {60, 58, 64, al}, sf::Color::Transparent, 0.f);
    }
}
sf::Color greyed(sf::Color c, float a) {
    const float k = std::clamp(a, 0.f, 1.f) * 0.75f;
    const auto mix = [&](std::uint8_t v) { return static_cast<std::uint8_t>(static_cast<float>(v) * (1.f - k) + 105.f * k); };
    return {mix(c.r), mix(c.g), mix(c.b), c.a};
}

// `bought` : déjà achetée ce tour (grisée, prix parti) ; `anim` : pièces en partance ou de retour, gris en fondu.
float grey_of(bool bought, const RecapCoins* anim) { return anim && anim->grey >= 0.f ? anim->grey : bought ? 1.f : 0.f; }
// Pièces du prix aux centres `at` : achetée, seules celles en attente de départ ; de retour, en fondu ; sinon
// toutes sauf celles déjà parties.
void price_coins(sf::RenderTarget& t, const std::vector<sf::Vector2f>& at, float cs, bool bought, const RecapCoins* anim) {
    const int hidden = anim ? std::max(anim->hidden, 0) : 0;
    const int last = bought ? (anim ? hidden + anim->pending : 0) : static_cast<int>(at.size());
    for (int k = hidden; k < std::min(last, static_cast<int>(at.size())); ++k) {
        const auto i = static_cast<std::size_t>(k);
        if (!bought && anim && i < anim->appear.size()) coin_return(t, at[i], cs, anim->appear[i]);
        else coin(t, at[i], cs);
    }
}
void recruit_hint(sf::RenderTarget& t, const sf::Font* font, sf::FloatRect box, const std::string& unit, int price, sf::Color player,
                  bool bought = false, const RecapCoins* anim = nullptr) {
    const RecruitBox b = recruit_box(box);
    const float s = b.s, x = b.x, cy = b.cy;
    constexpr float kPlus = 14.f;
    const float grey = grey_of(bought, anim);
    text(t, font, "+", {x + kPlus / 2.f, cy - 1.f}, static_cast<unsigned>(std::clamp(s * 0.55f, 10.f, 20.f)), greyed({225, 210, 180}, grey));
    hint_icon(t, unit, {x + kPlus + s / 2.f, cy}, s, player);
    grey_icon(t, unit, {x + kPlus + s / 2.f, cy}, s, grey);
    const float cx = x + kPlus + s + 4.f;
    if (price == 0) {
        if (!bought) text(t, font, "gratuit", {cx, cy}, static_cast<unsigned>(std::clamp(s * 0.42f, 9.f, 15.f)), greyed({150, 220, 130}, grey), true);
        return;
    }
    float cs = 0.f;
    const auto at = recruit_coins_at(box, price, &cs);
    price_coins(t, at, cs, bought, anim);
}

// Prêtre ou Philosophe en grand dans `box` : « + », buste (torse et tête, fondu vers le bas, toute la
// hauteur de la case), puis son prix. Sans l'illustration, l'icône habituelle.
// Ovale sombre dont l'opacité décroît du centre vers tous les bords (fond discret derrière un texte).
void soft_oval(sf::RenderTarget& t, sf::Vector2f c, sf::Vector2f radius, std::uint8_t alpha) {
    constexpr int kSteps = 40;
    sf::VertexArray fan(sf::PrimitiveType::TriangleFan, kSteps + 2);
    fan[0] = sf::Vertex{c, sf::Color(10, 7, 6, alpha)};
    for (int i = 0; i <= kSteps; ++i) {
        const float a = 6.2831853f * static_cast<float>(i) / kSteps;
        fan[static_cast<std::size_t>(i) + 1] = sf::Vertex{{c.x + std::cos(a) * radius.x, c.y + std::sin(a) * radius.y}, sf::Color(10, 7, 6, 0)};
    }
    t.draw(fan);
}

// Pièces du prix d'un buste (Prêtre, Philosophe) : centres et taille.
std::vector<sf::Vector2f> bust_coins_at(sf::FloatRect box, int price, float* size) {
    constexpr float kPlus = 14.f, kAspect = 400.f / 480.f, kStep = 0.55f;
    const float cs = std::clamp(box.size.y * 0.3f, 10.f, 22.f);
    const float bh = std::min(box.size.y, (box.size.x - kPlus) / kAspect);
    const float bw = bh * kAspect;
    const float x = box.position.x + std::max(0.f, (box.size.x - kPlus - bw) / 2.f);
    const float top = box.position.y + box.size.y - bh;
    const sf::Vector2f mid{x + kPlus + bw / 2.f, top + bh * 0.74f};
    const float w = cs * (1.f + kStep * static_cast<float>(std::max(price - 1, 0)));
    if (size) *size = cs;
    std::vector<sf::Vector2f> out;
    for (int k = 0; k < price; ++k) out.push_back({mid.x - w / 2.f + cs / 2.f + static_cast<float>(k) * cs * kStep, mid.y});
    return out;
}

void bust_hint(sf::RenderTarget& t, const sf::Font* font, sf::FloatRect box, const std::string& bust, const std::string& unit, int price, sf::Color player,
               bool bought = false, const RecapCoins* anim = nullptr) {
    const auto* tex = art(bust);
    if (!tex) { recruit_hint(t, font, box, unit, price, player, bought, anim); return; }
    const float grey = grey_of(bought, anim);
    // « + » au niveau des épaules, buste sur toute la hauteur ; le prix (« gratuit » ou les pièces) dans le
    // buste, centré, un peu sous les épaules, sur un ovale sombre qui s'estompe de tous les côtés.
    constexpr float kPlus = 14.f, kAspect = 400.f / 480.f, kStep = 0.55f;
    const float cs = std::clamp(box.size.y * 0.3f, 10.f, 22.f);  // taille d'une pièce
    const float bh = std::min(box.size.y, (box.size.x - kPlus) / kAspect);
    const float bw = bh * kAspect;
    const float x = box.position.x + std::max(0.f, (box.size.x - kPlus - bw) / 2.f);
    const float top = box.position.y + box.size.y - bh;
    text(t, font, "+", {x + kPlus / 2.f, top + bh * 0.62f - 1.f}, static_cast<unsigned>(std::clamp(bh * 0.25f, 10.f, 20.f)),
         greyed({225, 210, 180}, grey));
    draw_art(t, *tex, {{x + kPlus, top}, {bw, bh}}, false);
    if (grey > 0.f)  // gris sur le buste seul (son fond est transparent)
        draw_art(t, *tex, {{x + kPlus, top}, {bw, bh}}, false, 0.35f, static_cast<std::uint8_t>(235.f * std::min(grey, 1.f)));
    const sf::Vector2f mid{x + kPlus + bw / 2.f, top + bh * 0.74f};  // sous les épaules, au milieu
    if (price == 0) {
        if (bought) return;
        const sf::Font* f = g_text_font ? g_text_font : font;
        if (!f) return;
        sf::Text txt(*f, "gratuit", static_cast<unsigned>(std::clamp(cs * 0.7f, 9.f, 15.f)));
        txt.setFillColor({150, 220, 130});
        const auto lb = txt.getLocalBounds();
        soft_oval(t, mid, {lb.size.x * 0.5f + 12.f, lb.size.y * 0.5f + 9.f}, 200);
        txt.setOrigin({std::round(lb.position.x + lb.size.x / 2.f), std::round(lb.position.y + lb.size.y / 2.f)});  // pixels entiers : net
        txt.setPosition({std::round(mid.x), std::round(mid.y)});
        t.draw(txt);
    } else {
        // pièces en rangée, chacune posée à demi sur la précédente, de gauche à droite
        const float w = cs * (1.f + kStep * static_cast<float>(price - 1));
        const bool shown = !bought || (anim && anim->pending > 0);
        if (shown) soft_oval(t, mid, {w * 0.5f + 10.f, cs * 0.5f + 8.f}, static_cast<std::uint8_t>(200.f * (1.f - 0.6f * grey)));
        price_coins(t, bust_coins_at(box, price, nullptr), cs, bought, anim);
    }
}
// Pouvoir du dieu dans `box` (Poséidon, Arès : déplacement ; Zeus : rotation des créatures).
void power_hint(sf::RenderTarget& t, const sf::Font* font, sf::FloatRect box, const std::string& god, sf::Color player) {
    const sf::Color ink(225, 210, 180);
    constexpr float kArrow = 30.f;
    const bool zeus = god == "zeus";
    const float unit_w = zeus ? 0.72f : 1.f;  // une carte est plus étroite qu'une icône d'unité
    const float s = std::clamp(std::min(box.size.y * 0.8f, (box.size.x - kArrow - 12.f) / (2.f * unit_w)), 8.f, 46.f);
    const float total = 2.f * unit_w * s + kArrow + 8.f;
    const float x = box.position.x + std::max(0.f, (box.size.x - total) / 2.f);
    const float cy = box.position.y + box.size.y / 2.f + s * 0.08f;
    const float a0 = x + unit_w * s + 4.f, a1 = a0 + kArrow;
    if (zeus) {
        // deux cartes (illustration icon_cards si présente) dans un cercle de deux flèches, 1 PO à droite
        const float R = std::clamp(std::min(box.size.y * 0.46f, box.size.x * 0.3f), 8.f, 40.f);
        const sf::Vector2f c{box.position.x + box.size.x * 0.42f, box.position.y + box.size.y / 2.f};
        rotation_arrows(t, c, R, std::max(2.f, R * 0.16f), {225, 200, 140});
        const float ch = R * 1.05f, cw = ch * 0.72f;
        if (art("icon_cards")) icon_fit(t, "icon_cards", c, R * 1.3f);  // recadrée : les cartes seules, dans le cercle
        else {
            rect(t, {{c.x - cw * 0.85f, c.y - ch / 2.f - 1.f}, {cw, ch}}, {70, 54, 86}, {170, 140, 200});
            rect(t, {{c.x - cw * 0.15f, c.y - ch / 2.f + 1.f}, {cw, ch}}, {70, 54, 86}, {170, 140, 200});
        }
        coin(t, {c.x + R + std::clamp(R * 0.55f, 7.f, 16.f) + 2.f, c.y}, std::clamp(R * 1.1f, 12.f, 30.f));
        return;
    } else {
        hint_icon(t, god == "poseidon" ? "fleet" : "troop", {x + s / 2.f, cy}, s, player);
        hint_icon(t, god == "poseidon" ? "fleet" : "troop", {a1 + 4.f + s / 2.f, cy}, s, player);
    }
    const auto* wave = art(god == "poseidon" ? "icon_move_sea" : "icon_move_land");  // mer, ou d'île en île
    if (wave) icon_fit(t, god == "poseidon" ? "icon_move_sea" : "icon_move_land", {(a0 + a1) / 2.f, cy}, s * 1.2f);
    else arrow(t, {a0, cy}, {a1, cy}, ink);
    coin(t, {(a0 + a1) / 2.f + (wave ? s * 0.42f : 0.f), cy - std::min(s * 0.42f, 13.f)}, std::clamp(s * 0.5f, 10.f, 20.f));
}

// Bâtiment du dieu et ses 2 PO dans `box`, aussi grands que possible.
void building_hint(sf::RenderTarget& t, sf::FloatRect box, const std::string& god, sf::Color player) {
    constexpr float kCoin = 0.7f, kGap = 4.f;
    const float coins_w = kCoin * 1.42f;  // 2 pièces qui se chevauchent
    const float s = std::clamp(std::min(box.size.y * 0.9f, (box.size.x - kGap - 8.f) / (1.f + coins_w)), 8.f, 56.f);
    const float total = s + kGap + coins_w * s;
    const float x = box.position.x + std::max(0.f, (box.size.x - total) / 2.f);
    const float cy = box.position.y + box.size.y / 2.f;
    hint_icon(t, building_of(god), {x + s / 2.f, cy}, s, player);
    coin_row(t, {x + s + kGap, cy}, s * kCoin, iraklia::prices::kBuild);
}

// Aides d'un dieu sous ses cases d'offrande. Deux tiers à gauche : les recrues du tour et leur prix
// (Prêtre ou Philosophe : une colonne chacun ; flottes ou troupes : un carré de 4, de gauche à droite
// puis de haut en bas). Tiers droit : le pouvoir en haut, un trait, le bâtiment en bas (Athéna : le
// bâtiment seul).
// Case de la recrue `k` dans les aides `h` d'un dieu (Poséidon, Arès : carré de 4 ; Zeus, Athéna : 2 colonnes).
sf::FloatRect recruit_cell(sf::FloatRect h, const std::string& god, std::size_t k) {
    const float W = h.size.x, H = h.size.y;
    const sf::FloatRect left{h.position, {W * 2.f / 3.f, H}};
    if (god == "poseidon" || god == "ares")
        return {{left.position.x + static_cast<float>(k % 2) * left.size.x / 2.f, left.position.y + static_cast<float>(k / 2) * H / 2.f},
                {left.size.x / 2.f, H / 2.f}};
    return {{left.position.x + static_cast<float>(k) * left.size.x / 2.f, left.position.y}, {left.size.x / 2.f, H}};
}

void draw_god_hints(sf::RenderTarget& t, const GameView& v, int seat, const std::string& god, sf::FloatRect h, const sf::Font* font,
                    const std::vector<RecapCoins>& recap = {}) {
    if (h.size.y < 14.f) return;
    // recrues déjà achetées ce tour (le dieu qui joue) : grisées ; pièces déjà parties d'une recrue en cours de paiement
    const int bought = v.acting_god() == std::optional<std::string>(god) ? v.turn_recruited : 0;
    const auto hidden_of = [&](std::size_t k) -> const RecapCoins* {
        for (const auto& r : recap) if (r.god == god && r.cell == static_cast<int>(k)) return &r;
        return nullptr;
    };
    auto& spots = hover_spots();
    const sf::Color pc = player_color(seat);
    const float W = h.size.x, H = h.size.y;
    const sf::FloatRect left{h.position, {W * 2.f / 3.f, H}};
    const sf::FloatRect right{{h.position.x + W * 2.f / 3.f, h.position.y}, {W / 3.f, H}};

    if (god == "poseidon" || god == "ares") {
        const auto& prices = god == "poseidon" ? iraklia::prices::kFleet : iraklia::prices::kTroop;
        for (std::size_t k = 0; k < prices.size(); ++k)
            recruit_hint(t, font, recruit_cell(h, god, k), god == "poseidon" ? "fleet" : "troop", prices[k], pc,
                         static_cast<int>(k) < bought, hidden_of(k));
        spots.explain(t, left, god == "poseidon"
            ? "Recruter des flottes : la 1re gratuite, puis 1, 2 et 3 PO (4 au plus par tour).\nElles arrivent sur une case de mer voisine d'une de vos îles."
            : "Recruter des troupes : la 1re gratuite, puis 2, 3 et 4 PO (4 au plus par tour).\nElles arrivent sur une de vos îles.");
    } else {
        const bool zeus = god == "zeus";
        const auto& prices = zeus ? iraklia::prices::kPriest : iraklia::prices::kPhilosopher;
        for (std::size_t k = 0; k < prices.size(); ++k)
            bust_hint(t, font, recruit_cell(h, god, k), zeus ? "bust_priest" : "bust_philosopher",
                      zeus ? "priest" : "philosopher", prices[k], pc, static_cast<int>(k) < bought, hidden_of(k));
        spots.explain(t, left, zeus
            ? "Recruter des Prêtres : le 1er gratuit, le 2e pour 4 PO.\nChaque Prêtre réduit de 1 PO vos offrandes (jamais moins de 1 PO)."
            : "Recruter des Philosophes : le 1er gratuit, le 2e pour 4 PO.\nAu 4e Philosophe, les 4 deviennent une Métropole, posée sur une de vos îles.");
    }

    if (god == "athena") {
        building_hint(t, right, god, pc);
        spots.explain(t, right, building_help(god));
        return;
    }
    const sf::FloatRect top{right.position, {right.size.x, H / 2.f - 2.f}};
    const sf::FloatRect bottom{{right.position.x, right.position.y + H / 2.f + 2.f}, {right.size.x, H / 2.f - 2.f}};
    power_hint(t, font, top, god, pc);
    const sf::Color gc = god_color(god);
    fade_rule(t, right.position.x + 4.f, right.position.x + right.size.x - 4.f, right.position.y + H / 2.f,
              {static_cast<std::uint8_t>(gc.r * 0.6f), static_cast<std::uint8_t>(gc.g * 0.6f), static_cast<std::uint8_t>(gc.b * 0.6f)});
    building_hint(t, bottom, god, pc);
    spots.explain(t, top, god == "poseidon" ? "Déplacer des flottes : 1 PO par déplacement, jusqu'à 3 cases.\nUne flotte qui entre sur une case adverse engage un combat naval."
                          : god == "ares"   ? "Déplacer des troupes : 1 PO par déplacement, d'une de vos îles vers une île\nreliée par une chaîne de vos flottes. Une île adverse engage un combat."
                                            : "1 PO : défausser une créature de la piste et la remplacer par la pioche.");
    spots.explain(t, bottom, building_help(god));
}

std::optional<TrackHit> track_hit(const GameView& view, sf::FloatRect area, sf::Vector2f p) {
    const Geo g = geometry(area);
    {  // Apollon : seule la première case libre est cliquable
        const int next = static_cast<int>(view.apollo_order.size());
        if (next < apollo_slots(view)) {
            const auto c = apollo_center(g, view, next);
            const float r = apollo_radius(g) * 1.15f;
            if ((p.x - c.x) * (p.x - c.x) + (p.y - c.y) * (p.y - c.y) <= r * r) return TrackHit{"apollo", 0, false};
        }
    }
    const auto rows = row_gods(view);
    for (int i = 0; i < 4; ++i) {
        if (!god_in_play(view, rows[static_cast<std::size_t>(i)])) continue;
        for (int col = 1; col <= kTrackLevels + 1; ++col) {
            const auto c = cell_center(g, i, col);
            if (std::abs(p.x - c.x) <= g.cell_w / 2.f && std::abs(p.y - c.y) <= g.cell_r + 4.f)
                return col == kTrackLevels + 1 ? TrackHit{rows[static_cast<std::size_t>(i)], 0, true}
                                               : TrackHit{rows[static_cast<std::size_t>(i)], col, false};
        }
    }
    return std::nullopt;
}

std::vector<sf::Vector2f> recruit_coin_centers(const GameView& view, sf::FloatRect area, const std::string& god, int cell, float* size) {
    const Geo g = geometry(area);
    const auto rows = row_gods(view);
    const bool fleets = god == "poseidon" || god == "ares";
    std::vector<int> prices;
    const auto take = [&](const auto& a) { prices.assign(a.begin(), a.end()); };
    if (god == "poseidon") take(iraklia::prices::kFleet);
    else if (god == "ares") take(iraklia::prices::kTroop);
    else if (god == "zeus") take(iraklia::prices::kPriest);
    else take(iraklia::prices::kPhilosopher);
    if (cell < 0 || static_cast<std::size_t>(cell) >= prices.size()) return {};
    for (std::size_t i = 0; i < rows.size() && i < 4; ++i) {
        if (rows[i] != god) continue;
        // comme draw_track : la ligne, puis ses aides sous les cases d'offrande
        const float cy = g.rows_y + (static_cast<float>(i) + 0.5f) * g.row_h;
        const float row_y = cy - g.row_h / 2.f + 2.f;
        const sf::FloatRect h{{g.cell_x0, row_y + g.hint_dy - 2.f}, {g.cell_w * (kTrackLevels + 1), g.hint_h}};
        const sf::FloatRect box = recruit_cell(h, god, static_cast<std::size_t>(cell));
        const int price = prices[static_cast<std::size_t>(cell)];
        if (fleets || !art(god == "zeus" ? "bust_priest" : "bust_philosopher")) return recruit_coins_at(box, price, size);
        return bust_coins_at(box, price, size);
    }
    return {};
}

void draw_track(sf::RenderTarget& t, const GameView& v, int seat, sf::FloatRect area,
                const sf::Font* font, bool can_bid, std::optional<TrackHit> hover,
                const std::optional<std::string>& plus10_god,
                const std::optional<CreatureHit>& creature_hover,
                std::optional<int> income, int plus_tens, float shuffle, std::optional<int> gold_shown,
                const std::vector<RecapCoins>& recap)
{
    const Geo g = geometry(area);
    const sf::Color wood(44, 32, 26), wood2(62, 46, 36), gold(222, 180, 64);
    rect(t, area, wood, {90, 66, 44});
    const int temple_left = temple_discounts_left(v, seat);
    // --- Créatures : 3 cartes (4/3/2 PO), pioche et défausse ---------------------------------------
    for (int i = 0; i < 3; ++i) {
        const auto r = card_rect(g, area, i);
        const bool hot = creature_hover && creature_hover->kind == CreatureHit::Kind::Slot && creature_hover->slot == i;
        const bool have = static_cast<std::size_t>(i) < v.creature_track.size() && v.creature_track[static_cast<std::size_t>(i)];
        rect(t, r, have ? sf::Color(70, 54, 86) : sf::Color(36, 28, 24), hot ? sf::Color::White : sf::Color(110, 86, 130));
        const int price = i == 0 ? 4 : i == 1 ? 3 : 2;
        const auto draw_price = [&] {  // prix : pièce avec le chiffre dessus (disque doré si l'icône manque)
            if (const auto* coin = art("icon_coin")) {  // pile de pièces, une par PO : de haut en bas, chacune démarre à mi-hauteur de la précédente, la plus basse dessus
                constexpr float kCoin = 32.f;
                for (int k = 0; k < price; ++k) {
                    const sf::Vector2f cc{r.position.x + 3.f + kCoin / 2.f, r.position.y + 3.f + static_cast<float>(k) * kCoin / 2.f + kCoin / 2.f};
                    for (int ring = 4; ring >= 1; --ring)  // léger assombrissement autour de la pièce : halo doux en anneaux translucides
                        disc(t, cc + sf::Vector2f{0.f, 1.5f}, kCoin / 2.f + static_cast<float>(ring) * 2.2f, sf::Color(8, 5, 12, 34), sf::Color::Transparent, 0.f);
                    draw_art(t, *coin, {{cc.x - kCoin / 2.f, cc.y - kCoin / 2.f}, {kCoin, kCoin}}, false);
                    if (k >= price - std::min(temple_left, price - 1))  // pièces payées par nos Temples : les plus basses
                        disc(t, cc, kCoin / 2.f - 1.f, sf::Color(kPurple.r, kPurple.g, kPurple.b, 140), sf::Color(215, 170, 255), 1.5f);
                }
                hover_spots().explain(t, {{r.position.x + 3.f, r.position.y + 3.f}, {kCoin, kCoin * (1.f + 0.5f * static_cast<float>(price - 1))}},
                                      "Prix : " + std::to_string(price) + " PO" + (temple_left > 0 ? ", " + std::to_string(std::max(1, price - temple_left)) + " PO avec vos Temples.\n" + kTempleHelp : ".\n" + std::string(kTempleHelp)));
            } else {
                disc(t, {r.position.x + 16.f, r.position.y + 16.f}, 12.f, gold, {150, 110, 30}, 1.5f);
                text(t, font, std::to_string(price), {r.position.x + 16.f, r.position.y + 15.f}, 13, {30, 20, 10});
            }
        };
        if (!have) { draw_price(); text(t, font, "vide", {r.position.x + r.size.x / 2.f, r.position.y + r.size.y / 2.f}, 12, {110, 100, 90}); continue; }
        const auto& id = *v.creature_track[static_cast<std::size_t>(i)];
        const auto* info = creature_info(id);
        if (const auto* tex = art(id)) {
            draw_art(t, *tex, {{r.position.x + 2.f, r.position.y + 2.f}, {r.size.x - 4.f, r.size.y - 4.f}}, false);
            rect(t, {{r.position.x + 2.f, r.position.y + r.size.y - 38.f}, {r.size.x - 4.f, 36.f}}, sf::Color(20, 14, 26, 205), sf::Color::Transparent);
            text(t, font, creature_name(id), {r.position.x + r.size.x / 2.f, r.position.y + r.size.y - 27.f}, 14, sf::Color::White, false, true);
            text(t, font, info && info->figurine ? "figurine" : "effet immédiat", {r.position.x + r.size.x / 2.f, r.position.y + r.size.y - 11.f}, 11,
                 info && info->figurine ? sf::Color(220, 170, 255) : sf::Color(200, 200, 180));
            draw_price();
            continue;
        }
        text(t, font, creature_name(id), {r.position.x + r.size.x / 2.f, r.position.y + 48.f}, 14, sf::Color::White, false, true);
        text(t, font, info && info->figurine ? "figurine" : "effet immédiat", {r.position.x + r.size.x / 2.f, r.position.y + 70.f}, 11,
             info && info->figurine ? sf::Color(220, 170, 255) : sf::Color(190, 190, 170));
    }
    // Pioche (dos des cartes) et défausse (la dernière carte défaussée, face visible), en piles décalées.
    for (const auto& [rc, label, n, kind] : {std::tuple{draw_pile_rect(g), "Pioche", v.creature_draw, CreatureHit::Kind::Draw},
                                              std::tuple{discard_pile_rect(g), "Défausse", static_cast<int>(v.creature_discard.size()), CreatureHit::Kind::Discard}}) {
        const bool hot = creature_hover && creature_hover->kind == kind;
        const bool draw_pile = kind == CreatureHit::Kind::Draw;
        if (n == 0) {
            rect(t, rc, sf::Color(36, 28, 24), sf::Color(90, 72, 100));
            text(t, font, label, {rc.position.x + rc.size.x / 2.f, rc.position.y + 14.f}, 12, {170, 160, 180}, false, true);
            text(t, font, "vide", {rc.position.x + rc.size.x / 2.f, rc.position.y + 31.f}, 11, {110, 100, 90});
            continue;
        }
        const sf::FloatRect top = pile(t, rc, n);
        if (draw_pile) card_back(t, top);
        else card_face(t, v.creature_discard.back(), top, font);
        if (hot && !draw_pile) rect(t, top, sf::Color::Transparent, sf::Color::White);
        // libellé et nombre : pastille sombre en haut, lisible sur l'illustration
        rect(t, {{top.position.x + 3.f, top.position.y + 3.f}, {top.size.x - 6.f, 17.f}}, sf::Color(14, 10, 18, 200));
        text(t, font, std::string(label) + "  ", {top.position.x + 5.f, top.position.y + 11.f}, 10, {225, 215, 235}, true, true);
        text(t, font, std::to_string(n), {top.position.x + top.size.x - (n < 10 ? 11.f : 14.f), top.position.y + 11.f}, 12);
        hover_spots().explain(t, rc, draw_pile
            ? std::to_string(n) + " carte(s) dans la pioche. Quand une case de la piste se vide, elle se remplit depuis la pioche."
            : std::to_string(n) + " carte(s) dans la défausse, la dernière face visible.\nClic : voir toute la défausse.");
    }
    // Remélange : des dos de cartes volent de la défausse à la pioche.
    if (shuffle >= 0.f && shuffle <= 1.f) {
        const auto from = discard_pile_rect(g), to = draw_pile_rect(g);
        constexpr int kCards = 6;
        for (int k = 0; k < kCards; ++k) {
            const float u = std::clamp((shuffle - static_cast<float>(k) * 0.07f) / 0.58f, 0.f, 1.f);
            if (u <= 0.f || u >= 1.f) continue;
            const float e = u * u * (3.f - 2.f * u);
            const float lift = std::sin(e * 3.14159f) * (22.f + 4.f * static_cast<float>(k));
            const float side = (k % 2 ? 1.f : -1.f) * std::sin(e * 3.14159f) * 10.f;  // cartes qui s'écartent, comme un mélange à l'américaine
            const sf::Vector2f p = from.position + (to.position - from.position) * e + sf::Vector2f{side - lift * 0.3f, -lift * 0.2f};
            card_back(t, {p, {from.size.x - 8.f, from.size.y - 8.f}});
        }
    }

    const std::string acting = v.acting_god().value_or("");  // dieu en train de jouer (phase d'actions)

    // --- Apollon (gratuit) et ordre du tour --------------------------------------------------
    const bool apollo_hover = hover && hover->god == "apollo";
    // Dieu qui joue : sa bordure passe de 1 à 2 px, à sa couleur saturée (au lieu du brun).
    if (acting == "apollo") rect(t, g.apollo, god_back("apollo", wood2), vivid_god_color("apollo"), 2.f);
    else rect(t, g.apollo, god_back("apollo", wood2), apollo_hover && can_bid ? sf::Color::White : sf::Color(80, 60, 42));
    {
        const sf::FloatRect ar(g.apollo.position, {g.art_w, g.apollo.size.y});  // collé au bord : le contour de rect() est dessiné à l'extérieur
        if (const auto* tex = art("apollo")) draw_fade_art(t, *tex, ar, 1.f);
        draw_fade_band(t, {{ar.position.x, ar.position.y + ar.size.y - 38.f}, {ar.size.x, 38.f}}, 170);
        text_right(t, font, "Apollon", {ar.position.x + ar.size.x - 6.f, ar.position.y + ar.size.y - 26.f}, 14, gold, true);
        text_right(t, font, "gratuit", {ar.position.x + ar.size.x - 6.f, ar.position.y + ar.size.y - 10.f}, 11, {200, 180, 150});
        hover_spots().explain(t, ar, "Apollon : gratuit, plusieurs joueurs peuvent le choisir.\nRevenu : 1 PO, ou 4 PO si vous n'avez qu'une île.\nLe premier sur Apollon pose la corne d'abondance sur une de ses îles :\n+1 prospérité pour le reste de la partie.");
    }
    // Cases d'Apollon : l'ordre compte, seul le premier gagne la corne d'abondance.
    const int slots = apollo_slots(v);
    const float apollo_r = apollo_radius(g);
    const int next_slot = static_cast<int>(v.apollo_order.size());  // première case libre : la seule cliquable
    for (int i = 0; i < slots; ++i) {
        const sf::Vector2f c = apollo_center(g, v, i);
        const bool filled = i < next_slot, open_slot = i == next_slot;
        const bool hot = open_slot && can_bid && apollo_hover;
        // Pas de numéro : les joueurs se reconnaissent à leur couleur, comme leurs mises sur les dieux.
        disc(t, c, apollo_r, open_slot ? sf::Color(26, 20, 18, 190) : sf::Color(30, 26, 24, 150),
             hot ? sf::Color::White : open_slot ? gold : sf::Color(70, 58, 46), hot ? 3.f : 2.f);
        if (filled) {
            const int pl = v.apollo_order[static_cast<std::size_t>(i)];
            column_pawn(t, c, apollo_pawn_radius(g), player_color(pl), sf::Color::White, 2.f);  // le pion « soleil » des mises
            hover_spots().player_disc(t, c, apollo_r, pl);
        }
    }
    {  // corne d'abondance à gauche de la case 1, séparateurs, et « + » le revenu (1 pièce, 4 pour une seule île)
        const ApolloLayout l = apollo_layout(g);
        const char* horn_id = prosperity_ingots() && art("icon_ingot") ? "icon_ingot" : "icon_horn";  // réglage du menu F1
        const char* horn_help = "Corne d'abondance : le premier sur Apollon la pose sur une de ses îles\n(+1 prospérité, donc +1 PO de revenu à chaque cycle).";
        if (art(horn_id)) icon_fit(t, horn_id, {l.horn_x, l.cy}, l.horn_size);
        else {  // même hexagone doré que sur le plateau
            sf::CircleShape horn(l.horn_size * 0.3f, 6);
            horn.setOrigin({l.horn_size * 0.3f, l.horn_size * 0.3f});
            horn.setPosition({l.horn_x, l.cy});
            horn.setFillColor(gold);
            horn.setOutlineColor({150, 110, 30});
            horn.setOutlineThickness(1.5f);
            t.draw(horn);
        }
        hover_spots().explain(t, {{l.horn_x - l.horn_size / 2.f, l.cy - l.horn_size / 2.f}, {l.horn_size, l.horn_size}}, horn_help);
        apollo_separator(t, l.sep1, g.apollo.position.y, g.apollo.size.y);
        apollo_separator(t, l.sep2, g.apollo.position.y, g.apollo.size.y);
        // revenu : 4 PO si le joueur n'a qu'une île, sinon 1 PO
        const int my_islands = static_cast<int>(std::count_if(v.island_owner.begin(), v.island_owner.end(),
                                                               [&](const auto& io) { return io.second == seat; }));
        const int income = my_islands == 1 ? 4 : 1;
        text(t, font, "+", {l.plus_x, l.cy - 1.f}, recruit_plus_size(g), {225, 210, 180});
        for (int k = 0; k < income; ++k)
            coin(t, {l.coin_x0 + static_cast<float>(k) * l.coin_size * kApolloCoinStep, l.cy}, l.coin_size);
        const float coins_w = l.coin_size * (1.f + kApolloCoinStep * static_cast<float>(income - 1));
        hover_spots().explain(t, {{l.plus_x - 8.f, l.cy - l.coin_size / 2.f}, {l.coin_x0 - l.plus_x + 8.f + coins_w, l.coin_size}},
                              "Revenu d'Apollon : 1 PO, ou 4 PO si vous n'avez qu'une île.");
    }
    // Ordre du tour : colonne de pastilles à gauche des cartes, de haut en bas.
    const auto bidder = v.bidder(), actor = v.actor();
    const float margin = 14.f;  // les pastilles s'étalent sur toute la hauteur des cartes, première en haut, dernière en bas
    const float step = v.turn_order.size() > 1 ? (g.card_h - 2.f * margin) / static_cast<float>(v.turn_order.size() - 1) : 0.f;
    for (std::size_t i = 0; i < v.turn_order.size(); ++i) {
        const int pl = v.turn_order[i];
        const bool now = (bidder && *bidder == pl) || (!bidder && actor && *actor == pl);
        const sf::Vector2f c{g.order_x, g.cards_y + margin + static_cast<float>(i) * step};
        disc(t, c, 13.f, player_color(pl), sf::Color(30, 30, 30), 1.5f);
        if (now) thinking_arc(t, c, 13.f, 3.f);
        hover_spots().player_disc(t, c, 13.f, pl, "ordre");
        text(t, font, std::to_string(pl), c, 14);
    }

    // --- Une ligne par dieu : portrait, cases 1..10, case « +10 » --------------------------------
    const float cell_r = g.cell_r;
    const auto draw_rows = row_gods(v);
    const auto me_info = v.player(seat);
    const int my_priests = me_info ? me_info->priests : 0;
    const sf::View base_view = t.getView();
    for (int i = 0; i < 4; ++i) {
        const std::string god = draw_rows[static_cast<std::size_t>(i)];
        // Échange de place (nouveau cycle) : la ligne glisse de son ancienne place à la nouvelle, en léger arc
        // (à gauche si elle monte, à droite si elle descend), en accélérant puis en ralentissant.
        const sf::Vector2f shift = row_shift(god, i, g.row_h);
        struct ViewBack {  // la vue de la piste revient après la ligne, même par un continue
            sf::RenderTarget& t;
            const sf::View& v;
            ~ViewBack() { t.setView(v); }
        } view_back{t, base_view};
        if (shift != sf::Vector2f{}) {
            sf::View moved = base_view;
            moved.move(-shift);
            t.setView(moved);
        }
        const bool in_play = god_in_play(v, god);
        const float cy = g.rows_y + (static_cast<float>(i) + 0.5f) * g.row_h;
        const bool is_acting = acting == god;
        const sf::FloatRect row({area.position.x + 8.f, cy - g.row_h / 2.f + 2.f}, {area.size.x - 16.f, g.row_h - 4.f});
        const bool selected = can_bid && hover && hover->god == god && in_play;  // dieu visé : même liseré fin, en blanc
        // Dieu qui joue : sa bordure passe de 1 à 2 px, à sa couleur saturée (au lieu du brun).
        if (is_acting) rect(t, row, god_back(god, sf::Color(52, 38, 30)), vivid_god_color(god), 2.f);
        else rect(t, row, god_back(god, sf::Color(52, 38, 30)), selected ? sf::Color::White : sf::Color(80, 60, 42));
        // Portrait pleine hauteur à gauche (fondu court sur son bord droit), nom aligné à droite de cette zone ;
        // les cases commencent après, sans rien recouvrir.
        // collé au bord de la case : le contour de rect() est dessiné à l'extérieur, un retrait laisserait une bande vide
        const sf::FloatRect art_r(row.position, {g.art_w, row.size.y});
        if (const auto* tex = art(god)) {
            const auto ts = tex->getSize();
            const float w = art_r.size.y * static_cast<float>(ts.x) / static_cast<float>(ts.y);
            draw_fade_art(t, *tex, {art_r.position, {w, art_r.size.y}}, in_play ? 1.f : 0.35f);
        } else {
            disc(t, {art_r.position.x + art_r.size.x / 2.f, cy}, 22.f, in_play ? god_color(god) : sf::Color(70, 70, 70), gold, 2.5f);
        }
        draw_fade_band(t, {{art_r.position.x, art_r.position.y + art_r.size.y - 26.f}, {art_r.size.x, 26.f}}, 170);
        text_right(t, font, god_name(god), {art_r.position.x + art_r.size.x - 6.f, art_r.position.y + art_r.size.y - 12.f}, 14,
                   in_play ? sf::Color(240, 232, 214) : sf::Color(130, 130, 130), true);
        draw_god_hints(t, v, seat, god, {{g.cell_x0, row.position.y + g.hint_dy - 2.f}, {g.cell_w * (kTrackLevels + 1), g.hint_h}}, font, recap);
        // À 3 joueurs, un cycle pair : les deux dieux grisés viennent de jouer, les quatre seront tirés au sort au
        // cycle suivant (arrange_gods, core/src/cycle.cpp). Sur la bande des cases : les flèches du remélange.
        if (!in_play && v.players.size() == 3 && v.cycle % 2 == 0) {
            const float y = cell_center(g, i, 1).y;
            const float x0 = g.cell_x0, w = g.cell_w * (kTrackLevels + 1);
            const sf::Color ink(205, 185, 140);
            const float R = std::max(6.f, cell_r * 0.85f);
            rotation_arrows(t, {x0 + w * 0.28f, y}, R, std::max(1.5f, R * 0.2f), ink);
            text(t, font, "Remélange au prochain cycle", {x0 + w * 0.28f + R + 10.f, y}, 13, ink, true);
            hover_spots().explain(t, {{x0, y - cell_r}, {w, 2.f * cell_r}},
                                  "À 3 joueurs, les dieux sont tirés au sort tous les deux cycles : les deux grisés jouent\n"
                                  "le cycle suivant, puis les quatre sont remélangés.");
        }
        if (!in_play) continue;
        const auto bid = v.bids.find(god);
        const bool armed = plus10_god && *plus10_god == god;
        for (int col = 1; col <= kTrackLevels + 1; ++col) {
            const auto c = cell_center(g, i, col);
            const bool is_plus = col == kTrackLevels + 1;
            const int amount = is_plus ? 0 : bid_amount(col, armed ? plus_tens : 0);
            const bool usable = can_bid && !is_plus && !bid_refusal(v, seat, god, amount);
            const bool plus_ok = is_plus && can_bid && plus10_available(v, seat, god, armed ? plus_tens + 1 : 1);
            const bool hot = hover && hover->god == god && hover->plus10 == is_plus && (is_plus || hover->amount == col) && (is_plus ? plus_ok : usable);
            const sf::Color ring = (hot || (is_plus && armed)) ? sf::Color::White : sf::Color(105, 82, 58);
            if (is_plus) {
                rect(t, {{c.x - cell_r - 1.f, c.y - cell_r - 1.f}, {2 * cell_r + 2.f, 2 * cell_r + 2.f}},
                     armed ? sf::Color(120, 90, 30) : plus_ok ? sf::Color(40, 30, 22) : sf::Color(30, 25, 22),
                     plus_ok || armed ? ring : sf::Color(70, 56, 42));
                text(t, font, "+" + std::to_string(armed ? 10 * plus_tens : 10), c, 10, plus_ok || armed ? gold : sf::Color(90, 76, 60));
                continue;
            }
            // Ce que la mise coûterait vraiment (Prêtres déduits, partagés avec notre autre mise à 2 joueurs) ; violet :
            // les Prêtres la couvrent (il ne reste que la 1 PO minimale).
            const int cost = offering_cost(v, seat, god, amount);
            const bool by_priests = my_priests > 0 && cost < amount && cost <= 1;
            // Le chiffre de la case : ce que la mise nous coûte, Prêtres déduits (jamais moins de 1 PO) ; caché sous un pion.
            const bool covered = bid != v.bids.end() && col == std::clamp(bid->second.amount - 10 * bid_tens(bid->second.amount), 1, 10);
            bid_cell(t, font, c, cell_r, covered ? 0 : std::max(0, cost), usable, by_priests, ring, hot);
        }
        // Le joueur délogé doit rejouer : son pion reste à sa place (fantôme) pour montrer le dieu
        // qu'il ne peut pas reprendre et la mise à battre pour y revenir.
        if (v.displaced && v.displaced->second == god) {
            const int amount = v.displaced_amount;
            const auto c = cell_center(g, i, std::clamp(amount - 10 * bid_tens(amount), 1, kTrackLevels));
            const float r = cell_r * 1.3f;
            auto ghost = player_color(v.displaced->first);
            ghost.a = 110;
            column_pawn(t, c, r, ghost, player_color(v.displaced->first), 2.5f);
            hover_spots().player_disc(t, c, r, v.displaced->first);
            text(t, font, std::to_string(amount), c, amount < 10 ? 15 : 12, {255, 255, 255, 190});
            if (amount > 10) {
                const auto pc = cell_center(g, i, kTrackLevels + 1);
                rect(t, {{pc.x - r * 0.8f, pc.y - r * 0.8f}, {r * 1.6f, r * 1.6f}}, ghost, player_color(v.displaced->first));
            }
        }
        // Jetons posés : le pion d'offrande sur sa case, le marqueur territoire sur « +10 » au-delà de 10.
        if (bid != v.bids.end()) {
            const int amount = bid->second.amount;
            const int col = amount - 10 * bid_tens(amount);
            const auto c = cell_center(g, i, std::clamp(col, 1, kTrackLevels));
            const float r = cell_r * 1.3f;
            column_pawn(t, c, r, player_color(bid->second.player), sf::Color::White, 2.f);
            hover_spots().player_disc(t, c, r, bid->second.player);
            text(t, font, std::to_string(amount), c, amount < 10 ? 15 : 12);
            if (amount > 10) {
                const auto pc = cell_center(g, i, kTrackLevels + 1);
                rect(t, {{pc.x - r * 0.8f, pc.y - r * 0.8f}, {r * 1.6f, r * 1.6f}}, player_color(bid->second.player), sf::Color::White);
                text(t, font, "+" + std::to_string(10 * bid_tens(amount)), pc, 11);
            }
        }
    }
    if (can_bid && plus10_god)
        text(t, font, "Case +10 armée : cliquez la case numérotée (mise = " + std::to_string(10 * plus_tens) + " + n), ou +10 encore.",
             {area.position.x + 14.f, g.apollo.position.y + g.apollo.size.y + 16.f}, 12, {255, 230, 120}, true);
    else if (can_bid)
        text(t, font, v.rules.bid_cap == 20 ? "Cliquez une case pour miser ; '+10' puis une case pour miser jusqu'à 20."
                                         : "Cliquez une case pour miser ; '+10' (une fois par dizaine) puis une case pour miser plus.",
             {area.position.x + 14.f, g.apollo.position.y + g.apollo.size.y + 16.f}, 11, {190, 170, 130}, true);

    // --- Prêtres et philosophes des autres joueurs : une ligne au-dessus de la réserve --------------
    {
        std::vector<const PlayerInfo*> others;
        for (const auto& pl : v.players) if (pl.id != seat) others.push_back(&pl);
        if (!others.empty()) {
            const float y0 = g.reserve_y - 30.f, h = 26.f;
            const float w = area.size.x - 16.f, slot = w / static_cast<float>(others.size());
            rect(t, {{area.position.x + 8.f, y0}, {w, h}}, {34, 30, 28}, {70, 62, 52});
            for (std::size_t k = 0; k < others.size(); ++k) {
                const float x = area.position.x + 8.f + static_cast<float>(k) * slot + 10.f, cy = y0 + h / 2.f;
                disc(t, {x + 7.f, cy}, 8.f, player_color(others[k]->id), sf::Color(20, 20, 20), 1.5f);
                hover_spots().player_disc(t, {x + 7.f, cy}, 9.f, others[k]->id);
                float cx = x + 22.f;
                for (const bool priest : {true, false}) {
                    if (const auto* bust = art(priest ? "icon_priest" : "icon_philosopher")) {
                        sf::CircleShape face(9.f);
                        face.setOrigin({9.f, 9.f});
                        face.setPosition({cx + 9.f, cy});
                        face.setTexture(bust);
                        t.draw(face);
                    }
                    text(t, font, std::to_string(priest ? others[k]->priests : others[k]->philosophers), {cx + 29.f, cy}, 13,
                         priest ? sf::Color(190, 150, 235) : sf::Color(235, 235, 235));
                    hover_spots().explain(t, {{cx, cy - 10.f}, {36.f, 20.f}}, priest ? kPriestHelp : kPhilosopherHelp);
                    cx += 44.f;
                }
            }
        }
    }

    // --- Réserve du joueur --------------------------------------------------------------------
    const float ry = g.reserve_y;
    const auto me = v.player(seat);
    {   // fond à la couleur du joueur, assombrie
        const sf::Color pc = player_color(seat);
        rect(t, {{area.position.x + 8.f, ry}, {area.size.x - 16.f, 52.f}},
             {static_cast<std::uint8_t>(pc.r * 0.28f), static_cast<std::uint8_t>(pc.g * 0.28f), static_cast<std::uint8_t>(pc.b * 0.28f)}, pc);
    }
    const Reserve res = reserve_of(v, seat);
    struct Item { std::string name; std::string value; sf::Color color; };
    int temples_owned = 0;
    const int temples_left = temple_discounts_left(v, seat, &temples_owned);
    const std::array<Item, 6> items = {{
        {"PO", me && me->gold ? std::to_string(gold_shown ? *gold_shown : *me->gold) : "?", gold},
        {"Flottes", std::to_string(res.fleets) + "/" + std::to_string(kMaxFleets), player_color(seat)},
        {"Troupes", std::to_string(res.troops) + "/" + std::to_string(kMaxTroops), player_color(seat)},
        {"Prêtres", me ? std::to_string(me->priests) : "?", {170, 120, 220}},
        {"Philos.", me ? std::to_string(me->philosophers) : "?", {235, 235, 235}},
        {"Temples", std::to_string(temples_left) + "/" + std::to_string(temples_owned), {200, 160, 240}},
    }};
    const float slot_w = (area.size.x - 16.f) / static_cast<float>(items.size());
    const float s = std::clamp(slot_w / 118.f, 0.6f, 1.f);  // icônes plus petites quand la bande est étroite
    for (std::size_t i = 0; i < items.size(); ++i) {
        const float x0 = area.position.x + 8.f + static_cast<float>(i) * slot_w;
        const float cy = ry + 26.f;
        const float cx = x0 + 2.f + 22.f * s;
        const auto& it = items[i];
        if (i == 0) {                                                                // pièce
            if (const auto* coin = art("icon_coin")) draw_art(t, *coin, {{cx - 22.f * s, cy - 22.f * s}, {44.f * s, 44.f * s}}, false);  // même rond que les autres
            else disc(t, {cx, cy}, 20.f * s, it.color, {150, 110, 30});
        }
        else if (i == 1) {                                                           // flotte : trirème dans un rond de la couleur du joueur
            disc(t, {cx, cy}, 22.f * s, emblem_back(it.color), it.color, 3.f);
            const auto* hull = art("icon_ship_body");
            if (hull) {  // trirème : voile à la couleur du joueur
                sf::RectangleShape sp({40.f * s, 40.f * s});
                sp.setOrigin({20.f * s, 20.f * s});
                sp.setPosition({cx, cy});
                sp.setTexture(hull);
                t.draw(sp);
                if (const auto* sail = art("icon_ship_sail")) { sp.setTexture(sail); sp.setFillColor(it.color); t.draw(sp); }
            } else {
                sf::ConvexShape sh(3);
                sh.setPoint(0, {cx, cy - 22.f}); sh.setPoint(1, {cx + 22.f, cy + 18.f}); sh.setPoint(2, {cx - 22.f * s, cy + 18.f});
                sh.setFillColor(it.color); sh.setOutlineColor(sf::Color::White); sh.setOutlineThickness(1.f);
                t.draw(sh);
            }
        } else if (i == 2) {                                                         // troupe : casque dans un rond de la couleur du joueur
            disc(t, {cx, cy}, 22.f * s, emblem_back(it.color), it.color, 3.f);
            sf::RectangleShape h({40.f * s, 40.f * s});
            h.setOrigin({20.f * s, 20.f * s});
            h.setPosition({cx, cy});
            if (const auto* body = art("icon_soldier_body")) { h.setTexture(body); t.draw(h); }
            if (const auto* crest = art("icon_soldier_crest")) { h.setTexture(crest); h.setFillColor(it.color); t.draw(h); }
        }
        else if (i == 5) {                                                           // Temples : réductions qui restent ce cycle
            disc(t, {cx, cy}, 22.f * s, {30, 26, 24}, it.color, 2.f);
            hint_icon(t, "building_temple", {cx, cy}, 34.f * s, it.color);
        }
        else {                                                                       // prêtre / philosophe : buste dans un médaillon
            const auto* bust = art(i == 3 ? "icon_priest" : "icon_philosopher");
            disc(t, {cx, cy}, 22.f * s, {30, 26, 24}, it.color, 2.f);
            if (bust) {
                sf::CircleShape face(20.f * s);
                face.setOrigin({20.f * s, 20.f * s});
                face.setPosition({cx, cy});
                face.setTexture(bust);
                t.draw(face);
            }
        }
        text(t, font, it.value, {x0 + 8.f + 44.f * s, cy - 8.f}, s < 0.9f ? 14 : 16, sf::Color::White, true);
        // revenu du prochain cycle : « +x » en vert sur la 2e ligne, à côté de « PO » (la valeur peut être longue)
        const std::string label = i == 0 && income && me && me->gold ? it.name + "  " : it.name;
        text(t, font, label, {x0 + 8.f + 44.f * s, cy + 12.f}, 10, {200, 210, 180}, true);
        if (label != it.name)
            text(t, font, "+" + std::to_string(*income), {x0 + 8.f + 44.f * s + 18.f, cy + 11.f}, 12, {150, 220, 130}, true);
        const sf::FloatRect zone{{x0, ry}, {slot_w, 52.f}};
        if (i == 0) hover_spots().explain(t, zone, "Pièces d'or (PO). Le vert : revenu attendu au prochain cycle\n(prospérité de vos îles et de vos flottes sur les cornes).");
        else if (i == 1) hover_spots().explain(t, zone, "Flottes en réserve / 8. Poséidon en recrute et les déplace.");
        else if (i == 2) hover_spots().explain(t, zone, "Troupes en réserve / 8. Arès en recrute et les déplace.");
        else if (i == 3) hover_spots().explain(t, zone, kPriestHelp);
        else if (i == 4) hover_spots().explain(t, zone, kPhilosopherHelp);
        else hover_spots().explain(t, zone, "Réductions de Temple qui vous restent ce cycle / vos Temples (Métropoles comprises).\n" + std::string(kTempleHelp));
    }
}

sf::Vector2f reserve_coin_center(sf::FloatRect area) {  // mêmes calculs que la réserve de draw_track (case 0 sur 6)
    const Geo g = geometry(area);
    const float slot_w = (area.size.x - 16.f) / 6.f;
    const float s = std::clamp(slot_w / 118.f, 0.6f, 1.f);
    return {area.position.x + 8.f + 2.f + 22.f * s, g.reserve_y + 26.f};
}

std::vector<sf::FloatRect> gallery_layout(sf::Vector2f window, std::size_t count) {
    std::vector<sf::FloatRect> out;
    if (count == 0) return out;
    constexpr float kGap = 16.f, kTop = 90.f, kMargin = 40.f;
    // Les cartes les plus grandes qui tiennent : on réduit jusqu'à ce que toutes les lignes entrent.
    float h = std::min(260.f, window.y * 0.34f);
    std::size_t cols = 1, rows = count;
    for (; h > 60.f; h *= 0.92f) {
        const float w = h * 0.72f;
        cols = std::max<std::size_t>(1, static_cast<std::size_t>((window.x - 2 * kMargin + kGap) / (w + kGap)));
        rows = (count + cols - 1) / cols;
        if (kTop + static_cast<float>(rows) * (h + kGap) <= window.y - kMargin) break;
    }
    const float w = h * 0.72f;
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t row = i / cols, col = i % cols;
        const std::size_t in_row = std::min(cols, count - row * cols);  // dernière ligne centrée
        const float row_w = static_cast<float>(in_row) * w + static_cast<float>(in_row - 1) * kGap;
        const float x = (window.x - row_w) / 2.f + static_cast<float>(col) * (w + kGap);
        out.push_back({{x, kTop + static_cast<float>(row) * (h + kGap)}, {w, h}});
    }
    return out;
}

std::optional<std::size_t> gallery_hit(sf::Vector2f window, std::size_t count, sf::Vector2f p) {
    const auto rects = gallery_layout(window, count);
    for (std::size_t i = 0; i < rects.size(); ++i)
        if (rects[i].contains(p)) return i;
    return std::nullopt;
}

void draw_gallery(sf::RenderTarget& t, sf::Vector2f window, const std::vector<GalleryCard>& cards,
                  std::optional<std::size_t> hover, const std::string& title, const std::string& hint, const sf::Font* font) {
    auto& spots = hover_spots();
    spots.clear();  // la galerie couvre tout : rien d'autre ne se survole
    rect(t, {{0.f, 0.f}, window}, sf::Color(6, 4, 10, 200));
    text(t, font, title, {window.x / 2.f, 38.f}, 26, {236, 214, 160}, false, true);
    text(t, font, hint, {window.x / 2.f, 66.f}, 14, {190, 180, 160});
    const auto rects = gallery_layout(window, cards.size());
    for (std::size_t i = 0; i < cards.size(); ++i) {
        const auto& c = cards[i];
        const bool hot = hover && *hover == i;
        sf::FloatRect r = rects[i];
        if (hot && c.enabled) r = {{r.position.x - 6.f, r.position.y - 8.f}, {r.size.x + 12.f, r.size.y + 12.f}};  // la carte survolée se soulève
        card_face(t, c.id, r, font, c.enabled ? 1.f : 0.35f);
        rect(t, r, sf::Color::Transparent, hot && c.enabled ? sf::Color::White : sf::Color(150, 120, 70));
        std::string help = creature_name(c.id);
        if (const auto* info = creature_info(c.id)) help += std::string(info->figurine ? " (figurine)" : " (effet immédiat)") + "\n" + info->effect;
        if (!c.enabled) help += "\n\nLa Chimère ne peut pas copier cette carte.";
        spots.explain(t, r, help);
    }
}

const sf::Texture* art_texture(const std::string& id) { return art(id); }

}  // namespace iraklia
