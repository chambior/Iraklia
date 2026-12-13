// Planche de contrôle des nombres : dessine hors écran des vues 1920x1080 telles que le client les montre
// panneau F1 replié (piste à gauche sur 30 % de la largeur, plateau à droite, pas de journal), découpe chaque
// emplacement où un nombre s'affiche et assemble les vignettes, agrandies, en une seule image.
//
//   build\bin\Release\number_sheet.exe server/src/iraklia/maps/5p.json planche.png
//
// À lancer depuis la racine du dépôt (illustrations : client/assets/art, polices : client/assets/fonts).
// Outil de développement : pas un test ctest.

// Les fonctions internes de la piste (géométrie, case d'enchère) sont dans un espace de noms anonyme :
// on compile track_view.cpp dans cette unité pour s'en servir telles quelles.
#include "../src/track_view.cpp"

#include <cstdio>
#include <fstream>
#include <map>
#include <functional>
#include <string>
#include <vector>

using namespace iraklia;

namespace {

constexpr unsigned kW = 1920, kH = 1080;
constexpr float kTrackW = 576.f;  // main.cpp : clamp(30 % de la largeur, 480, 680), panneau replié (x = 0)
constexpr float kEndBar = 52.f;   // main.cpp : bandeau « Fin de tour » sous le plateau
const sf::FloatRect kArea({0.f, 0.f}, {kTrackW, static_cast<float>(kH)});  // journal replié : toute la hauteur

sf::Font g_digits, g_label_font;

struct Tile { sf::Image img; std::string caption; unsigned scale = 3; };
struct Line { std::string label; std::vector<Tile> tiles; };
struct Section { std::string title; std::string note; std::vector<Line> lines; };

sf::Image crop(const sf::Image& frame, sf::Vector2f center, sf::Vector2f size) {
    const int w = static_cast<int>(std::ceil(size.x)), h = static_cast<int>(std::ceil(size.y));
    const int x = static_cast<int>(std::round(center.x - size.x / 2.f)), y = static_cast<int>(std::round(center.y - size.y / 2.f));
    sf::Image out({static_cast<unsigned>(w), static_cast<unsigned>(h)}, sf::Color::Black);
    (void)out.copy(frame, {0, 0}, sf::IntRect({x, y}, {w, h}));
    return out;
}
sf::Image crop_rect(const sf::Image& frame, sf::FloatRect r) { return crop(frame, r.position + r.size / 2.f, r.size); }

// Une vue : la piste (et le plateau si `board`) dessinés comme dans main.cpp.
sf::Image render(const GameView& v, int seat, bool can_bid, const std::optional<std::string>& plus10_god, int plus_tens,
                 std::optional<int> income, const Board* board, const HexLayout* layout,
                 const std::function<void(sf::RenderTarget&)>& extra = {}) {
    sf::RenderTexture rt({kW, kH});
    rt.clear(sf::Color(18, 52, 86));
    if (board) draw_game(rt, *board, v, *layout, &g_digits);
    draw_track(rt, v, seat, kArea, &g_digits, can_bid, std::nullopt, plus10_god, std::nullopt, income, plus_tens);
    if (extra) extra(rt);
    rt.display();
    return rt.getTexture().copyToImage();
}

GameView base_view(int seat) {
    GameView v;
    v.cycle = 1;
    v.phase = "offerings";
    for (int p = 1; p <= 5; ++p) v.players.push_back({p, p == seat ? std::optional<int>(99) : std::nullopt, 0, 0, 0});
    v.gods_visible = {"zeus", "athena", "poseidon", "ares"};
    v.turn_order = {1, 2, 3, 4, 5};
    v.bid_cursor = seat - 1;
    v.creature_track = {std::string("pegasus"), std::string("chimera"), std::string("siren")};
    v.creature_draw = 5;
    return v;
}

// --- Composition ---------------------------------------------------------------------------------

constexpr unsigned kMargin = 16, kGap = 10, kCaptionH = 18, kLineLabelW = 200, kTitleH = 34, kNoteH = 20;

sf::Vector2u section_size(const Section& s) {
    unsigned w = 0, h = kTitleH + (s.note.empty() ? 0 : kNoteH);
    for (const auto& l : s.lines) {
        unsigned lw = kLineLabelW, lh = 0;
        for (const auto& t : l.tiles) {
            lw += t.img.getSize().x * t.scale + kGap;
            lh = std::max(lh, t.img.getSize().y * t.scale + kCaptionH);
        }
        w = std::max(w, lw);
        h += lh + kGap;
    }
    return {w + 2 * kMargin, h + kMargin};
}

void put_text(sf::RenderTarget& t, const std::string& s, sf::Vector2f pos, unsigned size, sf::Color c) {
    sf::Text txt(g_label_font, sf::String::fromUtf8(s.begin(), s.end()), size);
    txt.setFillColor(c);
    txt.setPosition(pos);
    t.draw(txt);
}

sf::Image draw_section(const Section& s, unsigned width) {
    const auto size = section_size(s);
    sf::RenderTexture rt({width, size.y});
    rt.clear(sf::Color(28, 24, 22));
    put_text(rt, s.title, {static_cast<float>(kMargin), 6.f}, 20, sf::Color(240, 210, 120));
    float y = kTitleH;
    if (!s.note.empty()) { put_text(rt, s.note, {static_cast<float>(kMargin), y - 4.f}, 13, sf::Color(190, 180, 160)); y += kNoteH; }
    for (const auto& l : s.lines) {
        float x = static_cast<float>(kMargin + kLineLabelW), lh = 0.f;
        for (const auto& t : l.tiles) lh = std::max(lh, static_cast<float>(t.img.getSize().y * t.scale + kCaptionH));
        put_text(rt, l.label, {static_cast<float>(kMargin), y + 4.f}, 14, sf::Color(220, 220, 220));
        for (const auto& t : l.tiles) {
            const sf::Texture tex(t.img);
            sf::Sprite sp(tex);
            sp.setScale({static_cast<float>(t.scale), static_cast<float>(t.scale)});
            sp.setPosition({x, y});
            rt.draw(sp);
            const float tw = static_cast<float>(t.img.getSize().x * t.scale);
            sf::RectangleShape frame({tw, static_cast<float>(t.img.getSize().y * t.scale)});  // cadre fin : bord de la vignette
            frame.setPosition({x, y});
            frame.setFillColor(sf::Color::Transparent);
            frame.setOutlineColor(sf::Color(70, 70, 70));
            frame.setOutlineThickness(1.f);
            rt.draw(frame);
            put_text(rt, t.caption, {x + 2.f, y + static_cast<float>(t.img.getSize().y * t.scale) + 1.f}, 12, sf::Color(170, 170, 170));
            x += tw + kGap;
        }
        y += lh + kGap;
    }
    rt.display();
    return rt.getTexture().copyToImage();
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage : number_sheet <carte.json> <sortie.png>\n"); return 2; }
    std::ifstream in(argv[1]);
    if (!in) { std::fprintf(stderr, "carte introuvable : %s\n", argv[1]); return 1; }
    const Board board = board_from_json(nlohmann::json::parse(in));
    if (!g_label_font.openFromFile("C:/Windows/Fonts/segoeui.ttf") && !g_label_font.openFromFile("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf")) {
        std::fprintf(stderr, "police système introuvable\n");
        return 1;
    }
    // Police des nombres : celle du client (DejaVu Sans Bold), ou --font <ttf> pour en essayer une autre.
    if (!g_digits.openFromFile("client/assets/fonts/DejaVuSansMono-Bold.ttf")) g_digits = g_label_font;
    for (int i = 3; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--font" && !g_digits.openFromFile(argv[++i])) { std::fprintf(stderr, "police illisible : %s\n", argv[i]); return 1; }
    // --nudge-x <px> : décale tous les nombres (avant l'arrondi au pixel), pour comparer des planches.
    for (int i = 3; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--nudge-x") g_number_nudge.x = std::stof(argv[++i]);
    // Autres méthodes, pour comparer : --mass (centre de masse de l'encre), --round (arrondi au pixel),
    // --font-only (la chasse de la police, rien de mesuré).
    for (int i = 3; i < argc; ++i) {
        if (std::string(argv[i]) == "--mass") g_number_edges = false;
        if (std::string(argv[i]) == "--round") g_number_subpixel = false;
        if (std::string(argv[i]) == "--font-only") g_number_font = true;
        if (std::string(argv[i]) == "--multi-bonus" && i + 1 < argc) g_number_multi_bonus = static_cast<unsigned>(std::stoi(argv[i + 1]));
        if (std::string(argv[i]) == "--spacing" && i + 1 < argc) g_number_spacing = std::stof(argv[i + 1]);
    }
    sf::Font text_font, title_font;  // comme main.cpp : Marcellus pour les mots, Cinzel pour les titres
    if (text_font.openFromFile("client/assets/fonts/Marcellus-Regular.ttf")) set_text_font(&text_font);
    if (title_font.openFromFile("client/assets/fonts/Cinzel.ttf")) set_title_font(&title_font);
    set_art_dir("client/assets/art");
    set_terrain_dir("client/assets/art");

    // --measure : au lieu de la planche, l'écart (en pixels) entre le centre de chaque case d'enchère et
    // le nombre qui y est écrit (boîte de l'encre, puis centre de masse de l'encre), pour 1 à 29.
    for (int i = 3; i < argc; ++i)
        if (std::string(argv[i]) == "--measure") {
            const Geo g = geometry(kArea);
            double sum_box = 0, sum_mass = 0, worst = 0;
            for (int n = 1; n <= 29; ++n) {
                const int col = n - 10 * bid_tens(n);
                const sf::Vector2f c = cell_center(g, 0, col);
                // L'anneau de la case (rouge pur, intérieur vide) et le nombre (vert pur) dans la même image :
                // le centre de référence est celui de l'anneau tel qu'il est tramé, pas son centre théorique.
                sf::RenderTexture rt({kW, kH});
                rt.clear(sf::Color::Transparent);
                disc(rt, c, g.cell_r, sf::Color::Transparent, sf::Color::Red, 2.f);
                text(rt, &g_digits, std::to_string(n), c, 14, sf::Color::Green);
                rt.display();
                const sf::Image img = rt.getTexture().copyToImage();
                double mx = 0, my = 0, m = 0, rx = 0, ry = 0, rm = 0;
                int y0 = 1 << 30, y1 = -1;
                std::map<unsigned, double> column;  // encre la plus forte de chaque colonne (bords au sous-pixel)
                for (unsigned y = static_cast<unsigned>(c.y - 20); y < static_cast<unsigned>(c.y + 20); ++y)
                    for (unsigned x = static_cast<unsigned>(c.x - 20); x < static_cast<unsigned>(c.x + 20); ++x) {
                        const auto p = img.getPixel({x, y});
                        if (p.r) { rx += (x + 0.5) * p.r; ry += (y + 0.5) * p.r; rm += p.r; }  // anneau : centre de masse
                        const auto a = p.g;
                        if (a == 0) continue;
                        mx += (x + 0.5) * a; my += (y + 0.5) * a; m += a;
                        column[x] = std::max(column[x], static_cast<double>(a));
                        if (a > 96) { y0 = std::min<int>(y0, y); y1 = std::max<int>(y1, y); }
                    }
                const double ox = rx / rm, oy = ry / rm;  // centre de l'anneau tramé
                if (n == 1) std::printf("anneau tramé : (%+5.2f, %+5.2f) du centre théorique\n", ox - c.x, oy - c.y);
                // bords : la colonne extrême comptée pour la part de pixel qu'elle couvre (comme number_text.hpp)
                const double left = column.begin()->first + 1.0 - column.begin()->second / 255.0;
                const double right = column.rbegin()->first + column.rbegin()->second / 255.0;
                const double bx = (left + right) / 2.0 - ox, by = (y0 + y1 + 1) / 2.0 - oy;
                const double cx = mx / m - ox, cy = my / m - oy;
                std::printf("%2d  boite (%+5.2f, %+5.2f)  masse (%+5.2f, %+5.2f)\n", n, bx, by, cx, cy);
                sum_box += std::hypot(bx, by); sum_mass += std::hypot(cx, cy); worst = std::max(worst, std::hypot(cx, cy));
            }
            std::printf("moyenne : boite %.2f px, masse %.2f px ; pire masse %.2f px\n", sum_box / 29, sum_mass / 29, worst);
            return 0;
        }

    HexLayout layout = HexLayout::fit(board, {kW - kTrackW, kH - kEndBar}, 64.f);  // main.cpp : refit()
    layout.origin.x += kTrackW;

    constexpr int seat = 3;
    const Geo g = geometry(kArea);
    const auto rows = row_gods(base_view(seat));
    const float cell_tile = std::ceil(g.cell_r * 2.f + 10.f);  // case + son anneau, avec un peu de fond
    const float pawn_tile = std::ceil(g.cell_r * 1.3f * 2.f + 8.f);
    std::vector<Section> sections;

    // 1. Cases d'enchère, mode normal : c'est à nous de miser, 0 Prêtre. Dizaines 1-10, puis case « +10 »
    //    armée une ou deux fois sur la ligne (11-20, 21-30).
    {
        Section s{"Cases d'enchère — mode normal (à vous de miser, 0 Prêtre)", "Chaque ligne : un dieu, une dizaine ; la dernière vignette est la case « +10 »."};
        for (int tens = 0; tens <= 2; ++tens) {
            const GameView v = base_view(seat);
            for (int r = 0; r < 4; ++r) {
                const auto frame = render(v, seat, true, tens ? std::optional<std::string>(rows[static_cast<std::size_t>(r)]) : std::nullopt, tens, std::nullopt, nullptr, nullptr);
                Line l{std::string(god_name(rows[static_cast<std::size_t>(r)])) + " " + std::to_string(10 * tens + 1) + "-" + std::to_string(10 * tens + 10), {}};
                for (int col = 1; col <= kTrackLevels + 1; ++col)
                    l.tiles.push_back({crop(frame, cell_center(g, r, col), {cell_tile, cell_tile}),
                                       col <= kTrackLevels ? std::to_string(10 * tens + col) : "+10"});
                s.lines.push_back(std::move(l));
            }
        }
        sections.push_back(std::move(s));
    }
    // 2. Cases d'enchère, teinte de réduction (Prêtres) : le dessin de la case avec l'intérieur violet,
    //    pour chaque nombre (en partie, une case violette affiche toujours 1 : il reste 1 PO à payer).
    {
        Section s{"Cases d'enchère — teinte de réduction des Prêtres", "En partie une case violette affiche toujours 1 (les Prêtres laissent 1 PO) ; ici, tous les nombres pour le centrage."};
        GameView v = base_view(seat);
        v.gods_visible.clear();  // aucune case dessinée par la piste : on les dessine nous-mêmes, mêmes positions
        for (int tens = 0; tens <= 2; ++tens)
            for (int r = 0; r < 4; ++r) {
                const auto frame = render(v, seat, true, std::nullopt, 1, std::nullopt, nullptr, nullptr, [&](sf::RenderTarget& t) {
                    for (int col = 1; col <= kTrackLevels; ++col)
                        bid_cell(t, &g_digits, cell_center(g, r, col), g.cell_r, 10 * tens + col, true, true, sf::Color(105, 82, 58), false);
                });
                Line l{std::string(god_name(rows[static_cast<std::size_t>(r)])) + " " + std::to_string(10 * tens + 1) + "-" + std::to_string(10 * tens + 10), {}};
                for (int col = 1; col <= kTrackLevels; ++col)
                    l.tiles.push_back({crop(frame, cell_center(g, r, col), {cell_tile, cell_tile}), std::to_string(10 * tens + col)});
                s.lines.push_back(std::move(l));
            }
        sections.push_back(std::move(s));
    }
    // 3. Pion d'un joueur posé (mise 1 à 29) : un pion par dieu, une couleur de joueur par ligne ; au-delà de 10,
    //    le marqueur « +10 » / « +20 » sur la dernière case.
    // 4. Pion fantôme d'un joueur délogé (même chose, translucide).
    for (const bool ghost : {false, true}) {
        Section s{ghost ? "Cases d'enchère — pion fantôme (joueur délogé)" : "Cases d'enchère — un joueur posé dessus",
                  "Mises 1 à 29 ; à partir de 11, la vignette suivante montre le marqueur de dizaines sur la case « +10 »."};
        for (int r = 0; r < 4; ++r) {
            const int player = r + 1;
            for (int tens = 0; tens <= 2; ++tens) {
                Line l{std::string(god_name(rows[static_cast<std::size_t>(r)])) + " (joueur " + std::to_string(player) + ") " +
                           std::to_string(10 * tens + 1) + "-" + std::to_string(std::min(29, 10 * tens + 10)), {}};
                for (int n = 10 * tens + 1; n <= std::min(29, 10 * tens + 10); ++n) {
                    GameView v = base_view(seat);
                    if (ghost) { v.displaced = std::pair{player, rows[static_cast<std::size_t>(r)]}; v.displaced_amount = n; }
                    else v.bids[rows[static_cast<std::size_t>(r)]] = {player, n};
                    const auto frame = render(v, seat, false, std::nullopt, 1, std::nullopt, nullptr, nullptr);
                    l.tiles.push_back({crop(frame, cell_center(g, r, n - 10 * bid_tens(n)), {pawn_tile, pawn_tile}), std::to_string(n)});
                    if (n > 10 && n % 10 == 1)  // marqueur de dizaines : une vignette par dizaine suffit
                        l.tiles.push_back({crop(frame, cell_center(g, r, kTrackLevels + 1), {pawn_tile, pawn_tile}), "+" + std::to_string(10 * bid_tens(n))});
                }
                s.lines.push_back(std::move(l));
            }
        }
        sections.push_back(std::move(s));
    }
    // 5. Nombres 1 à 9 ailleurs sur la piste.
    {
        Section s{"Piste — autres nombres, de 1 à 9", "Ordre du tour, Apollon, piles, Prêtres et Philosophes des adversaires, réserve du joueur."};
        Line order1{"Ordre, place 1", {}}, order3{"Ordre, place 3", {}}, order5{"Ordre, place 5", {}};
        Line apollo1{"Apollon, case 1", {}}, apollo4{"Apollon, case 4", {}};
        Line draw{"Pioche", {}}, discard{"Défausse", {}};
        Line others{"Adversaire 1", {}};
        std::array<Line, 7> reserve = {Line{"Réserve : PO", {}}, Line{"Réserve : revenu", {}}, Line{"Réserve : flottes", {}}, Line{"Réserve : troupes", {}},
                                       Line{"Réserve : Prêtres", {}}, Line{"Réserve : Philos.", {}}, Line{"Réserve : Temples", {}}};
        const float slot_w = (kArea.size.x - 16.f) / 6.f;
        for (int n = 1; n <= 9; ++n) {
            GameView v = base_view(seat);
            v.turn_order = {n, n, n, n, n};
            v.apollo_order = {n, n, n, n};
            v.creature_draw = n;
            v.creature_discard.assign(static_cast<std::size_t>(n), "pegasus");
            for (auto& p : v.players) { p.priests = n; p.philosophers = n; }
            v.players[static_cast<std::size_t>(seat - 1)].gold = n;
            v.fleets[{90, 90}] = {seat, 8 - std::min(n, 8)};  // hors carte : seule la réserve compte
            v.troops[900] = {seat, 8 - std::min(n, 8)};
            for (int k = 0; k < n; ++k) { v.island_owner[1000 + k] = seat; v.buildings[1000 + k] = {std::string("temple")}; }
            v.bid_cursor = -1;  // personne ne mise : pas de case « à vous » en surbrillance
            const auto frame = render(v, seat, false, std::nullopt, 1, n, nullptr, nullptr);
            const std::string c = std::to_string(n);
            const float step = (g.card_h - 28.f) / 4.f;
            order1.tiles.push_back({crop(frame, {g.order_x, g.cards_y + 14.f}, {34.f, 34.f}), c});
            order3.tiles.push_back({crop(frame, {g.order_x, g.cards_y + 14.f + 2.f * step}, {34.f, 34.f}), c});
            order5.tiles.push_back({crop(frame, {g.order_x, g.cards_y + 14.f + 4.f * step}, {34.f, 34.f}), c});
            const float ar = apollo_radius(g) * 2.f + 8.f;
            apollo1.tiles.push_back({crop(frame, apollo_center(g, v, 0), {ar, ar}), c});
            apollo4.tiles.push_back({crop(frame, apollo_center(g, v, 3), {ar, ar}), c});
            draw.tiles.push_back({crop_rect(frame, {draw_pile_rect(g).position, {84.f, 24.f}}), c, 2});
            discard.tiles.push_back({crop_rect(frame, {discard_pile_rect(g).position, {84.f, 24.f}}), c, 2});
            others.tiles.push_back({crop_rect(frame, {{kArea.position.x + 8.f, g.reserve_y - 30.f}, {(kArea.size.x - 16.f) / 4.f, 26.f}}), c, 2});
            for (std::size_t i = 0; i < 6; ++i) {
                const std::size_t line = i == 0 ? 0 : i + 1;
                reserve[line].tiles.push_back({crop_rect(frame, {{kArea.position.x + 8.f + static_cast<float>(i) * slot_w, g.reserve_y}, {slot_w, 52.f}}), c, 2});
            }
            reserve[1].tiles.push_back({crop_rect(frame, {{kArea.position.x + 8.f + 40.f, g.reserve_y + 26.f}, {50.f, 26.f}}), c, 3});
        }
        // Apollon vide : les numéros des cases (1 à 4), dans une vue à part
        Line apollo_empty{"Apollon vide", {}};
        {
            GameView v = base_view(seat);
            const auto frame = render(v, seat, true, std::nullopt, 1, std::nullopt, nullptr, nullptr);
            const float ar = apollo_radius(g) * 2.f + 8.f;
            for (int i = 0; i < apollo_slots(v); ++i) apollo_empty.tiles.push_back({crop(frame, apollo_center(g, v, i), {ar, ar}), std::to_string(i + 1)});
        }
        for (auto* l : {&order1, &order3, &order5, &apollo1, &apollo4, &apollo_empty, &draw, &discard, &others}) s.lines.push_back(std::move(*l));
        for (auto& l : reserve) s.lines.push_back(std::move(l));
        sections.push_back(std::move(s));
    }
    // 6. Plateau : effectifs des troupes (chaque île), des flottes (une case de mer sur quatre), cornes (4 à 9).
    {
        Section s{"Plateau — effectifs et cornes, de 1 à 9", "Troupes : pastille de chaque île ; flottes : une case de mer sur quatre ; cornes : le nombre ne s'affiche qu'à partir de 4."};
        std::vector<Hex> seas;
        int k = 0;
        for (const auto& t : board.tiles) if (!t.land && k++ % 4 == 0) seas.push_back(t.pos);
        std::map<int, Line> troop_lines, horn_lines;
        std::vector<Line> fleet_lines(seas.size());
        const float r = layout.size;
        for (int n = 1; n <= 9; ++n) {
            GameView v = base_view(seat);
            int p = 0;
            for (const auto& [id, isl] : board.islands) {
                v.island_owner[id] = p % 5 + 1;
                v.troops[id] = {p % 5 + 1, n};
                v.extra_prosperity[id] = std::max(0, n - isl.horns);
                ++p;
            }
            for (std::size_t i = 0; i < seas.size(); ++i) v.fleets[seas[i]] = {static_cast<int>(i % 5) + 1, n};
            const auto frame = render(v, seat, false, std::nullopt, 1, std::nullopt, &board, &layout);
            const std::string c = std::to_string(n);
            for (const auto& [id, isl] : board.islands) {
                const auto troop = layout.to_screen(isl.tiles.front()) + sf::Vector2f{-r * 0.2f, -r * 0.25f} + sf::Vector2f{r * 0.3f, r * 0.3f};
                auto& tl = troop_lines[id];
                tl.label = "Troupes, île " + std::to_string(id);
                tl.tiles.push_back({crop(frame, troop, {r * 0.6f, r * 0.6f}), c, 4});
                if (n >= 4) {
                    const auto horn = layout.to_screen(isl.tiles.size() > 1 ? isl.tiles.back() : isl.tiles.front()) + sf::Vector2f{r * 0.45f, -r * 0.45f};
                    auto& hl = horn_lines[id];
                    hl.label = "Cornes, île " + std::to_string(id);
                    hl.tiles.push_back({crop(frame, horn, {r * 0.7f, r * 0.7f}), c, 4});
                }
            }
            for (std::size_t i = 0; i < seas.size(); ++i) {
                fleet_lines[i].label = "Flotte (" + std::to_string(seas[i].x) + "," + std::to_string(seas[i].y) + ")";
                fleet_lines[i].tiles.push_back({crop(frame, layout.to_screen(seas[i]) + sf::Vector2f{r * 0.38f, r * 0.38f}, {r * 0.66f, r * 0.66f}), c, 4});
            }
        }
        for (auto& [id, l] : troop_lines) s.lines.push_back(std::move(l));
        for (auto& l : fleet_lines) s.lines.push_back(std::move(l));
        for (auto& [id, l] : horn_lines) s.lines.push_back(std::move(l));
        sections.push_back(std::move(s));
    }

    // Assemblage : les sections l'une sous l'autre, à la largeur de la plus large.
    unsigned width = 0, height = 0;
    for (const auto& s : sections) { const auto sz = section_size(s); width = std::max(width, sz.x); height += sz.y; }
    sf::Image sheet({width, height}, sf::Color(28, 24, 22));
    // Chaque section est aussi écrite seule (<sortie>-1.png, -2.png…) : la planche entière est très haute.
    const std::string out = argv[2];
    const std::string stem = out.size() > 4 && out.ends_with(".png") ? out.substr(0, out.size() - 4) : out;
    unsigned y = 0;
    int index = 0;
    for (const auto& s : sections) {
        const auto img = draw_section(s, width);
        (void)sheet.copy(img, {0, y});
        y += img.getSize().y;
        const std::string part = stem + "-" + std::to_string(++index) + ".png";
        if (!img.saveToFile(part)) { std::fprintf(stderr, "écriture impossible : %s\n", part.c_str()); return 1; }
        std::printf("%s : %ux%u\n", part.c_str(), img.getSize().x, img.getSize().y);
    }
    if (!sheet.saveToFile(out)) { std::fprintf(stderr, "écriture impossible : %s\n", out.c_str()); return 1; }
    std::printf("%s : %ux%u\n", out.c_str(), width, height);
    return 0;
}
