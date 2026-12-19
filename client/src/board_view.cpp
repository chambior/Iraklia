#include "board_view.hpp"
#include "hover_info.hpp"
#include "track_view.hpp"  // art_texture: creature illustrations
#include "number_text.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <optional>
#include <vector>
#include <fstream>
#include <map>
#include <nlohmann/json.hpp>

namespace iraklia {

namespace {
constexpr float kSqrt3 = 1.7320508f;

// Position of a hex for a radius of 1, board rotated 60° counterclockwise on screen
// to match the orientation of the physical board (rulebook diagrams; see docs/board.md).
sf::Vector2f unit_pos(Hex h) {
    const float x = kSqrt3 * (static_cast<float>(h.x) - 0.5f * static_cast<float>(h.y));
    const float y = 1.5f * static_cast<float>(h.y);
    constexpr float c = 0.5f, s = -0.8660254f;  // rotation by -60° (y pointing down)
    return {x * c - y * s, x * s + y * c};
}

sf::Color island_color(int id) {
    static constexpr std::array<sf::Color, 6> palette{{
        {196, 170, 112}, {160, 182, 112}, {204, 148, 104}, {140, 170, 140}, {188, 160, 140}, {170, 150, 96}}};
    return palette[static_cast<std::size_t>(id) % palette.size()];
}

void hexagon(sf::RenderTarget& t, sf::Vector2f c, float radius, sf::Color fill, sf::Color outline,
             float thickness) {
    sf::CircleShape shape(radius, 6);  // 6 points: pointy-top hexagon
    shape.setOrigin({radius, radius});
    shape.setPosition(c);
    shape.setFillColor(fill);
    shape.setOutlineColor(outline);
    shape.setOutlineThickness(thickness);
    t.draw(shape);
}
// Tileable terrain textures (sea, land), optional: falls back to flat colors.
// Whole-island images: one per shape (hexes in radii, relative to hex 0), placed rotated/flipped.
struct IslandSprite {
    std::unique_ptr<sf::Texture> tex, rim, gray;  // rim: inner band of the outline (white), tinted with the player's color
    std::vector<sf::Vector2f> tiles;
    sf::Vector2f origin;  // center of hex 0 in the image, in pixels
    float radius = 80.f;  // hex radius in the image
};
std::vector<IslandSprite> g_island_sprites;
std::map<std::string, std::unique_ptr<sf::Texture>> g_building_tex;  // port, fortress, temple, university, metropolis
// Two-hex cities (cities.json, prepare_art.py): one image per orientation of the hex pair.
struct CityArt {
    std::unique_ptr<sf::Texture> tex;
    sf::Vector2f origin;  // center of the 1st hex in the image
    sf::Vector2f second;  // center of the 2nd
    float radius = 100.f; // hex radius in the image
};
std::map<std::string, CityArt> g_cities;


struct IslandFit { const IslandSprite* sprite; sf::Vector2f anchor; float angle; bool mirror; };

// Finds for the island (screen positions in radii) an image whose hexes match, up to 60° rotation and mirroring.
std::optional<IslandFit> fit_island(const std::vector<sf::Vector2f>& island) {
    // First the exact image (no rotation or mirror): the lighting and texture direction are then the original ones;
    // only after that the rotated or flipped images.
    for (int pass = 0; pass < 2; ++pass)
    for (const auto& sp : g_island_sprites) {
        if (sp.tiles.size() != island.size()) continue;
        for (int mirror = 0; mirror < 2; ++mirror)
            for (int k = 0; k < 6; ++k) {
                if ((pass == 0) != (mirror == 0 && k == 0)) continue;
                const float a = static_cast<float>(k) * 3.14159265f / 3.f, ca = std::cos(a), sa = std::sin(a);
                std::vector<sf::Vector2f> t;
                for (auto p : sp.tiles) {
                    if (mirror) p.x = -p.x;
                    t.push_back({p.x * ca - p.y * sa, p.x * sa + p.y * ca});
                }
                for (const auto& u0 : island) {
                    bool ok = true;
                    for (const auto& ti : t) {
                        bool found = false;
                        for (const auto& u : island) {
                            const sf::Vector2f d = u - (u0 + ti);
                            if (d.x * d.x + d.y * d.y < 0.01f) { found = true; break; }
                        }
                        if (!found) { ok = false; break; }
                    }
                    if (ok) return IslandFit{&sp, u0, static_cast<float>(k) * 60.f, mirror != 0};
                }
            }
    }
    return std::nullopt;
}

// Image fits computed once per board (shapes do not change during a game).
const std::map<int, IslandFit>& island_fits(const Board& board) {
    static std::map<int, IslandFit> cache;
    static const Board* cached_for = nullptr;
    static std::size_t cached_tiles = 0, cached_sprites = 0;
    if (cached_for != &board || cached_tiles != board.tiles.size() || cached_sprites != g_island_sprites.size()) {
        cache.clear();
        cached_for = &board; cached_tiles = board.tiles.size(); cached_sprites = g_island_sprites.size();
        if (!g_island_sprites.empty())
            for (const auto& [id, isl] : board.islands) {
                std::vector<sf::Vector2f> pts;
                for (const auto& h : isl.tiles) pts.push_back(unit_pos(h));
                if (const auto f = fit_island(pts)) cache.emplace(id, *f);
            }
    }
    return cache;
}

// Band tinted with the owner's color, just inside the island's outline.
void draw_island_rims(sf::RenderTarget& target, const Board& board, const HexLayout& layout, const std::map<int, int>& owners) {
    const auto player_rgb = [](int p) {
        switch (p) {
            case 1: return sf::Color(138, 64, 200);
            case 2: return sf::Color(236, 200, 40);
            case 3: return sf::Color(60, 110, 220);
            case 4: return sf::Color(210, 55, 55);
            case 5: return sf::Color(30, 200, 70);
            default: return sf::Color(200, 200, 200);
        }
    };
    for (const auto& [id, f] : island_fits(board)) {
        const auto o = owners.find(id);
        if ((o == owners.end() || o->second <= 0) && f.sprite->gray) {  // island without owner: light desaturating filter
            sf::Sprite g(*f.sprite->gray);
            const float k = layout.size / f.sprite->radius;
            g.setOrigin(f.sprite->origin);
            g.setScale({f.mirror ? -k : k, k});
            g.setRotation(sf::degrees(f.angle));
            g.setPosition({layout.origin.x + layout.size * f.anchor.x, layout.origin.y + layout.size * f.anchor.y});
            g.setColor(sf::Color(255, 255, 255, 150));
            target.draw(g);
            continue;
        }
        if (o == owners.end() || o->second <= 0 || !f.sprite->rim) continue;
        sf::Sprite sp(*f.sprite->rim);
        const float k = layout.size / f.sprite->radius;
        sp.setOrigin(f.sprite->origin);
        sp.setScale({f.mirror ? -k : k, k});
        sp.setRotation(sf::degrees(f.angle));
        sp.setPosition({layout.origin.x + layout.size * f.anchor.x, layout.origin.y + layout.size * f.anchor.y});
        // color chosen by the player (1.0.9), else their seat's outline color (green brighter than the pawns')
        auto col = player_color(o->second) == seat_color(o->second) ? player_rgb(o->second) : player_color(o->second);
        col.a = 225;
        sp.setColor(col);
        target.draw(sp);
    }
}

std::unique_ptr<sf::Texture> g_sea_tex, g_land_tex, g_soldier_tex, g_crest_tex, g_ship_tex, g_sail_tex, g_ingot_tex, g_horn_tex;
bool g_prosperity_ingots = false;  // player setting: ingots instead of the horn (F1 menu)
constexpr float kTileSizes = 6.f;  // one texture tile covers 6 hex radii: the scale follows the board zoom

std::unique_ptr<sf::Texture> load_terrain(const std::string& path) {
    if (!std::filesystem::exists(path)) return nullptr;
    auto tex = std::make_unique<sf::Texture>();
    if (!tex->loadFromFile(path)) return nullptr;
    tex->setSmooth(true);
    tex->setRepeated(true);
    (void)tex->generateMipmap();
    return tex;
}

// Textured hexagon: the texture is anchored to the board (layout origin), so continuous from one hex to the next.
void hexagon_textured(sf::RenderTarget& t, sf::Vector2f c, float radius, const sf::Texture& tex, sf::Vector2f origin,
                      sf::Color tint, sf::Color outline, float thickness) {
    sf::CircleShape shape(radius, 6);
    shape.setOrigin({radius, radius});
    shape.setPosition(c);
    shape.setTexture(&tex);
    const float px = static_cast<float>(tex.getSize().x) / (kTileSizes * radius);  // texture pixels per screen pixel
    const float w = kSqrt3 * radius, h = 2.f * radius;
    shape.setTextureRect(sf::IntRect({static_cast<int>(std::floor((c.x - w / 2.f - origin.x) * px)), static_cast<int>(std::floor((c.y - radius - origin.y) * px))},
                                     {static_cast<int>(std::round(w * px)), static_cast<int>(std::round(h * px))}));
    shape.setFillColor(tint);
    shape.setOutlineColor(outline);
    shape.setOutlineThickness(thickness);
    t.draw(shape);
}

void hexagon_disc(sf::RenderTarget& t, sf::Vector2f c, float radius, sf::Color fill, sf::Color line = sf::Color::White, float thickness = 1.5f) {
    sf::CircleShape d(radius, 48);
    d.setOrigin({radius, radius});
    d.setPosition(c);
    d.setFillColor(fill);
    d.setOutlineColor(line);
    d.setOutlineThickness(thickness);
    t.draw(d);
}

sf::Color mix(sf::Color a, sf::Color b, float k) {
    const auto m = [&](std::uint8_t x, std::uint8_t y) { return static_cast<std::uint8_t>(static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * k); };
    return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b)};
}
}  // namespace

