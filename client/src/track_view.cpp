#include "track_view.hpp"

#include "board_view.hpp"
#include "creature_info.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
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
    float portrait_x = 0;                    // bord droit du portrait du dieu
    float art_w = 0;                         // largeur de la zone du portrait
    float reserve_y = 0;                     // haut de la zone de réserve
};

Geo geometry(sf::FloatRect a) {
    Geo g;
    const float pad = 8.f;  // marge commune : cartes, dieux et réserve partagent les mêmes bords gauche et droit
    g.reserve_y = a.position.y + a.size.y - 60.f;
    g.cards_y = a.position.y + 8.f;
    g.card_h = 150.f;
    g.piles_x = a.position.x + a.size.x - pad - 84.f;
    g.order_x = a.position.x + pad + 12.f;
    g.cards_x = a.position.x + pad + 32.f;
    g.card_w = (g.piles_x - 8.f - g.cards_x - 12.f) / 3.f;
    g.order_y = g.cards_y;
    g.rows_y = g.cards_y + g.card_h + 10.f;  // les créatures, puis l'ordre du tour, puis les dieux
    g.row_h = std::min(150.f, (g.reserve_y - 8.f - 24.f - g.rows_y) / 5.f);
    // Apollon : une ligne comme les dieux, sous les quatre autres.
    g.apollo = {{a.position.x + 8.f, g.rows_y + 4.f * g.row_h + 2.f}, {a.size.x - 16.f, g.row_h - 4.f}};
    g.art_w = 0.22f * (a.size.x - 2 * pad);  // zone du portrait, à gauche ; les cases commencent après
    g.portrait_x = a.position.x + pad + g.art_w;
    g.cell_x0 = a.position.x + pad + g.art_w + 4.f;
    g.cell_w = (a.size.x - 2 * pad - g.art_w - 4.f) / (kTrackLevels + 1);  // 10 cases + « +10 »
    return g;
}

}  // namespace

sf::FloatRect gods_area(sf::FloatRect area) {
    const Geo g = geometry(area);
    return {{area.position.x + 8.f, g.rows_y}, {area.size.x - 16.f, 5.f * g.row_h}};
}

namespace {

sf::FloatRect card_rect(const Geo& g, sf::FloatRect /*a*/, int slot) {
    return {{g.cards_x + static_cast<float>(slot) * (g.card_w + 6.f), g.cards_y}, {g.card_w, g.card_h}};
}
sf::FloatRect draw_pile_rect(const Geo& g) { return {{g.piles_x, g.cards_y}, {84.f, (g.card_h - 8.f) / 2.f}}; }
sf::FloatRect discard_pile_rect(const Geo& g) { return {{g.piles_x, g.cards_y + (g.card_h + 8.f) / 2.f}, {84.f, (g.card_h - 8.f) / 2.f}}; }

sf::Color god_color(const std::string& god) {
    if (god == "zeus") return {150, 100, 215};
    if (god == "athena") return {225, 228, 240};
    if (god == "poseidon") return {60, 165, 205};
    if (god == "ares") return {218, 98, 52};
    return {236, 192, 70};  // Apollon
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
const sf::Texture* art(const std::string& id) {
    static std::map<std::string, std::unique_ptr<sf::Texture>> cache;
    if (g_art_dir.empty()) return nullptr;
    auto it = cache.find(id);
    if (it == cache.end()) {
        const std::string path = g_art_dir + "/" + id + ".png";
        std::unique_ptr<sf::Texture> tex;
        if (std::filesystem::exists(path)) {
            tex = std::make_unique<sf::Texture>();
            tex->setSmooth(true);
            if (!tex->loadFromFile(path)) tex.reset();
        }
        it = cache.emplace(id, std::move(tex)).first;
    }
    return it->second.get();
}

// Dessine le haut de l'illustration (le visage) dans `r`, sans déformation.
void draw_art(sf::RenderTarget& t, const sf::Texture& tex, sf::FloatRect r, bool circle, float dim = 1.f) {  // cadrage centré : l'image est déjà recadrée par prepare_art
    const auto ts = tex.getSize();
    const int w = static_cast<int>(ts.x);
    const int h = std::min(static_cast<int>(ts.y), static_cast<int>(static_cast<float>(w) * r.size.y / r.size.x));
    const sf::IntRect crop({0, (static_cast<int>(ts.y) - h) / 2}, {w, h});
    const auto shade = static_cast<std::uint8_t>(255.f * dim);
    if (circle) {
        sf::CircleShape c(r.size.x / 2.f, 48);
        c.setPosition(r.position);
        c.setTexture(&tex);
        c.setTextureRect(crop);
        c.setFillColor({shade, shade, shade});
        t.draw(c);
    } else {
        sf::RectangleShape q(r.size);
        q.setPosition(r.position);
        q.setTexture(&tex);
        q.setTextureRect(crop);
        q.setFillColor({shade, shade, shade});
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
    const float tw = static_cast<float>(ts.x);
    const float th = std::min(static_cast<float>(ts.y), tw * r.size.y / r.size.x);
    const float ty = (static_cast<float>(ts.y) - th) / 2.f;
    const auto shade = static_cast<std::uint8_t>(255.f * dim);
    constexpr int kN = 16;
    sf::VertexArray va(sf::PrimitiveType::TriangleStrip, 2 * (kN + 1));
    for (int i = 0; i <= kN; ++i) {
        const float f = static_cast<float>(i) / static_cast<float>(kN);
        const sf::Color c(shade, shade, shade, static_cast<std::uint8_t>(255.f * fade_alpha(f)));
        const float x = r.position.x + f * r.size.x;
        va[static_cast<std::size_t>(2 * i)] = {{x, r.position.y}, c, {f * tw, ty}};
        va[static_cast<std::size_t>(2 * i + 1)] = {{x, r.position.y + r.size.y}, c, {f * tw, ty + th}};
    }
    sf::RenderStates st;
    st.texture = &tex;
    t.draw(va, st);
}

const sf::Font* g_title_font = nullptr;  // police des titres (Cinzel), si chargée
const sf::Font* g_text_font = nullptr;   // police des mots (Marcellus), si chargée

// Marcellus et Cinzel ont des chiffres elzéviriens (le 1 ressemble à un I, le 0 à un O) : les nombres
// restent dans la police système, plus lisible.
bool numeric(const std::string& s) {
    for (const char c : s) if (!(c >= '0' && c <= '9') && c != '+' && c != '/' && c != ' ') return false;
    return !s.empty();
}

void text(sf::RenderTarget& t, const sf::Font* body, const std::string& s, sf::Vector2f center,
          unsigned size, sf::Color color = sf::Color::White, bool left = false, bool title = false) {
    const sf::Font* font = numeric(s) ? body : title && g_title_font ? g_title_font : g_text_font ? g_text_font : body;
    if (!font) return;
    sf::Text txt(*font, sf::String::fromUtf8(s.begin(), s.end()), size);
    if (numeric(s)) txt.setStyle(sf::Text::Bold);  // nombres en gras partout
    txt.setFillColor(color);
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

void rect(sf::RenderTarget& t, sf::FloatRect r, sf::Color fill, sf::Color line = sf::Color::Transparent) {
    sf::RectangleShape s(r.size);
    s.setPosition(r.position);
    s.setFillColor(fill);
    s.setOutlineColor(line);
    s.setOutlineThickness(line.a ? 1.f : 0.f);
    t.draw(s);
}

// Centre de la case `col` (1..10 numérotées, 11 = « +10 ») de la ligne du dieu `god_index`.
sf::Vector2f cell_center(const Geo& g, int god_index, int col) {
    return {g.cell_x0 + (static_cast<float>(col) - 0.5f) * g.cell_w,
            g.rows_y + (static_cast<float>(god_index) + 0.5f) * g.row_h};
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

Reserve reserve_of(const GameView& view, int player) {
    int fleets = 0, troops = 0;
    for (const auto& [pos, f] : view.fleets) if (f.first == player) fleets += f.second;
    for (const auto& [isl, t] : view.troops) if (t.first == player) troops += t.second;
    return {std::max(0, kMaxFleets - fleets), std::max(0, kMaxTroops - troops)};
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
    return std::max(1, lowest - me->priests) <= *me->gold;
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
    if (god == "ares") tint = {255, 140, 40};
    else if (god == "zeus") tint = {170, 90, 230};
    else if (god == "athena") tint = {245, 245, 245};
    else if (god == "apollo") tint = {255, 220, 60};
    else if (god == "poseidon") tint = {50, 210, 230};
    const auto m = [](int a, int b) { return static_cast<std::uint8_t>(a + (b - a) * 0.17f); };
    return {m(base.r, tint.r), m(base.g, tint.g), m(base.b, tint.b)};
}

int apollo_slots(const GameView& v) { return std::max<int>(4, static_cast<int>(v.apollo_order.size())); }
float apollo_radius(const Geo& g) { return std::min(g.cell_w, g.row_h) * 0.373f; }
sf::Vector2f apollo_center(const Geo& g, const GameView& v, int i) {
    const float sw = g.cell_w * 11.f / static_cast<float>(std::max(apollo_slots(v), 6));
    const float left = g.cell_x0 + (g.cell_w * 11.f - sw * static_cast<float>(apollo_slots(v))) / 2.f;  // centré dans la zone des cases
    return {left + (static_cast<float>(i) + 0.5f) * sw, g.apollo.position.y + g.apollo.size.y / 2.f + 4.f};
}
}  // namespace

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
            if (std::abs(p.x - c.x) <= g.cell_w / 2.f && std::abs(p.y - c.y) <= g.row_h / 2.f)
                return col == kTrackLevels + 1 ? TrackHit{rows[static_cast<std::size_t>(i)], 0, true}
                                               : TrackHit{rows[static_cast<std::size_t>(i)], col, false};
        }
    }
    return std::nullopt;
}

void draw_track(sf::RenderTarget& t, const GameView& v, int seat, sf::FloatRect area,
                const sf::Font* font, bool can_bid, std::optional<TrackHit> hover,
                const std::optional<std::string>& plus10_god,
                const std::optional<CreatureHit>& creature_hover,
                std::optional<int> income, int plus_tens)
{
    const Geo g = geometry(area);
    const sf::Color wood(44, 32, 26), wood2(62, 46, 36), gold(222, 180, 64);
    rect(t, area, wood, {90, 66, 44});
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
                }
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
    for (const auto& [rc, label, n, kind] : {std::tuple{draw_pile_rect(g), "Pioche", v.creature_draw, CreatureHit::Kind::Draw},
                                              std::tuple{discard_pile_rect(g), "Défausse", static_cast<int>(v.creature_discard.size()), CreatureHit::Kind::Discard}}) {
        const bool hot = creature_hover && creature_hover->kind == kind;
        rect(t, rc, sf::Color(52, 40, 62), hot && kind == CreatureHit::Kind::Discard ? sf::Color::White : sf::Color(110, 86, 130));
        text(t, font, label, {rc.position.x + rc.size.x / 2.f, rc.position.y + 14.f}, 12, {220, 210, 230}, false, true);
        text(t, font, std::to_string(n), {rc.position.x + rc.size.x / 2.f, rc.position.y + 31.f}, 15);
    }