void set_prosperity_ingots(bool ingots) { g_prosperity_ingots = ingots; }
bool prosperity_ingots() { return g_prosperity_ingots; }

void set_terrain_dir(const std::string& dir) {
    g_sea_tex = load_terrain(dir + "/terrain_sea.png");
    g_land_tex = load_terrain(dir + "/terrain_land.png");
    g_building_tex.clear();
    for (const char* b : {"port", "fortress", "temple", "university", "metropolis"})
        if (auto t = load_terrain(dir + "/building_" + b + ".png")) { t->setRepeated(false); g_building_tex[b] = std::move(t); }
    g_cities.clear();
    if (std::ifstream in(dir + "/cities.json"); in) {
        try {
            const nlohmann::json doc = nlohmann::json::parse(in);  // kept: items() does not keep a temporary alive
            for (const auto& [key, j] : doc.items()) {
                CityArt c;
                const std::string file = dir + "/" + j.at("file").get<std::string>();
                c.tex = load_terrain(file);
                if (!c.tex) continue;
                c.tex->setRepeated(false);
                c.radius = j.value("radius", 100.f);
                c.origin = {j.at("origin")[0].get<float>(), j.at("origin")[1].get<float>()};
                c.second = {j.at("second")[0].get<float>(), j.at("second")[1].get<float>()};
                
                g_cities[key] = std::move(c);
            }
        } catch (const std::exception&) { g_cities.clear(); }
    }
    g_island_sprites.clear();
    if (std::ifstream in(dir + "/islands.json"); in) {
        try {
            for (const auto& j : nlohmann::json::parse(in)) {
                IslandSprite sp;
                sp.tex = load_terrain(dir + "/" + j.at("file").get<std::string>());
                if (!sp.tex) continue;
                sp.tex->setRepeated(false);
                std::string rim_file = j.at("file").get<std::string>();
                rim_file.insert(rim_file.size() - 4, "_rim");
                sp.rim = load_terrain(dir + "/" + rim_file);
                if (sp.rim) sp.rim->setRepeated(false);
                std::string gray_file = j.at("file").get<std::string>();
                gray_file.insert(gray_file.size() - 4, "_gray");
                sp.gray = load_terrain(dir + "/" + gray_file);
                if (sp.gray) sp.gray->setRepeated(false);
                for (const auto& t : j.at("tiles")) sp.tiles.push_back({t[0].get<float>(), t[1].get<float>()});
                sp.origin = {j.at("origin")[0].get<float>(), j.at("origin")[1].get<float>()};
                sp.radius = j.at("radius").get<float>();
                g_island_sprites.push_back(std::move(sp));
            }
        } catch (const std::exception&) { g_island_sprites.clear(); }
    }
    // Army icon: helmet body in grey, crest separate (tinted with the player's color when drawn).
    g_soldier_tex = load_terrain(dir + "/icon_soldier_body.png");
    g_crest_tex = load_terrain(dir + "/icon_soldier_crest.png");
    g_ship_tex = load_terrain(dir + "/icon_ship_body.png");  // trireme: hull in color, sail tinted when drawn
    g_sail_tex = load_terrain(dir + "/icon_ship_sail.png");
    // Cornucopias on islands and at sea: the horn (icon_horn.png) or the ingots (icon_ingot.png),
    // at the player's choice (set_prosperity_ingots); either one is the fallback if the other is missing.
    g_horn_tex = load_terrain(dir + "/icon_horn.png");
    g_ingot_tex = load_terrain(dir + "/icon_ingot.png");
    for (auto* t : {g_soldier_tex.get(), g_crest_tex.get(), g_ship_tex.get(), g_sail_tex.get(), g_ingot_tex.get(), g_horn_tex.get()})
        if (t) t->setRepeated(false);
}

sf::Color emblem_back(sf::Color c) {
    const float lum = 0.299f * c.r + 0.587f * c.g + 0.114f * c.b;
    return lum < 70.f ? sf::Color(226, 220, 208) : sf::Color(30, 26, 24);  // very dark color: light background, otherwise the crest would vanish
}

namespace {
// Color chosen by each player (1.0.9, lobby message) and their pawn background: 0 by color, 1 dark, 2 light.
std::array<std::optional<sf::Color>, 6> g_chosen_color{};
std::array<int, 6> g_chosen_back{};
}  // namespace

void set_player_style(int player, std::optional<sf::Color> color, bool light_backdrop) {
    if (player < 1 || player > 5) return;
    g_chosen_color[static_cast<std::size_t>(player)] = color;
    g_chosen_back[static_cast<std::size_t>(player)] = color ? (light_backdrop ? 2 : 1) : 0;
}

sf::Color seat_color(int player) {
    switch (player) {
        case 1: return {138, 64, 200};   // purple (black is left to the undead, grey on a black background)
        case 2: return {236, 200, 40};   // yellow
        case 3: return {60, 110, 220};   // blue
        case 4: return {210, 55, 55};    // red
        case 5: return {60, 170, 80};    // green
        default: return {200, 200, 200};
    }
}

sf::Color player_color(int player) {
    if (player >= 1 && player <= 5)
        if (const auto& c = g_chosen_color[static_cast<std::size_t>(player)]) return *c;
    return seat_color(player);
}

sf::Color player_back(int player) {
    const int back = player >= 1 && player <= 5 ? g_chosen_back[static_cast<std::size_t>(player)] : 0;
    if (back == 1) return {30, 26, 24};
    if (back == 2) return {226, 220, 208};
    return emblem_back(player_color(player));
}

sf::Vector2f HexLayout::to_screen(Hex h) const {
    const auto u = unit_pos(h);
    return {origin.x + size * u.x, origin.y + size * u.y};
}

std::optional<Hex> HexLayout::from_screen(const Board& board, sf::Vector2f p) const {
    std::optional<Hex> best;
    float best_d2 = (size * 0.9f) * (size * 0.9f);
    for (const auto& t : board.tiles) {
        const auto c = to_screen(t.pos);
        const float d2 = (c.x - p.x) * (c.x - p.x) + (c.y - p.y) * (c.y - p.y);
        if (d2 < best_d2) { best_d2 = d2; best = t.pos; }
    }
    return best;
}

HexLayout HexLayout::fit(const Board& board, sf::Vector2f area, float margin) {
    float min_x = std::numeric_limits<float>::max(), max_x = std::numeric_limits<float>::lowest();
    float min_y = min_x, max_y = max_x;
    for (const auto& t : board.tiles) {
        const auto u = unit_pos(t.pos);
        min_x = std::min(min_x, u.x - kSqrt3 / 2); max_x = std::max(max_x, u.x + kSqrt3 / 2);
        min_y = std::min(min_y, u.y - 1.f);        max_y = std::max(max_y, u.y + 1.f);
    }
    HexLayout l;
    if (board.tiles.empty()) return l;
    const float w = max_x - min_x, h = max_y - min_y;
    l.size = std::max(4.f, std::min((area.x - 2 * margin) / w, (area.y - 2 * margin) / h));
    l.origin = {area.x / 2 - l.size * (min_x + max_x) / 2, area.y / 2 - l.size * (min_y + max_y) / 2};
    return l;
}

namespace {
void horn_marker(sf::RenderTarget& t, sf::Vector2f c, float rad) {
    const sf::Texture* tex = g_prosperity_ingots ? (g_ingot_tex ? g_ingot_tex.get() : g_horn_tex.get())
                                                 : (g_horn_tex ? g_horn_tex.get() : g_ingot_tex.get());
    if (!tex) { hexagon(t, c, rad, {240, 200, 60}, {120, 90, 20}, 1.5f); return; }
    const float side = rad * 2.9f;  // square image: horn or gold ingot
    sf::RectangleShape sp({side, side});
    sp.setOrigin({side / 2.f, side / 2.f});
    sp.setPosition(c);
    sp.setTexture(tex);
    t.draw(sp);
}
}  // namespace

// An island's cornucopias, fanned out in the top-right corner of a hex; beyond 3, the last one
// carries the total.
void draw_island_horns(sf::RenderTarget& target, const Board& board, const HexLayout& layout, int island, int count,
                       const sf::Font* font) {
    const auto it = board.islands.find(island);
    if (count <= 0 || it == board.islands.end() || it->second.tiles.empty()) return;
    const auto& tiles = it->second.tiles;
    const float r = layout.size;
    const auto c = layout.to_screen(tiles.size() > 1 ? tiles.back() : tiles.front()) + sf::Vector2f{r * 0.45f, -r * 0.45f};
    const int shown = std::min(count, 3);
    const float rad = r * 0.24f, step = r * 0.2f;
    for (int i = shown - 1; i >= 0; --i) horn_marker(target, c - sf::Vector2f{step * static_cast<float>(i), 0.f}, rad);
    if (count > 3 && font) {
        sf::Text txt(*font, std::to_string(count), static_cast<unsigned>(std::max(9.f, r * 0.42f)));
        txt.setFillColor({40, 28, 6});
        center_number(txt, c);
        target.draw(txt);
    }
}