    const std::string acting = v.acting_god().value_or("");  // dieu en train de jouer (phase d'actions)
    const sf::Color active(110, 255, 120);

    // --- Apollon (gratuit) et ordre du tour --------------------------------------------------
    const bool apollo_hover = hover && hover->god == "apollo";
    rect(t, g.apollo, acting == "apollo" ? sf::Color(40, 80, 40) : god_back("apollo", wood2),
         acting == "apollo" ? active : (apollo_hover && can_bid ? sf::Color::White : sf::Color(80, 60, 42)));
    if (acting == "apollo") rect(t, {{g.apollo.position.x + 2.f, g.apollo.position.y + 2.f}, {g.apollo.size.x - 4.f, g.apollo.size.y - 4.f}}, sf::Color::Transparent, active);
    {
        const sf::FloatRect ar({g.apollo.position.x + 2.f, g.apollo.position.y + 2.f}, {g.art_w, g.apollo.size.y - 4.f});
        if (const auto* tex = art("apollo")) draw_fade_art(t, *tex, ar, 1.f);
        draw_fade_band(t, {{ar.position.x, ar.position.y + ar.size.y - 38.f}, {ar.size.x, 38.f}}, 170);
        text_right(t, font, "Apollon", {ar.position.x + ar.size.x - 6.f, ar.position.y + ar.size.y - 26.f}, 14, gold, true);
        text_right(t, font, "gratuit", {ar.position.x + ar.size.x - 6.f, ar.position.y + ar.size.y - 10.f}, 11, {200, 180, 150});
    }
    // Cases d'Apollon : l'ordre compte, seul le premier gagne la corne d'abondance.
    const int slots = apollo_slots(v);
    const float apollo_r = apollo_radius(g);
    const int next_slot = static_cast<int>(v.apollo_order.size());  // première case libre : la seule cliquable
    for (int i = 0; i < slots; ++i) {
        const sf::Vector2f c = apollo_center(g, v, i);
        const bool filled = i < next_slot, open_slot = i == next_slot;
        const bool hot = open_slot && can_bid && apollo_hover;
        disc(t, c, apollo_r, open_slot ? sf::Color(26, 20, 18, 190) : sf::Color(30, 26, 24, 150),
             hot ? sf::Color::White : open_slot ? gold : sf::Color(70, 58, 46), open_slot ? 3.f : 1.5f);
        if (filled) {
            const int pl = v.apollo_order[static_cast<std::size_t>(i)];
            disc(t, c, apollo_r - 2.f, player_color(pl), sf::Color::White, 1.5f);
            text(t, font, std::to_string(pl), c, 17);
        } else {
            text(t, font, std::to_string(i + 1), c, 16, open_slot ? sf::Color(240, 210, 120) : sf::Color(85, 72, 58));
        }
        if (i == 0) {  // la corne d'abondance : même hexagone doré que sur le plateau
            sf::CircleShape horn(6.f, 6);
            horn.setOrigin({6.f, 6.f});
            horn.setPosition({c.x, c.y - apollo_r - 6.f});
            horn.setFillColor(gold);
            horn.setOutlineColor({150, 110, 30});
            horn.setOutlineThickness(1.5f);
            t.draw(horn);
        }
    }
    // Ordre du tour : colonne de pastilles à gauche des cartes, de haut en bas.
    const auto bidder = v.bidder(), actor = v.actor();
    const float margin = 14.f;  // les pastilles s'étalent sur toute la hauteur des cartes, première en haut, dernière en bas
    const float step = v.turn_order.size() > 1 ? (g.card_h - 2.f * margin) / static_cast<float>(v.turn_order.size() - 1) : 0.f;
    for (std::size_t i = 0; i < v.turn_order.size(); ++i) {
        const int pl = v.turn_order[i];
        const bool now = (bidder && *bidder == pl) || (!bidder && actor && *actor == pl);
        const sf::Vector2f c{g.order_x, g.cards_y + margin + static_cast<float>(i) * step};
        disc(t, c, 13.f, player_color(pl), now ? sf::Color(120, 255, 120) : sf::Color(30, 30, 30), now ? 3.f : 1.5f);
        text(t, font, std::to_string(pl), {c.x, c.y - 1.f}, 14);
    }