int income(const Board& board, const GameView& view, int player) {
    int total = 0;
    for (const auto& [id, owner] : view.island_owner) {
        if (owner != player) continue;
        if (const auto it = board.islands.find(id); it != board.islands.end()) total += it->second.horns;
        if (const auto ex = view.extra_prosperity.find(id); ex != view.extra_prosperity.end()) total += ex->second;
    }
    for (const auto& [pos, fleet] : view.fleets)
        if (fleet.first == player)
            if (const auto* t = board.tile_at(pos); t && !t->land && t->horn) ++total;
    return total;
}

void draw_board(sf::RenderTarget& target, const Board& board, const HexLayout& layout,
                std::optional<Hex> highlight, bool with_start_pieces, bool island_horns) {
    const float r = layout.size;
    const sf::Color sea{24, 70, 118}, sea_line{44, 100, 150};

    if (g_sea_tex) {  // the sea spans the whole play area, same texture and anchoring as the hexes
        const auto size = sf::Vector2f(target.getView().getSize());
        const float px = static_cast<float>(g_sea_tex->getSize().x) / (kTileSizes * r);
        sf::RectangleShape bg(size);
        bg.setTexture(g_sea_tex.get());
        bg.setTextureRect(sf::IntRect({static_cast<int>(std::floor(-layout.origin.x * px)), static_cast<int>(std::floor(-layout.origin.y * px))},
                                      {static_cast<int>(size.x * px), static_cast<int>(size.y * px)}));
        bg.setFillColor({140, 154, 178});  // a bit darker than the hexes: the board stays readable
        target.draw(bg);
    }

    // Outside the play area, the sea is darkened (no more border line): everything is darkened before the hexes,
    // and the hexes, drawn afterwards, cover the play area.
    {
        sf::RectangleShape dim(sf::Vector2f(target.getView().getSize()));
        dim.setFillColor({4, 10, 28, 80});
        target.draw(dim);
    }

    // Islands whose shape has an image: drawn in one piece after the hexes, without the tiled texture.
    const auto& fits = island_fits(board);
    for (const auto& t : board.tiles) {
        const auto c = layout.to_screen(t.pos);
        if (t.land && fits.count(t.island)) continue;
        if (!t.land) {
            if (g_sea_tex) hexagon_textured(target, c, r, *g_sea_tex, layout.origin, {175, 190, 210}, sea_line, -1.f);
            else hexagon(target, c, r, sea, sea_line, -1.f);
        } else {
            if (g_land_tex)  // land: shared texture, lightly tinted per island to tell them apart
                hexagon_textured(target, c, r, *g_land_tex, layout.origin, mix(sf::Color::White, island_color(t.island), 0.2f), sf::Color::Transparent, 0.f);
            else hexagon(target, c, r, island_color(t.island), sf::Color::Transparent, 0.f);
        }
    }
    for (const auto& [id, f] : fits) {  // island images: anchored on hex 0, rotated in 60° steps, possibly flipped
        sf::Sprite sp(*f.sprite->tex);
        const float k = r / f.sprite->radius;
        sp.setOrigin(f.sprite->origin);
        sp.setScale({f.mirror ? -k : k, k});
        sp.setRotation(sf::degrees(f.angle));
        sp.setPosition({layout.origin.x + r * f.anchor.x, layout.origin.y + r * f.anchor.y});
        target.draw(sp);
    }
    if (with_start_pieces) {
        std::map<int, int> owners;
        for (const auto& [id, isl] : board.islands) owners[id] = isl.owner;
        draw_island_rims(target, board, layout, owners);
    }

    // Board edge: a light line on each edge with no neighboring hex, to mark the play area
    // against the surrounding sea (dark drop shadow underneath).
    {
        std::vector<sf::Vector2f> centers;
        centers.reserve(board.tiles.size());
        for (const auto& t : board.tiles) centers.push_back(layout.to_screen(t.pos));
        sf::VertexArray edges(sf::PrimitiveType::Triangles);
        const auto seg = [&](sf::Vector2f a, sf::Vector2f b, float width, sf::Color col) {
            const sf::Vector2f d = b - a;
            const float len = std::sqrt(d.x * d.x + d.y * d.y);
            const sf::Vector2f n{-d.y / len * width / 2.f, d.x / len * width / 2.f};
            const sf::Vector2f e = d / len * (width / 2.f);  // extend a little: no gap at the corners
            const sf::Vector2f p0 = a - e, p1 = b + e;
            for (const auto& v : {p0 + n, p0 - n, p1 + n, p1 - n, p0 - n, p1 + n}) edges.append({v, col});
        };
        // Island outlines: only each island's perimeter (no line between its hexes), thin, drawn inwards.
        {
            const float wi = std::max(1.f, r * 0.06f);
            const auto find_tile = [&](sf::Vector2f probe) -> int {
                for (std::size_t j = 0; j < centers.size(); ++j) {
                    const sf::Vector2f dd = centers[j] - probe;
                    if (dd.x * dd.x + dd.y * dd.y < r * r * 0.09f) return static_cast<int>(j);
                }
                return -1;
            };
            for (std::size_t i = 0; i < centers.size(); ++i) {
                const auto& ti = board.tiles[i];
                if (!ti.land || fits.count(ti.island)) continue;  // an island with an image has its own outline
                sf::Color outline{60, 50, 30};
                if (const auto it = board.islands.find(ti.island); with_start_pieces && it != board.islands.end() && it->second.owner > 0)
                    outline = player_color(it->second.owner);
                for (int k = 0; k < 6; ++k) {
                    const float ang = (-60.f + 60.f * static_cast<float>(k)) * 3.14159265f / 180.f;
                    const sf::Vector2f dir{std::cos(ang), std::sin(ang)};
                    const int j = find_tile(centers[i] + dir * (kSqrt3 * r));
                    if (j >= 0 && board.tiles[static_cast<std::size_t>(j)].land && board.tiles[static_cast<std::size_t>(j)].island == ti.island) continue;
                    const auto corner = [&](int c) {
                        const float a2 = (-90.f + 60.f * static_cast<float>(c)) * 3.14159265f / 180.f;
                        return centers[i] + sf::Vector2f{std::cos(a2), std::sin(a2)} * r - dir * (wi / 2.f);
                    };
                    seg(corner(k), corner((k + 1) % 6), wi, outline);
                }
            }
        }
        target.draw(edges);
    }

    for (const auto& t : board.tiles)  // sea cornucopias: in a corner of the hex (a ship in the center does not hide it), above the outlines
        if (!t.land && t.horn)
            horn_marker(target, layout.to_screen(t.pos) + sf::Vector2f{r * 0.5f, -r * 0.5f}, r * 0.24f);

    if (island_horns)
        for (const auto& [id, isl] : board.islands) draw_island_horns(target, board, layout, id, isl.horns, nullptr);

    // Armies: square on the island's first hex.
    for (const auto& a : board.armies) {
        if (!with_start_pieces) break;
        const auto it = board.islands.find(a.island);
        if (it == board.islands.end() || it->second.tiles.empty()) continue;
        const auto c = layout.to_screen(it->second.tiles.front()) - sf::Vector2f{0.f, r * 0.15f};
        sf::RectangleShape sq({r * 0.55f, r * 0.55f});
        sq.setOrigin({r * 0.275f, r * 0.275f});
        sq.setPosition(c);
        sq.setFillColor(player_color(a.player));
        sq.setOutlineColor(sf::Color::White);
        sq.setOutlineThickness(1.5f);
        target.draw(sq);
    }

    // Fleets: disc in the player's color.
    for (const auto& f : board.fleets) {
        if (!with_start_pieces) break;
        sf::CircleShape d(r * 0.38f, 48);
        d.setOrigin({r * 0.38f, r * 0.38f});
        d.setPosition(layout.to_screen(f.pos));
        d.setFillColor(player_color(f.player));
        d.setOutlineColor(sf::Color::White);
        d.setOutlineThickness(2.f);
        target.draw(d);
    }

    if (highlight) hexagon(target, layout.to_screen(*highlight), r, sf::Color::Transparent, sf::Color::White, -2.5f);
}

namespace {

void label(sf::RenderTarget& t, const sf::Font& font, const std::string& text, sf::Vector2f center,
           unsigned size, sf::Color color) {
    sf::Text txt(font, text, size);
    const bool number = !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
    if (!number) txt.setStyle(sf::Text::Bold);  // numbers use a bold font (Courier Prime Bold)
    txt.setFillColor(color);
    txt.setOutlineColor({0, 0, 0, 200});
    txt.setOutlineThickness(1.5f);
    if (number) {  // unit counts: centered on the font's metrics (number_text.hpp)
        center_number(txt, center);
        t.draw(txt);
        return;
    }
    const auto b = txt.getLocalBounds();
    txt.setOrigin({std::round(b.position.x + b.size.x / 2.f), std::round(b.position.y + b.size.y / 2.f)});
    txt.setPosition({std::round(center.x), std::round(center.y)});
    t.draw(txt);
}

char building_letter(const std::string& b) {
    if (b == "port") return 'P';
    if (b == "fortress") return 'F';
    if (b == "temple") return 'T';
    if (b == "university") return 'U';
    if (b == "metropolis") return 'M';
    return '?';
}

}  // namespace

// The Kraken on its hex, centered on `c` (also during its animation, main.cpp); `scale` and `alpha` to make
// it rise from the sea.
void draw_kraken(sf::RenderTarget& target, const HexLayout& layout, sf::Vector2f c, const sf::Font* font, float scale, float alpha) {
    const float r = layout.size * scale;
    const auto text_size = static_cast<unsigned>(std::max(9.f, layout.size * 0.55f));
    const auto a = static_cast<std::uint8_t>(255.f * std::clamp(alpha, 0.f, 1.f));
    if (const sf::Texture* src = art_texture("kraken")) {
        // The eyes are at the very top of the illustration, where the hexagon is only a point: we
        // recompose the image once to the hexagon's proportions (√3:2), shifted down just
        // enough for the eyes to fall in the wide part, on a background the color of the head.
        static std::optional<sf::RenderTexture> composed;
        static const sf::Texture* composed_from = nullptr;
        if (composed_from != src) {
            composed_from = src;  // a single attempt per illustration
            const auto ts = sf::Vector2f(src->getSize());
            const sf::Vector2u size{src->getSize().x, static_cast<unsigned>(ts.x * 2.f / std::sqrt(3.f))};
            try {
                composed.emplace(size);
                composed->clear(sf::Color(59, 28, 78));
                sf::Sprite sprite(*src);
                sprite.setPosition({0.f, static_cast<float>(size.y) * 0.075f});
                composed->draw(sprite);
                composed->display();
                composed->setSmooth(true);
            } catch (const std::exception&) {  // no offscreen rendering: the illustration as is
                composed.reset();
            }
        }
        sf::CircleShape shape(r, 6);
        shape.setOrigin({r, r});
        shape.setPosition(c);
        shape.setTexture(composed ? &composed->getTexture() : src);
        shape.setOutlineColor({220, 40, 60, a});
        shape.setFillColor({255, 255, 255, a});
        shape.setOutlineThickness(-2.f);
        target.draw(shape);
    } else {
        hexagon(target, c, r, {160, 20, 40, 120}, {220, 40, 60}, -2.f);
        if (font) label(target, *font, "K", c, text_size, {255, 220, 220});
    }

}