    // --- Une ligne par dieu : portrait, cases 1..10, case « +10 » --------------------------------
    const float cell_r = std::min(g.cell_w, g.row_h) * 0.373f;
    const auto draw_rows = row_gods(v);
    for (int i = 0; i < 4; ++i) {
        const std::string god = draw_rows[static_cast<std::size_t>(i)];
        const bool in_play = god_in_play(v, god);
        const float cy = g.rows_y + (static_cast<float>(i) + 0.5f) * g.row_h;
        const bool is_acting = acting == god;
        const sf::FloatRect row({area.position.x + 8.f, cy - g.row_h / 2.f + 2.f}, {area.size.x - 16.f, g.row_h - 4.f});
        const bool selected = can_bid && hover && hover->god == god && in_play;  // dieu visé : même liseré fin, en blanc
        rect(t, row, is_acting ? sf::Color(48, 70, 40) : god_back(god, sf::Color(52, 38, 30)), is_acting ? active : selected ? sf::Color::White : sf::Color(80, 60, 42));
        if (is_acting) {  // double contour + étiquette : on voit tout de suite qui joue
            rect(t, {{row.position.x + 2.f, row.position.y + 2.f}, {row.size.x - 4.f, row.size.y - 4.f}}, sf::Color::Transparent, active);
            const auto who = v.actor();
            text(t, font, who && *who == seat ? "À VOUS" : "joue", {row.position.x + row.size.x - 36.f, row.position.y + 10.f}, 12, active);
        }
        // Portrait pleine hauteur à gauche (fondu court sur son bord droit), nom aligné à droite de cette zone ;
        // les cases commencent après, sans rien recouvrir.
        const sf::FloatRect art_r({row.position.x + 2.f, row.position.y + 2.f}, {g.art_w, row.size.y - 4.f});
        if (const auto* tex = art(god)) {
            draw_fade_art(t, *tex, art_r, in_play ? 1.f : 0.35f);
        } else {
            disc(t, {art_r.position.x + art_r.size.x / 2.f, cy}, 22.f, in_play ? god_color(god) : sf::Color(70, 70, 70), gold, 2.5f);
        }
        draw_fade_band(t, {{art_r.position.x, art_r.position.y + art_r.size.y - 26.f}, {art_r.size.x, 26.f}}, 170);
        text_right(t, font, god_name(god), {art_r.position.x + art_r.size.x - 6.f, art_r.position.y + art_r.size.y - 12.f}, 14,
                   in_play ? sf::Color(240, 232, 214) : sf::Color(130, 130, 130), true);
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
                text(t, font, "+" + std::to_string(armed ? 10 * plus_tens : 10), c, 14, plus_ok || armed ? gold : sf::Color(90, 76, 60));
                continue;
            }
            disc(t, c, cell_r, usable ? sf::Color(26, 20, 18, 190) : sf::Color(36, 30, 27, 190), ring, hot ? 3.f : 2.f);
            if (!(bid != v.bids.end() && col == std::clamp(bid->second.amount - 10 * bid_tens(bid->second.amount), 1, 10)))
                text(t, font, std::to_string(col), c, 14, usable ? sf::Color(210, 180, 110) : sf::Color(90, 76, 60));
        }
        // Le joueur délogé doit rejouer : son pion reste à sa place (fantôme) pour montrer le dieu
        // qu'il ne peut pas reprendre et la mise à battre pour y revenir.
        if (v.displaced && v.displaced->second == god) {
            const int amount = v.displaced_amount;
            const auto c = cell_center(g, i, std::clamp(amount - 10 * bid_tens(amount), 1, kTrackLevels));
            const float r = cell_r * 1.15f;
            auto ghost = player_color(v.displaced->first);
            ghost.a = 110;
            disc(t, c, r, ghost, player_color(v.displaced->first), 3.f);
            text(t, font, std::to_string(amount), c, 17, {255, 255, 255, 190});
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
            const float r = cell_r * 1.15f;
            disc(t, c, r, player_color(bid->second.player), sf::Color::White, 2.f);
            text(t, font, std::to_string(amount), c, 17);
            if (amount > 10) {
                const auto pc = cell_center(g, i, kTrackLevels + 1);
                rect(t, {{pc.x - r * 0.8f, pc.y - r * 0.8f}, {r * 1.6f, r * 1.6f}}, player_color(bid->second.player), sf::Color::White);
                text(t, font, "+" + std::to_string(10 * bid_tens(amount)), pc, 14);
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
                    cx += 44.f;
                }
            }
        }
    }

    // --- Réserve du joueur --------------------------------------------------------------------
    const float ry = g.reserve_y;
    rect(t, {{area.position.x + 8.f, ry}, {area.size.x - 16.f, 52.f}}, {52, 62, 38}, {110, 126, 78});
    const auto me = v.player(seat);
    const Reserve res = reserve_of(v, seat);
    struct Item { std::string name; std::string value; sf::Color color; };
    const std::array<Item, 5> items = {{
        {"PO", me && me->gold ? std::to_string(*me->gold) : "?", gold},
        {"Flottes", std::to_string(res.fleets) + "/" + std::to_string(kMaxFleets), player_color(seat)},
        {"Troupes", std::to_string(res.troops) + "/" + std::to_string(kMaxTroops), player_color(seat)},
        {"Prêtres", me ? std::to_string(me->priests) : "?", {170, 120, 220}},
        {"Philos.", me ? std::to_string(me->philosophers) : "?", {235, 235, 235}},
    }};
    const float slot_w = (area.size.x - 16.f) / static_cast<float>(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        const float x0 = area.position.x + 8.f + static_cast<float>(i) * slot_w;
        const float cy = ry + 26.f;
        const float cx = x0 + 26.f;
        const auto& it = items[i];
        if (i == 0) {                                                                // pièce
            if (const auto* coin = art("icon_coin")) draw_art(t, *coin, {{cx - 23.f, cy - 23.f}, {46.f, 46.f}}, false);
            else disc(t, {cx, cy}, 20.f, it.color, {150, 110, 30});
        }
        else if (i == 1) {                                                           // flotte : trirème dans un rond de la couleur du joueur
            disc(t, {cx, cy}, 22.f, emblem_back(it.color), it.color, 3.f);
            const auto* hull = art("icon_ship_body");
            if (hull) {  // trirème : voile à la couleur du joueur
                sf::RectangleShape sp({40.f, 40.f});
                sp.setOrigin({20.f, 20.f});
                sp.setPosition({cx, cy});
                sp.setTexture(hull);
                t.draw(sp);
                if (const auto* sail = art("icon_ship_sail")) { sp.setTexture(sail); sp.setFillColor(it.color); t.draw(sp); }
            } else {
                sf::ConvexShape sh(3);
                sh.setPoint(0, {cx, cy - 22.f}); sh.setPoint(1, {cx + 22.f, cy + 18.f}); sh.setPoint(2, {cx - 22.f, cy + 18.f});
                sh.setFillColor(it.color); sh.setOutlineColor(sf::Color::White); sh.setOutlineThickness(1.f);
                t.draw(sh);
            }
        } else if (i == 2) {                                                         // troupe : casque dans un rond de la couleur du joueur
            disc(t, {cx, cy}, 22.f, emblem_back(it.color), it.color, 3.f);
            sf::RectangleShape h({40.f, 40.f});
            h.setOrigin({20.f, 20.f});
            h.setPosition({cx, cy});
            if (const auto* body = art("icon_soldier_body")) { h.setTexture(body); t.draw(h); }
            if (const auto* crest = art("icon_soldier_crest")) { h.setTexture(crest); h.setFillColor(it.color); t.draw(h); }
        }
        else {                                                                       // prêtre / philosophe : buste dans un médaillon
            const auto* bust = art(i == 3 ? "icon_priest" : "icon_philosopher");
            disc(t, {cx, cy}, 22.f, {30, 26, 24}, it.color, 2.f);
            if (bust) {
                sf::CircleShape face(20.f);
                face.setOrigin({20.f, 20.f});
                face.setPosition({cx, cy});
                face.setTexture(bust);
                t.draw(face);
            }
        }
        text(t, font, it.value, {x0 + 54.f, cy - 8.f}, 16, sf::Color::White, true);
        if (i == 0 && income && me && me->gold)  // revenu du prochain cycle : « +x », deux tailles en dessous
            text(t, font, "+" + std::to_string(*income), {x0 + 54.f + 10.f * static_cast<float>(it.value.size()) + 6.f, cy - 6.f}, 14, {150, 220, 130}, true);
        text(t, font, it.name, {x0 + 54.f, cy + 12.f}, 10, {200, 210, 180}, true);
    }
}

const sf::Texture* art_texture(const std::string& id) { return art(id); }

}  // namespace iraklia