// Medallions of a troop and a fleet (also for moving units, main.cpp).
void draw_army(sf::RenderTarget& target, sf::Vector2f c, float r, int player, int count, const sf::Font* font) {
    const auto text_size = static_cast<unsigned>(std::max(9.f, r * 0.55f));
    (void)text_size;
    if (g_soldier_tex) {  // greyscale helmet set in a circle of the player's color, count in a badge
        hexagon_disc(target, c, r * 0.36f, player_back(player), player_color(player), std::max(2.f, r * 0.07f));  // dark background, player's ring
        sf::RectangleShape icon({r * 0.75f, r * 0.75f});
        icon.setOrigin({r * 0.375f, r * 0.375f});
        icon.setPosition(c);
        icon.setTexture(g_soldier_tex.get());
        target.draw(icon);
        if (g_crest_tex) {  // the crest takes the player's color (multiplying the light texture)
            icon.setTexture(g_crest_tex.get());
            icon.setFillColor(player_color(player));
            target.draw(icon);
        }
        const sf::Vector2f badge = c + sf::Vector2f{r * 0.3f, r * 0.3f};
        hexagon_disc(target, badge, r * 0.17f, {20, 16, 14});
        if (font) label(target, *font, std::to_string(count), badge, static_cast<unsigned>(std::max(8.f, r * 0.25f)), sf::Color::White);
    } else {
        sf::RectangleShape sq({r * 0.7f, r * 0.7f});
        sq.setOrigin({r * 0.35f, r * 0.35f});
        sq.setPosition(c);
        sq.setFillColor(player_color(player));
        sq.setOutlineColor(sf::Color::White);
        sq.setOutlineThickness(1.5f);
        target.draw(sq);
        if (font) label(target, *font, std::to_string(count), c, text_size, sf::Color::White);
    }
}

void draw_fleet(sf::RenderTarget& target, sf::Vector2f c, float r, int player, int count, const sf::Font* font) {
    const auto text_size = static_cast<unsigned>(std::max(9.f, r * 0.55f));
    (void)text_size;
    if (g_ship_tex) {  // trireme in a dark circle with the player's ring, sail in their color, count in a badge
        hexagon_disc(target, c, r * 0.5f, player_back(player), player_color(player), std::max(2.f, r * 0.08f));
        sf::RectangleShape icon({r * 0.95f, r * 0.95f});
        icon.setOrigin({r * 0.475f, r * 0.475f});
        icon.setPosition(c);
        icon.setTexture(g_ship_tex.get());
        target.draw(icon);
        if (g_sail_tex) {
            icon.setTexture(g_sail_tex.get());
            icon.setFillColor(player_color(player));
            target.draw(icon);
        }
        const sf::Vector2f badge = c + sf::Vector2f{r * 0.38f, r * 0.38f};
        hexagon_disc(target, badge, r * 0.2f, {20, 16, 14});
        if (font) label(target, *font, std::to_string(count), badge, static_cast<unsigned>(std::max(8.f, r * 0.29f)), sf::Color::White);
    } else {
        sf::CircleShape d(r * 0.42f, 48);
        d.setOrigin({r * 0.42f, r * 0.42f});
        d.setPosition(c);
        d.setFillColor(player_color(player));
        d.setOutlineColor(sf::Color::White);
        d.setOutlineThickness(2.f);
        target.draw(d);
        if (font) label(target, *font, std::to_string(count), c, text_size, sf::Color::White);
    }
}

void draw_battle_emblem(sf::RenderTarget& target, sf::Vector2f c, float r, int attacker, int defender, bool sea) {
    const float rr = r * (sea ? 0.5f : 0.36f);
    const float ring = std::max(2.f, r * (sea ? 0.08f : 0.07f));
    // two half-discs on either side of the diagonal (top right → bottom left), each with its ring
    const auto half = [&](float from_deg, float radius, sf::Color col) {
        sf::VertexArray fan(sf::PrimitiveType::TriangleFan, 2 + 24);
        fan[0] = {c, col};
        for (int k = 0; k <= 24; ++k) {
            const float a = (from_deg + 180.f * static_cast<float>(k) / 24.f) * 3.14159265f / 180.f;
            fan[static_cast<std::size_t>(k) + 1] = {c + sf::Vector2f{std::cos(a), std::sin(a)} * radius, col};
        }
        target.draw(fan);
    };
    hexagon_disc(target, c, rr + ring, {240, 236, 225}, {20, 16, 14}, 1.5f);  // light outline around
    half(135.f, rr, player_color(attacker));  // top left: the attacker
    half(-45.f, rr, player_color(defender));  // bottom right: the defender
    {   // dark diagonal line
        const float len = 2.f * (rr + ring), w = std::max(2.f, r * 0.06f);
        sf::RectangleShape line({len, w});
        line.setOrigin({len / 2.f, w / 2.f});
        line.setPosition(c);
        line.setRotation(sf::degrees(-45.f));
        line.setFillColor({20, 16, 14});
        target.draw(line);
    }
    const sf::Texture* tex = sea ? g_ship_tex.get() : g_soldier_tex.get();
    if (tex) {
        const float side = sea ? r * 0.95f : r * 0.75f;
        sf::RectangleShape icon({side, side});
        icon.setOrigin({side / 2.f, side / 2.f});
        icon.setPosition(c);
        icon.setTexture(tex);
        target.draw(icon);
        // sail or crest: light, neither side's color (otherwise the background shows through)
        if (const sf::Texture* over = sea ? g_sail_tex.get() : g_crest_tex.get()) {
            icon.setTexture(over);
            icon.setFillColor({240, 236, 225});
            target.draw(icon);
        }
    }
}

sf::Vector2f metropolis_spot(const HexLayout& layout, const Island& isl) {
    if (isl.tiles.empty()) return {};
    const sf::Vector2f lift{0.f, layout.size * 0.12f};
    if (isl.tiles.size() < 2) return layout.to_screen(isl.tiles[0]) + lift;
    return (layout.to_screen(isl.tiles[0]) + layout.to_screen(isl.tiles[1])) / 2.f + lift;  // straddling its two hexes
}


namespace {
// City on the island's first two hexes (the Metropolis ones). False if
// the island does not have two neighboring hexes or the image for that orientation is missing.
bool draw_city(sf::RenderTarget& target, const HexLayout& layout, const Island& isl, sf::Color tint) {
    if (isl.tiles.size() < 2) return false;
    sf::Vector2f a = layout.to_screen(isl.tiles[0]), b = layout.to_screen(isl.tiles[1]);
    const float r = layout.size;
    const sf::Vector2f d0 = b - a;
    if (std::abs(std::hypot(d0.x, d0.y) - r * 1.7320508f) > r * 0.25f) return false;  // not neighbors
    if (b.x < a.x - r * 0.1f || (std::abs(b.x - a.x) <= r * 0.1f && b.y < a.y)) std::swap(a, b);  // the 1st on the left
    const float dy = b.y - a.y;
    const char* key = std::abs(dy) < r * 0.5f ? "n2_0.0-1.1" : dy > 0.f ? "n2_0.0-0.1" : "n2_0.0-1.0";
    const auto it = g_cities.find(key);
    if (it == g_cities.end()) return false;
    const sf::Texture* tex = it->second.tex.get();
    if (!tex) return false;
    // 25% smaller than its two hexes, centered on the middle of the pair (the user's choice, 18/12/2026)
    constexpr float kCityScale = 0.75f;
    sf::Sprite sp(*tex);
    sp.setOrigin((it->second.origin + it->second.second) / 2.f);
    const float k = r / it->second.radius * kCityScale;
    sp.setScale({k, k});
    sp.setPosition((a + b) / 2.f);
    sp.setColor(tint);
    target.draw(sp);
    return true;
}
}  // namespace

void draw_city_hint(sf::RenderTarget& target, const HexLayout& layout, const Board& board, int island, float alpha) {
    const auto it = board.islands.find(island);
    if (it == board.islands.end() || it->second.tiles.empty() || alpha <= 0.f) return;
    const auto& tiles = it->second.tiles;
    const float r = layout.size;
    std::vector<sf::Vector2f> centers{layout.to_screen(tiles[0])};
    if (tiles.size() >= 2) centers.push_back(layout.to_screen(tiles[1]));
    const sf::Vector2f shared = centers.size() == 2 ? (centers[0] + centers[1]) / 2.f : sf::Vector2f{1e9f, 1e9f};
    // at the size of the drawn city (draw_city's kCityScale), around the middle of its hexes
    const sf::Vector2f pivot = centers.size() == 2 ? shared : centers[0];
    const auto shrink = [&](sf::Vector2f p) { return pivot + (p - pivot) * 0.75f; };
    const auto a = static_cast<std::uint8_t>(230.f * std::clamp(alpha, 0.f, 1.f));
    const float dash = r * 0.16f, gap = r * 0.11f, w = std::max(1.5f, r * 0.045f);
    sf::VertexArray quads(sf::PrimitiveType::Triangles);
    const auto segment = [&](sf::Vector2f p, sf::Vector2f q) {  // solid line from p to q, width w
        const sf::Vector2f d = q - p;
        const float len = std::hypot(d.x, d.y);
        if (len <= 0.f) return;
        const sf::Vector2f n{-d.y / len * w / 2.f, d.x / len * w / 2.f};
        const sf::Color c(255, 255, 255, a);
        for (const sf::Vector2f v : {p + n, p - n, q + n, q + n, p - n, q - n}) quads.append(sf::Vertex{v, c});
    };
    for (const sf::Vector2f c : centers)
        for (int k = 0; k < 6; ++k) {
            const auto corner = [&](int i) {
                const float ang = (-90.f + 60.f * static_cast<float>(i % 6)) * 3.14159265f / 180.f;
                return c + sf::Vector2f{std::cos(ang), std::sin(ang)} * (r * 0.97f);
            };
            const sf::Vector2f mid = (corner(k) + corner(k + 1)) / 2.f - shared;
            if (std::hypot(mid.x, mid.y) < r * 0.2f) continue;  // side shared by the two hexes: inside
            const sf::Vector2f p = shrink(corner(k)), q = shrink(corner(k + 1));
            const sf::Vector2f d = q - p;
            const float len = std::hypot(d.x, d.y);
            for (float t = 0.f; t < len; t += dash + gap) segment(p + d * (t / len), p + d * (std::min(t + dash, len) / len));
        }
    target.draw(quads);
}

bool draw_building(sf::RenderTarget& target, const HexLayout& layout, Hex tile, const std::string& kind, float scale,
                   float alpha, float degrees) {
    const auto it = g_building_tex.find(kind);
    if (it == g_building_tex.end() || scale <= 0.f || alpha <= 0.f) return it != g_building_tex.end();
    const float r = layout.size;
    const float side = r * (kind == "metropolis" ? 1.5f : 1.25f) * scale;
    sf::RectangleShape icon({side, side});
    icon.setOrigin({side / 2.f, side / 2.f});
    icon.setPosition(layout.to_screen(tile) + sf::Vector2f{0.f, r * 0.12f});
    icon.setRotation(sf::degrees(degrees));
    icon.setTexture(it->second.get());
    icon.setFillColor(sf::Color(255, 255, 255, static_cast<std::uint8_t>(255.f * std::clamp(alpha, 0.f, 1.f))));
    target.draw(icon);
    return true;
}

void draw_game(sf::RenderTarget& target, const Board& board, const GameView& view,
               const HexLayout& layout, const sf::Font* font, std::optional<Hex> highlight) {
    draw_board(target, board, layout, std::nullopt, false, false);
    {
        std::map<int, int> owners(view.island_owner.begin(), view.island_owner.end());
        draw_island_rims(target, board, layout, owners);
    }
    const float r = layout.size;
    const auto text_size = static_cast<unsigned>(std::max(9.f, r * 0.55f));

    for (const auto& [id, isl] : board.islands) {
        const auto owner_it = view.island_owner.find(id);
        const int owner = owner_it == view.island_owner.end() ? 0 : owner_it->second;
        const auto slots = view.buildings.find(id);
        // The island's Metropolis (the core puts it in slot 0; a hand-made state may put it elsewhere)
        const bool has_metro = slots != view.buildings.end() &&
                               std::ranges::any_of(slots->second, [](const auto& b) { return b && *b == "metropolis"; });
        for (std::size_t i = 0; i < isl.tiles.size(); ++i) {
            const auto c = layout.to_screen(isl.tiles[i]);
            if (owner > 0 && !island_fits(board).count(id)) {  // gradient veil in the owner's color: transparent in the center, denser at the edge
                const auto pc = player_color(owner);
                sf::VertexArray fan(sf::PrimitiveType::TriangleFan, 8);
                fan[0] = {c, sf::Color(pc.r, pc.g, pc.b, 0)};
                for (int k = 0; k <= 6; ++k) {
                    const float a = (-90.f + 60.f * static_cast<float>(k % 6)) * 3.14159265f / 180.f;
                    fan[static_cast<std::size_t>(k) + 1] = {c + sf::Vector2f{std::cos(a), std::sin(a)} * r, sf::Color(pc.r, pc.g, pc.b, 38)};
                }
                target.draw(fan);
            }
        }
        // Spot of the future Metropolis: the city as a white ghost (a building placed there would be crushed by it)
        for (std::size_t i = 0; i < isl.tiles.size(); ++i) {
            const auto c = layout.to_screen(isl.tiles[i]);
            if (slots != view.buildings.end() && i < slots->second.size() && slots->second[i] && *slots->second[i] == "metropolis" &&
                draw_city(target, layout, isl, sf::Color::White))
                continue;  // city on its two hexes
            if (slots != view.buildings.end() && i < slots->second.size() && slots->second[i] && g_building_tex.count(*slots->second[i])) {
                const bool metro = *slots->second[i] == "metropolis";
                const float side = r * (metro ? 1.5f : 1.25f);
                sf::RectangleShape icon({side, side});
                icon.setOrigin({side / 2.f, side / 2.f});
                icon.setPosition(metro ? metropolis_spot(layout, isl) : c + sf::Vector2f{0.f, r * 0.12f});
                icon.setTexture(g_building_tex[*slots->second[i]].get());
                target.draw(icon);
            } else if (font && slots != view.buildings.end() && i < slots->second.size() && slots->second[i])
                label(target, *font, std::string(1, building_letter(*slots->second[i])),
                      c + sf::Vector2f{0.f, r * 0.45f}, text_size, sf::Color::White);
        }
    }

    for (const auto& [id, isl] : board.islands) {  // cornucopias above the veil: starting ones + Apollo markers
        const auto extra = view.extra_prosperity.find(id);
        draw_island_horns(target, board, layout, id, isl.horns + (extra == view.extra_prosperity.end() ? 0 : extra->second), font);
    }

    // hex of an ongoing battle: the shared emblem of both sides instead of the defender's
    const bool land_battle = view.battle && !view.battle->sea_where && view.battle->kind != "sea";
    const std::optional<Hex> sea_battle = view.battle && view.battle->sea_where ? view.battle->sea_where : std::nullopt;
    if (land_battle)
        if (const auto it = board.islands.find(view.battle->island); it != board.islands.end() && !it->second.tiles.empty())
            draw_battle_emblem(target, layout.to_screen(it->second.tiles.front()) + sf::Vector2f{-r * 0.2f, -r * 0.25f}, r,
                               view.battle->attacker, view.battle->defender, false);
    if (sea_battle) draw_battle_emblem(target, layout.to_screen(*sea_battle), r, view.battle->attacker, view.battle->defender, true);

    for (const auto& [id, army] : view.troops) {
        if (land_battle && id == view.battle->island) continue;
        const auto it = board.islands.find(id);
        if (it == board.islands.end() || it->second.tiles.empty()) continue;
        const auto c = layout.to_screen(it->second.tiles.front()) + sf::Vector2f{-r * 0.2f, -r * 0.25f};  // small, in a corner: room is left for buildings
        hover_spots().mark(c, r * 0.36f, army.first);  // player's disconnection logo, if needed (main.cpp)
        draw_army(target, c, r, army.first, army.second, font);
    }

    for (const auto& [pos, fleet] : view.fleets) {
        if (sea_battle && pos == *sea_battle) continue;
        const auto c = layout.to_screen(pos);
        hover_spots().mark(c, r * 0.5f, fleet.first);
        draw_fleet(target, c, r, fleet.first, fleet.second, font);
    }

    if (view.kraken) draw_kraken(target, layout, layout.to_screen(*view.kraken), font, 1.f, 1.f);  // forbidden hex
    for (const auto& f : view.figurines) {  // island figurine: circle with the creature's face, player's ring
        const auto it = board.islands.find(f.island);
        if (it == board.islands.end() || it->second.tiles.empty()) continue;
        sf::Vector2f c = layout.to_screen(it->second.tiles.back()) - sf::Vector2f{0.f, r * 0.35f};
        if (const sf::Texture* tex = art_texture(f.creature)) {
            const float fr = r * 0.36f;
            c += sf::Vector2f{-r * 0.5f, 0.f};  // left of center: the island's army stays visible
            sf::CircleShape back(fr, 48);  // black background: the cut-out illustration no longer lets the island show through
            back.setOrigin({fr, fr});
            back.setPosition(c);
            back.setFillColor(sf::Color(12, 10, 10));
            target.draw(back);
            sf::CircleShape face(fr, 48);
            face.setOrigin({fr, fr});
            face.setPosition(c);
            face.setTexture(tex);
            // the top of the illustration, square: that is where the head is (framing from tools/prepare_art.py)
            const int w = static_cast<int>(tex->getSize().x);
            face.setTextureRect(sf::IntRect({w / 8, 0}, {w * 3 / 4, w * 3 / 4}));
            face.setOutlineColor(player_color(f.player));
            face.setOutlineThickness(std::max(2.f, r * 0.07f));
            target.draw(face);
        } else if (font) {
            label(target, *font, f.creature.substr(0, 1) == "m" ? f.creature.substr(0, 2) : f.creature.substr(0, 1), c, text_size,
                  {255, 120, 120});
        }
    }
    if (view.battle) {  // battle: red outline on the location
        if (view.battle->sea_where) {
            hexagon(target, layout.to_screen(*view.battle->sea_where), r, sf::Color::Transparent, {255, 60, 60}, -3.f);
        } else if (const auto it = board.islands.find(view.battle->island); it != board.islands.end()) {
            for (const auto& tile : it->second.tiles)
                hexagon(target, layout.to_screen(tile), r, sf::Color::Transparent, {255, 60, 60}, -3.f);
        }
    }
    if (highlight) hexagon(target, layout.to_screen(*highlight), r, sf::Color::Transparent, sf::Color::White, -2.5f);
}

}  // namespace iraklia
