#include "actions.hpp"
#include "audio.hpp"
#include "quotes.hpp"
#include "board_view.hpp"
#include "console.hpp"
#include <iraklia/prices.hpp>
#include "creature_info.hpp"
#include "game_view.hpp"
#include "hover_info.hpp"
#include "net.hpp"
#include "pathfinding.hpp"
#include "server_url.hpp"
#include "notify.hpp"
#include "toasts.hpp"
#include "track_view.hpp"

#include <SFML/Graphics.hpp>
#include <SFML/OpenGL.hpp>
#include <imgui-SFML.h>
#include <imgui.h>
#include <imgui_internal.h>  // GImGui->HoveredId : son du survol des boutons

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <string>
#include <vector>

#ifndef IRAKLIA_VERSION  // client/CMakeLists.txt: -DIRAKLIA_VERSION=1.2.3 (empty: development version)
#define IRAKLIA_VERSION ""
#endif

namespace {

constexpr unsigned kWidth = 1700, kHeight = 900;
constexpr float kPanelW = 340.f;  // largeur du panneau latéral (px)
constexpr float kTrackMin = 480.f;  // largeur minimale de la piste des offrandes (px) ; elle grandit avec la fenêtre
constexpr float kLogH = 150.f;    // hauteur du journal (px)
// Petite icône de bâtiment (port, fortress, temple, university, metropolis) dans une fenêtre ImGui ; renvoie faux sans image.
bool building_icon(const std::string& kind, float size = 22.f, bool same_line = true) {
    const auto* tex = iraklia::art_texture("building_" + kind);
    if (!tex) return false;
    ImGui::Image(*tex, {size, size});
    if (same_line) ImGui::SameLine();
    return true;
}

constexpr float kEndBar = 52.f;  // bandeau sous le plateau pour « Fin de tour » (px)
constexpr float kTurnButtonW = 220.f, kTurnButtonH = 36.f;  // boutons du tour empilés, et « Historique »

// Mode hors-ligne : charge une carte JSON et l'enregistre en PNG (vérification visuelle, CI).
int screenshot(const std::string& board_path, const std::string& out_path,
               const std::optional<std::string>& state_path, float perspective = 0.f) {
    try {
        std::ifstream in(board_path);
        if (!in) { std::fprintf(stderr, "carte introuvable : %s\n", board_path.c_str()); return 1; }
        const auto board = iraklia::board_from_json(nlohmann::json::parse(in));
        sf::RenderTexture rt({kWidth, kHeight});
        rt.clear(sf::Color(18, 52, 86));
        const sf::Vector2f area{static_cast<float>(kWidth), static_cast<float>(kHeight)};
        const auto layout = iraklia::HexLayout::fit(board, area, 64.f);
        for (const char* dir : {"client/assets/art", "assets/art", "../client/assets/art", "../../client/assets/art", "../../../client/assets/art"})
            if (std::filesystem::exists(dir)) { iraklia::set_art_dir(dir); iraklia::set_terrain_dir(dir); break; }
        if (state_path) {
            std::ifstream sin(*state_path);
            if (!sin) { std::fprintf(stderr, "état introuvable : %s\n", state_path->c_str()); return 1; }
            const auto view = iraklia::game_view_from_json(nlohmann::json::parse(sin));
            sf::Font font;
            const bool have_font = font.openFromFile("client/assets/fonts/CourierPrime-Bold.ttf") ||  // police des nombres du client
                                   font.openFromFile("C:/Windows/Fonts/segoeui.ttf") ||
                                   font.openFromFile("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
            iraklia::draw_game(rt, board, view, layout, have_font ? &font : nullptr);
        } else {  // configuration de départ de la carte, dessinée comme en partie
            iraklia::GameView view;
            for (const auto& [id, isl] : board.islands) if (isl.owner > 0) view.island_owner[id] = isl.owner;
            for (const auto& arm : board.armies) view.troops[arm.island] = {arm.player, 1};
            for (const auto& f : board.fleets) ++view.fleets[f.pos].second, view.fleets[f.pos].first = f.player;
            sf::Font font;
            const bool have_font = font.openFromFile("client/assets/fonts/CourierPrime-Bold.ttf") ||  // police des nombres du client
                                   font.openFromFile("C:/Windows/Fonts/segoeui.ttf") ||
                                   font.openFromFile("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
            iraklia::draw_game(rt, board, view, layout, have_font ? &font : nullptr);
        }
        rt.display();
        if (perspective > 0.f) {  // aperçu : l'image du plateau est déformée en perspective (haut plus étroit, plus lointain)
            sf::RenderTexture out({kWidth, kHeight});
            out.clear(sf::Color(8, 20, 38));
            constexpr int kN = 48;
            const float W = static_cast<float>(kWidth), H = static_cast<float>(kHeight);
            const auto warp = [&](float x, float y) {  // x, y dans [0,1] -> position de destination dans [0,1]
                const float w = 1.f + perspective * (1.f - y);
                const float top = 1.f - 1.f / (1.f + perspective);
                const float yy = (1.f - (1.f - y) / w - top) / (1.f - top);
                return sf::Vector2f{0.5f + (x - 0.5f) / w, yy};
            };
            sf::VertexArray mesh(sf::PrimitiveType::Triangles);
            for (int i = 0; i < kN; ++i)
                for (int j = 0; j < kN; ++j) {
                    const float x0 = static_cast<float>(i) / kN, x1 = static_cast<float>(i + 1) / kN;
                    const float y0 = static_cast<float>(j) / kN, y1 = static_cast<float>(j + 1) / kN;
                    const auto v = [&](float x, float y) { const auto d = warp(x, y); return sf::Vertex{{d.x * W, d.y * H}, sf::Color::White, {x * W, y * H}}; };
                    for (const auto& q : {v(x0, y0), v(x1, y0), v(x0, y1), v(x1, y0), v(x1, y1), v(x0, y1)}) mesh.append(q);
                }
            out.draw(mesh, sf::RenderStates(&rt.getTexture()));
            out.display();
            return out.getTexture().copyToImage().saveToFile(out_path) ? 0 : 1;
        }
        return rt.getTexture().copyToImage().saveToFile(out_path) ? 0 : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "erreur : %s\n", e.what());
        return 1;
    }
}

}  // namespace

namespace {

namespace act = iraklia::actions;
namespace proto = iraklia::protocol;
using nlohmann::json;

const char* kSessionFile = "iraklia-session.json";

struct Saved { std::string url = "ws://127.0.0.1:39039", room = "salle", name, token; };

Saved load_saved() {
    Saved s;
    try {
        std::ifstream in(kSessionFile);
        if (in) {
            const auto j = json::parse(in);
            s.url = j.value("url", s.url); s.room = j.value("room", s.room);
            s.name = j.value("name", s.name); s.token = j.value("token", s.token);
        }
    } catch (const std::exception&) {}
    return s;
}

void save(const Saved& s) {
    std::ofstream out(kSessionFile);
    out << json{{"url", s.url}, {"room", s.room}, {"name", s.name}, {"token", s.token}}.dump(1);
}

// Réglages du joueur (à part de la session : une arrivée automatique ne doit pas les effacer).
const char* kPrefsFile = "iraklia-prefs.json";
struct Prefs {
    bool persistent_toasts = true;  // toasts persistants (façon Civilization 5), par défaut
    bool ingot_horns = false;       // cornes d'abondance dessinées en lingots d'or (menu F1)
    bool city_warning = false;      // menu Construire : prévenir d'une case de la future Métropole (Affichage)
    bool classic_theme = false;     // fenêtres dans l'ancien thème gris (1.0.6) au lieu du thème Iraklia
    bool fullscreen = false;        // plein écran (F11 ou menu F1), repris au lancement
    std::string monitor;            // écran du plein écran (iraklia::Monitor::id) ; vide : celui de la fenêtre
    float master_volume = 0.8f;     // sons (1.0.6) : volume général et par catégorie (menu F1)
    bool gameboy_sounds = false;    // jeu de sons « Gameboy » (les premiers sons, synthétiques) au lieu des vrais
    std::map<std::string, float> sound_volumes;  // volume propre de chaque son, s'il diffère du défaut (snd::default_sound_volume)
    std::map<std::string, bool> sound_enabled;   // son actif ou coupé, s'il diffère du défaut (snd::on_by_default)
    bool quotes = true;             // citation dans un toast à l'achat d'un prêtre ou d'un philosophe (menu F1)
    std::array<float, iraklia::snd::kCategories> volumes = iraklia::snd::kCategoryDefaults;
};

Prefs load_prefs() {
    Prefs p;
    try {
        std::ifstream in(kPrefsFile);
        if (in) {
            const auto j = json::parse(in);
            p.persistent_toasts = j.value("persistent_toasts", p.persistent_toasts);
            p.ingot_horns = j.value("ingot_horns", p.ingot_horns);
            p.city_warning = j.value("city_warning", p.city_warning);
            p.classic_theme = j.value("classic_theme", p.classic_theme);
            p.fullscreen = j.value("fullscreen", p.fullscreen);
            p.monitor = j.value("monitor", p.monitor);
            p.master_volume = j.value("master_volume", p.master_volume);
            p.gameboy_sounds = j.value("gameboy_sounds", p.gameboy_sounds);
            p.quotes = j.value("quotes", p.quotes);
            if (j.contains("sound_volumes") && j["sound_volumes"].is_object())
                for (const auto& [id, v] : j["sound_volumes"].items()) if (v.is_number()) p.sound_volumes[id] = v.get<float>();
            if (j.contains("sound_enabled") && j["sound_enabled"].is_object())
                for (const auto& [id, v] : j["sound_enabled"].items()) if (v.is_boolean()) p.sound_enabled[id] = v.get<bool>();
            if (j.contains("volumes") && j["volumes"].is_object())
                for (int c = 0; c < iraklia::snd::kCategories; ++c)
                    p.volumes[static_cast<std::size_t>(c)] = j["volumes"].value(iraklia::snd::kCategoryNames[static_cast<std::size_t>(c)], p.volumes[static_cast<std::size_t>(c)]);
        }
    } catch (const std::exception&) {}
    return p;
}

void save_prefs(const Prefs& p) {
    std::ofstream out(kPrefsFile);
    json volumes = json::object(), sound_volumes = json::object();
    for (const auto& [id, v] : p.sound_volumes) if (v != iraklia::snd::default_sound_volume(id)) sound_volumes[id] = v;
    json sound_enabled = json::object();
    for (const auto& [id, on] : p.sound_enabled) if (on != iraklia::snd::on_by_default(id)) sound_enabled[id] = on;
    for (int c = 0; c < iraklia::snd::kCategories; ++c)
        volumes[iraklia::snd::kCategoryNames[static_cast<std::size_t>(c)]] = p.volumes[static_cast<std::size_t>(c)];
    out << json{{"persistent_toasts", p.persistent_toasts}, {"ingot_horns", p.ingot_horns}, {"city_warning", p.city_warning}, {"classic_theme", p.classic_theme}, {"fullscreen", p.fullscreen},
                {"monitor", p.monitor}, {"master_volume", p.master_volume}, {"volumes", volumes},
                {"gameboy_sounds", p.gameboy_sounds}, {"quotes", p.quotes}, {"sound_volumes", sound_volumes},
                {"sound_enabled", sound_enabled}}.dump(1);
}

const char* god_label(const std::string& g) {
    if (g == "poseidon") return "Poséidon";
    if (g == "ares") return "Arès";
    if (g == "zeus") return "Zeus";
    if (g == "athena") return "Athéna";
    if (g == "apollo") return "Apollon";
    return g.c_str();
}

// Texture intermédiaire lissée (multi-échantillonnage, comme la fenêtre). Certains pilotes (Mesa llvmpipe, machines
// virtuelles) la créent mais la résolvent mal : elle reste vide. On vérifie donc qu'un carré dessiné s'y voit, et
// sinon on la recrée sans lissage.
void smooth_render_texture(sf::RenderTexture& rt, unsigned px) {
#ifdef __EMSCRIPTEN__
    (void)rt.resize({px, px});  // navigateur : pas de multi-échantillonnage des textures (portage WebGL)
#else
    sf::ContextSettings aa;
    aa.antiAliasingLevel = std::min(8u, sf::RenderTexture::getMaximumAntiAliasingLevel());
    if (aa.antiAliasingLevel > 0 && rt.resize({px, px}, aa)) {
        rt.clear(sf::Color::Transparent);
        sf::RectangleShape probe({static_cast<float>(px), static_cast<float>(px)});
        probe.setFillColor(sf::Color::White);
        rt.draw(probe);
        rt.display();
        if (rt.getTexture().copyToImage().getPixel({px / 2, px / 2}).a > 200) return;
    }
    (void)rt.resize({px, px});
#endif
}

const char* player_name(int p) {
    static const char* names[] = {"?", "violet", "jaune", "bleu", "rouge", "vert"};
    return p >= 1 && p <= 5 ? names[p] : names[0];
}

// Griffon : le moteur décrit le vol par « N PO volés au joueur J (fortune : F PO) » (core/src/json_io.cpp,
// effect_detail). Renvoie (volé, joueur volé, ce qui lui reste).
std::optional<std::array<int, 3>> griffin_theft(const std::string& detail) {
    int loot = 0, target = 0, fortune = 0;
    if (std::sscanf(detail.c_str(), "%d PO vol%*[^0-9]%d (fortune : %d", &loot, &target, &fortune) != 3) return std::nullopt;
    return std::array<int, 3>{loot, target, fortune - loot};
}

ImVec4 imcolor(int p) {
    const auto c = iraklia::player_color(p);
    return {c.r / 255.f, c.g / 255.f, c.b / 255.f, 1.f};
}


}  // namespace

ImFont* g_big_font = nullptr;  // grande taille de la police ImGui (bandeaux), si elle a pu être chargée

// Police des fenêtres ImGui : Arial (Windows) avec accents, ponctuation typographique (… — ’ « ») et flèches ; sinon la police par défaut.
void load_imgui_font() {
    static const ImWchar ranges[] = {0x0020, 0x00FF, 0x0100, 0x017F, 0x2000, 0x206F, 0x20AC, 0x20AC, 0x2190, 0x2193, 0};
    for (const char* path : {"C:/Windows/Fonts/arial.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
                             "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"})
        if (std::filesystem::exists(path)) {
            ImGuiIO& io = ImGui::GetIO();
            io.Fonts->Clear();
            if (io.Fonts->AddFontFromFileTTF(path, 15.f, nullptr, ranges)) {
                g_big_font = io.Fonts->AddFontFromFileTTF(path, 28.f, nullptr, ranges);  // titres des bandeaux : nets, sans mise à l'échelle
                (void)ImGui::SFML::UpdateFontTexture();
            } else io.Fonts->AddFontDefault();
            return;
        }
}

// Thème Iraklia (1.0.7) : nuit égéenne, pourpre et or, couleurs prises sur les illustrations (session des
// illustrations, theme_imgui/theme_iraklia.cpp) ; mêmes marges que l'ancien thème, pour que tout tienne.
void apply_iraklia_theme(ImGuiStyle& st) {
    st.WindowRounding = 8.f; st.ChildRounding = 6.f; st.FrameRounding = 5.f; st.PopupRounding = 6.f;
    st.GrabRounding = 5.f; st.ScrollbarRounding = 6.f; st.TabRounding = 5.f;
    st.WindowBorderSize = 1.5f; st.FrameBorderSize = 0.f; st.PopupBorderSize = 1.f;
    const auto h = [](unsigned rgb, float a = 1.f) {
        return ImVec4(((rgb >> 16) & 0xFF) / 255.f, ((rgb >> 8) & 0xFF) / 255.f, (rgb & 0xFF) / 255.f, a);
    };
    constexpr unsigned kNuit = 0x14163A, kNuit2 = 0x1C1F4A, kCadre = 0x262A5C, kCadreSurvol = 0x323772, kCadreActif = 0x3D4389;
    constexpr unsigned kPourpre = 0x482D6E, kPourpreSurvol = 0x5C3A8C, kPourpreActif = 0x6E47A6;
    constexpr unsigned kBronze = 0x8A5D2B, kBronzeSurvol = 0xA8743A, kOr = 0xC9923D, kOrClair = 0xF4D580;
    constexpr unsigned kParchemin = 0xF0EDE5, kPierre = 0x8B8A88, kMer = 0x3494B6, kMerClaire = 0x49B2E7;
    auto* c = st.Colors;
    c[ImGuiCol_Text] = h(kParchemin);
    c[ImGuiCol_TextDisabled] = h(kPierre);
    c[ImGuiCol_WindowBg] = h(kNuit, 0.96f);
    c[ImGuiCol_ChildBg] = h(kNuit2, 0.f);
    c[ImGuiCol_PopupBg] = h(kNuit2, 0.98f);
    c[ImGuiCol_Border] = h(kOr, 0.7f);
    c[ImGuiCol_BorderShadow] = h(0, 0.f);
    c[ImGuiCol_FrameBg] = h(kCadre);
    c[ImGuiCol_FrameBgHovered] = h(kCadreSurvol);
    c[ImGuiCol_FrameBgActive] = h(kCadreActif);
    c[ImGuiCol_TitleBg] = h(kPourpre);
    c[ImGuiCol_TitleBgActive] = h(kPourpreSurvol);
    c[ImGuiCol_TitleBgCollapsed] = h(kPourpre, 0.75f);
    c[ImGuiCol_MenuBarBg] = h(kNuit2);
    c[ImGuiCol_ScrollbarBg] = h(kNuit, 0.6f);
    c[ImGuiCol_ScrollbarGrab] = h(kBronze);
    c[ImGuiCol_ScrollbarGrabHovered] = h(kBronzeSurvol);
    c[ImGuiCol_ScrollbarGrabActive] = h(kOr);
    c[ImGuiCol_CheckMark] = h(kMerClaire);
    c[ImGuiCol_SliderGrab] = h(kMer);
    c[ImGuiCol_SliderGrabActive] = h(kMerClaire);
    c[ImGuiCol_Button] = h(kPourpre);
    c[ImGuiCol_ButtonHovered] = h(kPourpreSurvol);
    c[ImGuiCol_ButtonActive] = h(kPourpreActif);
    c[ImGuiCol_Header] = h(kBronze, 0.85f);
    c[ImGuiCol_HeaderHovered] = h(kBronzeSurvol, 0.9f);
    c[ImGuiCol_HeaderActive] = h(kOr);
    c[ImGuiCol_Separator] = h(kOr, 0.55f);
    c[ImGuiCol_SeparatorHovered] = h(kOr, 0.8f);
    c[ImGuiCol_SeparatorActive] = h(kOrClair);
    c[ImGuiCol_ResizeGrip] = h(kOr, 0.3f);
    c[ImGuiCol_ResizeGripHovered] = h(kOr, 0.6f);
    c[ImGuiCol_ResizeGripActive] = h(kOrClair);
    c[ImGuiCol_Tab] = h(kCadre);
    c[ImGuiCol_TabHovered] = h(kPourpreSurvol);
    c[ImGuiCol_TabSelected] = h(kPourpreSurvol);
    c[ImGuiCol_TabSelectedOverline] = h(kOr);
    c[ImGuiCol_TabDimmed] = h(kNuit2);
    c[ImGuiCol_TabDimmedSelected] = h(kPourpre);
    c[ImGuiCol_PlotLines] = h(kMerClaire);
    c[ImGuiCol_PlotHistogram] = h(kMer);
    c[ImGuiCol_PlotHistogramHovered] = h(kMerClaire);
    c[ImGuiCol_TableHeaderBg] = h(kPourpre);
    c[ImGuiCol_TableBorderStrong] = h(kOr, 0.6f);
    c[ImGuiCol_TableBorderLight] = h(kOr, 0.25f);
    c[ImGuiCol_TableRowBgAlt] = h(0xFFFFFF, 0.03f);
    c[ImGuiCol_TextSelectedBg] = h(kMer, 0.45f);
    c[ImGuiCol_DragDropTarget] = h(kOrClair);
    c[ImGuiCol_NavCursor] = h(kOrClair);
    c[ImGuiCol_ModalWindowDimBg] = h(kNuit, 0.65f);
}

// Thème des fenêtres ImGui : Iraklia, ou l'ancien thème sombre sobre (`classic`, réglage Affichage) : gris
// neutres, un seul accent (or sourd, comme la piste des dieux).
void apply_theme(bool classic = true) {
    ImGui::StyleColorsDark();
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 4.f; st.ChildRounding = 3.f; st.FrameRounding = 3.f; st.PopupRounding = 4.f;
    st.GrabRounding = 3.f; st.ScrollbarRounding = 4.f; st.TabRounding = 3.f;
    st.WindowBorderSize = 1.f; st.FrameBorderSize = 0.f; st.PopupBorderSize = 1.f;
    st.WindowPadding = {10.f, 8.f}; st.FramePadding = {8.f, 4.f}; st.ItemSpacing = {8.f, 6.f};
    const auto c = [](int r, int g, int b, float a = 1.f) { return ImVec4(r / 255.f, g / 255.f, b / 255.f, a); };
    const ImVec4 accent = c(196, 164, 98);
    auto* col = st.Colors;
    col[ImGuiCol_Text] = c(224, 222, 216);
    col[ImGuiCol_TextDisabled] = c(132, 130, 126);
    col[ImGuiCol_WindowBg] = c(22, 22, 24, 0.96f);
    col[ImGuiCol_ChildBg] = c(22, 22, 24, 0.f);
    col[ImGuiCol_PopupBg] = c(26, 26, 28, 0.98f);
    col[ImGuiCol_Border] = c(58, 56, 52);
    col[ImGuiCol_BorderShadow] = c(0, 0, 0, 0.f);
    col[ImGuiCol_FrameBg] = c(36, 36, 38);
    col[ImGuiCol_FrameBgHovered] = c(46, 46, 48);
    col[ImGuiCol_FrameBgActive] = c(54, 52, 48);
    col[ImGuiCol_TitleBg] = c(18, 18, 20);
    col[ImGuiCol_TitleBgActive] = c(30, 30, 32);
    col[ImGuiCol_TitleBgCollapsed] = c(18, 18, 20, 0.8f);
    col[ImGuiCol_MenuBarBg] = c(26, 26, 28);
    col[ImGuiCol_ScrollbarBg] = c(18, 18, 20, 0.6f);
    col[ImGuiCol_ScrollbarGrab] = c(62, 62, 64);
    col[ImGuiCol_ScrollbarGrabHovered] = c(82, 82, 84);
    col[ImGuiCol_ScrollbarGrabActive] = c(104, 100, 92);
    col[ImGuiCol_CheckMark] = accent;
    col[ImGuiCol_SliderGrab] = c(150, 128, 80);
    col[ImGuiCol_SliderGrabActive] = accent;
    col[ImGuiCol_Button] = c(44, 44, 46);
    col[ImGuiCol_ButtonHovered] = c(62, 60, 56);
    col[ImGuiCol_ButtonActive] = c(86, 76, 56);
    col[ImGuiCol_Header] = c(40, 40, 42);
    col[ImGuiCol_HeaderHovered] = c(56, 54, 50);
    col[ImGuiCol_HeaderActive] = c(74, 66, 50);
    col[ImGuiCol_Separator] = c(58, 56, 52);
    col[ImGuiCol_SeparatorHovered] = c(150, 128, 80);
    col[ImGuiCol_SeparatorActive] = accent;
    col[ImGuiCol_ResizeGrip] = c(58, 56, 52);
    col[ImGuiCol_ResizeGripHovered] = c(150, 128, 80);
    col[ImGuiCol_ResizeGripActive] = accent;
    col[ImGuiCol_Tab] = c(34, 34, 36);
    col[ImGuiCol_TabHovered] = c(62, 60, 56);
    col[ImGuiCol_TabSelected] = c(48, 46, 42);
    col[ImGuiCol_TextSelectedBg] = c(150, 128, 80, 0.35f);
    col[ImGuiCol_NavCursor] = accent;
    col[ImGuiCol_ModalWindowDimBg] = c(0, 0, 0, 0.55f);
    if (!classic) apply_iraklia_theme(st);
}

int main(int argc, char** argv) {
    iraklia::hide_own_console();
    std::optional<std::string> board_arg, shot_arg, state_arg, ui_shot_arg, url_arg;
    float perspective_arg = 0.f;
    unsigned win_w = kWidth, win_h = kHeight;
    bool hide_panels = false, show_panels = false;
    std::string ui_shot_phase = "offerings";  // --ui-shot-phase offerings|actions|toasts|…
    // Options de développement : --auto-join <url> <salon> <nom> rejoint tout seul ;
    // --ui-shot <fichier> enregistre la fenêtre quand c'est à nous de jouer, puis quitte.
    std::optional<std::array<std::string, 3>> auto_join;
    for (int i = 1; i + 3 < argc; ++i)
        if (!std::strcmp(argv[i], "--auto-join")) auto_join = {argv[i + 1], argv[i + 2], argv[i + 3]};
    // --remember : la session d'un --auto-join est enregistrée (lien d'invitation du client
    // navigateur) ; sans lui, les lancements de test ne touchent pas à la session.
    bool remember = false;
    for (int i = 1; i < argc; ++i)
        if (!std::strcmp(argv[i], "--remember")) remember = true;
    for (int i = 1; i < argc; ++i)
        if (!std::strcmp(argv[i], "--panels")) show_panels = true;  // panneau F1 et journal ouverts (captures)
    for (int i = 1; i + 1 < argc; ++i) {
        if (!std::strcmp(argv[i], "--ui-shot")) ui_shot_arg = argv[i + 1];
        if (!std::strcmp(argv[i], "--url")) url_arg = argv[i + 1];
        if (!std::strcmp(argv[i], "--hide-panels")) hide_panels = true;  // (déjà repliés par défaut)
        if (!std::strcmp(argv[i], "--size")) std::sscanf(argv[i + 1], "%ux%u", &win_w, &win_h);  // taille de fenêtre (tests)
        if (!std::strcmp(argv[i], "--ui-shot-phase")) ui_shot_phase = argv[i + 1];
        if (!std::strcmp(argv[i], "--board")) board_arg = argv[i + 1];
        if (!std::strcmp(argv[i], "--screenshot")) shot_arg = argv[i + 1];
        if (!std::strcmp(argv[i], "--state")) state_arg = argv[i + 1];
        if (!std::strcmp(argv[i], "--perspective")) perspective_arg = std::strtof(argv[i + 1], nullptr);  // aperçu (captures hors-ligne)
    }
    if (board_arg && shot_arg) return screenshot(*board_arg, *shot_arg, state_arg, perspective_arg);

    sf::ContextSettings ctx;
    ctx.antiAliasingLevel = 8;  // lissage des cercles et contours
    sf::RenderWindow window(sf::VideoMode({win_w, win_h}), "Iraklia", sf::Style::Default, sf::State::Windowed, ctx);
    window.setFramerateLimit(60);
    (void)window.setActive(true);
    std::printf("OpenGL : %s | %s | contexte %u.%u\n", reinterpret_cast<const char*>(glGetString(GL_VENDOR)),
                reinterpret_cast<const char*>(glGetString(GL_RENDERER)), window.getSettings().majorVersion, window.getSettings().minorVersion);
    if (!ImGui::SFML::Init(window)) return 1;
    apply_theme();
    load_imgui_font();
    // Polices du jeu (licence OFL, voir client/assets/fonts) : Marcellus pour le texte, Cinzel pour
    // les titres. Repli sur une police système si les fichiers sont introuvables.
    auto find_asset = [](const std::string& file) -> std::optional<std::string> {
        for (const char* dir : {"client/assets/fonts/", "assets/fonts/", "../client/assets/fonts/", "../../client/assets/fonts/", "../../../client/assets/fonts/"})
            if (std::filesystem::exists(std::string(dir) + file)) return std::string(dir) + file;
        return std::nullopt;
    };
    std::string art_dir;
    for (const char* dir : {"client/assets/art", "assets/art", "../client/assets/art", "../../client/assets/art", "../../../client/assets/art"})
        if (std::filesystem::exists(dir)) { iraklia::set_art_dir(dir); iraklia::set_terrain_dir(dir); art_dir = dir; break; }
    // Écran d'attente (avant le début d'une partie) : les dieux et les créatures en plein écran, en grand
    // (art/full/*.jpg, tools/prepare_art.py), en fondu enchaîné, dans un ordre tiré au hasard.
    struct Showcase {
        std::vector<std::filesystem::path> files;
        std::size_t index = 0;
        float t = 0.f;
        std::optional<sf::Texture> current, next;
        bool scanned = false;
    } showcase;
    constexpr float kShowcaseSlide = 6.f, kShowcaseFade = 1.2f;
    constexpr sf::Color kShowcaseBg(16, 12, 10);  // le fond des images (FULL_BG dans prepare_art.py)
    const auto load_slide = [&](std::size_t i) -> std::optional<sf::Texture> {
        if (showcase.files.empty()) return std::nullopt;
        sf::Texture tex;
        if (!tex.loadFromFile(showcase.files[i % showcase.files.size()])) return std::nullopt;
        tex.setSmooth(true);
        return tex;
    };
    // Icône de la fenêtre (client/assets/icon) ; l'exécutable Windows a la sienne (iraklia.rc), le navigateur
    // son favicon (shell.html). Reposée à chaque nouvelle fenêtre (plein écran).
    sf::Image window_icon;
#ifndef __EMSCRIPTEN__
    for (const char* dir : {"client/assets/icon/", "assets/icon/", "../client/assets/icon/", "../../client/assets/icon/", "../../../client/assets/icon/"})
        if (std::filesystem::exists(std::string(dir) + "iraklia_64.png") && window_icon.loadFromFile(std::string(dir) + "iraklia_64.png")) break;
#endif
    auto apply_icon = [&] {
        if (window_icon.getSize().x > 0) window.setIcon(window_icon);
    };
    apply_icon();
    sf::Font font, text_font, title_font;  // font : police système (chiffres lisibles) ; Marcellus : mots
    const bool have_font = font.openFromFile("C:/Windows/Fonts/segoeui.ttf") ||
                           font.openFromFile("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
    if (const auto t = find_asset("Marcellus-Regular.ttf"); t && text_font.openFromFile(*t)) iraklia::set_text_font(&text_font);
    if (const auto t = find_asset("Cinzel.ttf"); t && title_font.openFromFile(*t)) iraklia::set_title_font(&title_font);
    // Nombres de la piste et du plateau : Courier Prime Bold, embarquée (même rendu en natif et dans le navigateur ;
    // client/assets/fonts/README.md). Sans elle, la police système.
    sf::Font digit_font;
    const sf::Font* digits = have_font ? &font : nullptr;
    if (const auto t = find_asset("CourierPrime-Bold.ttf"); t && digit_font.openFromFile(*t)) digits = &digit_font;

    iraklia::Net net;
    Saved saved = load_saved();
    char url[128], room[64], name[64];
    std::snprintf(url, sizeof url, "%s", iraklia::server_address(url_arg ? *url_arg : saved.url).c_str());  // --url prime sur la session
    std::snprintf(room, sizeof room, "%s", saved.room.c_str());
    std::snprintf(name, sizeof name, "%s", saved.name.c_str());
    int players = 5;
    bool join_when_connected = false;
    if (auto_join) {
        std::snprintf(url, sizeof url, "%s", (*auto_join)[0].c_str());
        std::snprintf(room, sizeof room, "%s", (*auto_join)[1].c_str());
        std::snprintf(name, sizeof name, "%s", (*auto_join)[2].c_str());
        join_when_connected = true;
        std::snprintf(url, sizeof url, "%s", iraklia::server_address(url).c_str());
        net.connect(url);
    }
    int frames_since_my_turn = 0;
    std::optional<std::string> join_token;
    // Variantes choisies pour un nouveau salon (ignorées si le salon existe déjà ; docs/rules.md §8).
    int pick_bid_cap = 0;  // 0 : aucun plafond, 1 : 20, 2 : 25, 3 : 10
    bool pick_old_material = false, pick_zephyr_jump = false, pick_no_reshuffle = false;
    bool pick_no_pickup = false, pick_polyphemus_passage = false, pick_figurines_coexist = false;
    const auto chosen_rules = [&] {
        nlohmann::json r = nlohmann::json::object();
        static constexpr int kCaps[] = {0, 20, 25, 10};
        if (pick_bid_cap != 0) r["bid_cap"] = kCaps[pick_bid_cap];
        if (pick_old_material) { r["priests"] = 18; r["philosophers"] = 17; }  // matériel limité (édition de l'auteur)
        if (pick_zephyr_jump) r["zephyr_jump"] = true;
        if (pick_no_reshuffle) r["chimera_reshuffle"] = false;
        if (pick_no_pickup) r["fleet_pickup"] = false;
        if (pick_polyphemus_passage) r["polyphemus_blocks_passage"] = false;
        if (pick_figurines_coexist) r["figurines_coexist"] = true;
        return r;
    };
    iraklia::RoomRules room_rules;  // règles du salon rejoint (joined / lobby)

    int seat = 0;
    iraklia::protocol::Seats seats;
    std::vector<bool> online;      // qui est connecté, par siège (lobby du serveur 1.0.5 ; vide : inconnu)
    bool connection_lost = false;  // notre connexion est tombée pendant la partie : reconnexion en cours
    sf::Clock reconnect_clock;     // client navigateur : il retente lui-même (le natif se reconnecte seul)
    auto offline = [&](int player) {
        return player >= 1 && static_cast<std::size_t>(player) <= online.size() && !online[static_cast<std::size_t>(player) - 1];
    };
    bool spot_last_frame = false;
    // Pseudo d'un joueur (place libre : son numéro et sa couleur).
    auto pseudo = [&](int pl) -> std::string {
        const auto i = static_cast<std::size_t>(pl);
        if (pl >= 1 && i <= seats.size() && seats[i - 1]) return *seats[i - 1];
        return "joueur " + std::to_string(pl) + " (" + player_name(pl) + ")";
    };  // une infobulle de zone (pastille, icône) était affichée à l'image précédente
    // Le même, en début de phrase (« Joueur 2 (jaune) » pour une place libre ; un pseudo reste tel quel).
    auto Pseudo = [&](int pl) {
        const auto i = static_cast<std::size_t>(pl);
        std::string s = pseudo(pl);
        if (!(pl >= 1 && i <= seats.size() && seats[i - 1])) s[0] = 'J';
        return s;
    };
    // Texte du cœur (détail d'un effet de créature) : « au joueur N » devient « à <pseudo> ».
    auto name_players = [&](std::string text) {
        for (std::size_t at = text.find("au joueur "); at != std::string::npos; at = text.find("au joueur ", at)) {
            std::size_t end = at + 10;
            int n = 0;
            while (end < text.size() && text[end] >= '0' && text[end] <= '9') n = n * 10 + (text[end++] - '0');
            if (end == at + 10) { at = end; continue; }
            const std::string who = "à " + pseudo(n) + (n == seat ? " (vous)" : "");
            text.replace(at, end - at, who);
            at += who.size();
        }
        return text;
    };
    bool in_room = false, started = false, connexion_closed = false;
    // Choix de sa couleur (1.0.9) : fenêtre ouverte par un clic sur sa couleur (liste des joueurs, ordre du tour).
    struct ColorPick { bool open = false; float rgb[3] = {1.f, 1.f, 1.f}; bool light = false; } color_pick;
    std::vector<std::optional<proto::SeatColor>> seat_colors;  // couleurs choisies, par siège (message lobby)
    const auto apply_colors = [&](const std::vector<std::optional<proto::SeatColor>>& colors) {
        seat_colors = colors;
        for (int p = 1; p <= 5; ++p) {
            const auto i = static_cast<std::size_t>(p - 1);
            std::optional<sf::Color> c;
            bool light = false;
            if (i < colors.size() && colors[i] && colors[i]->color.size() == 7) {
                const unsigned v = static_cast<unsigned>(std::strtoul(colors[i]->color.c_str() + 1, nullptr, 16));
                c = sf::Color(static_cast<std::uint8_t>(v >> 16), static_cast<std::uint8_t>(v >> 8), static_cast<std::uint8_t>(v));
                light = colors[i]->backdrop == "light";
            }
            iraklia::set_player_style(p, c, light);
        }
    };
    const auto open_color_pick = [&](int me) {
        const sf::Color c = iraklia::player_color(me);
        color_pick = {true, {c.r / 255.f, c.g / 255.f, c.b / 255.f}, false};
        const auto i = static_cast<std::size_t>(me - 1);
        color_pick.light = i < seat_colors.size() && seat_colors[i] ? seat_colors[i]->backdrop == "light"
                                                                    : iraklia::player_back(me).r > 128;
    };
    std::string session_token;
    std::vector<std::string> log;
    std::optional<iraklia::Board> board;
    std::optional<iraklia::GameView> view;
    iraklia::HexLayout layout;

    // Sélection et saisie d'actions.
    std::optional<iraklia::Hex> ctx_hex;  // case visée par le clic droit
    bool open_ctx = false;
    std::optional<iraklia::Hex> hovered, sel_hex;
    int sel_island = 0;
    int apollo_island = 0;
    std::optional<iraklia::Hex> fleet_origin;
    std::optional<int> troop_origin;
    std::map<iraklia::Hex, iraklia::Path> fleet_reach;  // destinations possibles de la flotte choisie
    std::set<int> troop_reach;                           // îles atteignables par l'armée choisie
    bool awaiting_reply = false;
    // Recrutement de plusieurs unités d'un coup (fenêtre avec compteur) et clics sur les créatures.
    enum class Spawn { None, Fleets };
    Spawn spawn_kind = Spawn::None;
    iraklia::Hex spawn_hex{};
    int spawn_n = 1;
    // Appel d'une créature : on guide le joueur pas à pas (clics sur le plateau, choix d'un joueur...).
    struct Pending {
        bool active = false;
        int slot = 0, step = 0, island_a = 0, island_b = 0, count = 1, target = 0;
        std::string id;
        std::string chimera_pick;  // Chimère : créature copiée (l'effet est alors enveloppé dans ChimeraEffect)
        std::string building;      // Cyclope : bâtiment de remplacement
        // Sphinx : unités revendues
        std::map<iraklia::Hex, int> sph_fleets;
        std::map<int, int> sph_troops;
        int sph_priests = 0, sph_philos = 0;
        // Polyphème : flottes (simulées) après les poussées déjà choisies, rivages interdits, flottes
        // du rivage encore à repousser, poussées choisies (dans l'ordre) et flotte sélectionnée
        std::map<iraklia::Hex, std::pair<int, int>> poly_fleets;
        std::set<iraklia::Hex> poly_shore, poly_todo;
        std::vector<std::pair<iraklia::Hex, std::optional<iraklia::Hex>>> poly_pushes;
        std::optional<iraklia::Hex> poly_sel;
        // Zéphyr : pas d'une case déjà prévus, case choisie et nombre de navires emmenés
        std::vector<act::SylphHop> zep_hops;
        std::optional<iraklia::Hex> zep_sel;
        int zep_count = 1;
        // Kraken et Sirène : case de départ et chemin
        bool syl_has_origin = false;
        iraklia::Hex syl_origin{}, syl_pos{};
        std::vector<act::Step> syl_steps;
    } pending;
    // Déplacement case par case d'une flotte (jusqu'à 3 cases pour 1 PO) avec « lâcher » / « ramasser ».
    struct MoveSession {
        bool active = false;
        iraklia::Hex origin{}, pos{};
        int count = 0;    // bateaux au départ
        int carried = 0;  // bateaux encore dans le groupe
        std::vector<act::Step> steps;
    } session;
    // Combat : détail des assauts, retraites possibles (alimenté par les événements du serveur).
    struct CombatLine {
        int attacker = 0, defender = 0, a_roll = 0, d_roll = 0, bonus = 0, a_before = 0, d_before = 0, a_left = 0, d_left = 0;
        float reveal = 0.f;  // résultat montré à partir de cet instant (anim_now) : après les dés et le choc
        float roll_at = 0.f;  // les dés roulent à partir de cet instant (négatif : pas encore programmé)
        int cue = -1;         // son des dés dans le lot en cours (le choc suit), le temps d'être programmé
    };
    struct Combat {
        bool show = false;
        std::string kind;
        json where;
        int attacker = 0, defender = 0, attackers0 = 0;
        std::vector<CombatLine> lines;
        int options_player = 0;
        std::vector<json> options;
        std::string result;
        float result_at = 0.f;  // le résultat s'affiche après les sons de l'assaut
        float appear_at = 0.f;  // la scène apparaît à cet instant, en fondu (snd::kCombatAppear), avant les premiers dés
        int appear_cue = -1;    // son muet de son apparition dans le lot en cours, le temps d'être programmé
        int retreat_player = 0;  // qui a battu en retraite, et vers où (case de mer [x, y] ou île)
        json retreat_to;
        bool pending(float now) const { return std::ranges::any_of(lines, [&](const CombatLine& l) { return l.reveal > now; }) || result_at > now; }
    } combat;
    int hover_option = -1;
    bool retreat_pick = false;  // « Fuir » : on choisit la destination sur le plateau (le reste du combat s'efface)
    // Zone rouge qui apparaît puis s'efface à chaque round de combat (durée en secondes depuis le dernier round).
    struct Flash { std::string kind; json where; float t = 99.f; } flash;
    constexpr float kFlashSeconds = 1.6f;
    // Mauvais clic sur le plateau : la case rougeoie un instant, avec un message au-dessus d'elle.
    struct BadClick { iraklia::Hex where{}; std::string text; float t = 99.f; } bad_click;
    constexpr float kBadClickSeconds = 1.4f;
    // Métropole : après le 4e bâtiment (ou le 4e philosophe), le joueur doit choisir l'île où la bâtir.
    struct MetroPick {
        bool active = false;
        bool philosopher = false;      // sinon : 4e bâtiment (île/emplacement/type déjà choisis)
        int island = 0, slot = 0, target = 0;
        std::string kind;
        bool cyclops = false;          // le 4e type vient d'un remplacement (Cyclope) : l'ancien bâtiment disparaît
        bool conquest = false;         // les 4 types réunis par une conquête : FoundMetropolis, obligatoire
        int old_slot_card = 0;         // emplacement de la carte Cyclope sur la piste
        std::string chimera;           // Chimère copiant le Cyclope
        std::map<std::string, int> pick;  // type -> candidat à retirer quand plusieurs exemplaires existent
    } metro;
    bool undo_key_held = false;  // Ctrl+Z enfoncé : pas de répétition automatique
    int auto_recruit_key = -1;  // (cycle, rang d'action) du dernier recrutement offert déjà envoyé
    bool open_part = false;
    bool open_tpart = false;  // même fenêtre pour les troupes : combien en emmener, les autres restent
    int tpart_origin = 0, tpart_dest = 0, tpart_total = 0, tpart_n = 1;
    iraklia::Hex part_origin{};
    int part_total = 0, part_n = 1;
    std::vector<act::Step> part_steps;
    bool open_confirm_end = false, open_end_from_menu = false;
    iraklia::Toasts toasts;  // annonces, refus du serveur, « à vous » : persistants ou qui s'effacent d'eux-mêmes
    Prefs prefs = load_prefs();
    toasts.set_persistent(prefs.persistent_toasts);
    iraklia::set_prosperity_ingots(prefs.ingot_horns);
    apply_theme(prefs.classic_theme);
    bool theme_changed = false;  // appliqué avant l'image suivante (pas au milieu d'une image ImGui)
    // Sons (1.0.6, docs/sons.md) : muets pendant les captures automatiques.
    // Vrais sons dans client/assets/sounds, sons « Gameboy » (synthétiques) dans son sous-dossier gameboy : en
    // secours de tout son qui n'a pas encore de vrai fichier, ou pour tout le jeu (case du menu F1).
    iraklia::Audio audio;
    std::string sounds_dir;
    for (const char* dir : {"client/assets/sounds", "assets/sounds", "../client/assets/sounds", "../../client/assets/sounds", "../../../client/assets/sounds"})
        if (std::filesystem::exists(dir)) { sounds_dir = dir; break; }
    const auto load_sounds = [&] {
        if (sounds_dir.empty()) return;
        const std::string gameboy = sounds_dir + "/gameboy";
        const int n = audio.load(prefs.gameboy_sounds ? std::vector<std::string>{gameboy} : std::vector<std::string>{sounds_dir, gameboy});
        std::printf("sons : %d fichiers (%s%s)\n", n, sounds_dir.c_str(), prefs.gameboy_sounds ? ", Gameboy" : "");
    };
    load_sounds();
    const auto apply_volumes = [&] {
        audio.set_master(ui_shot_arg ? 0.f : prefs.master_volume);
        for (int c = 0; c < iraklia::snd::kCategories; ++c)
            audio.set_volume(static_cast<iraklia::snd::Category>(c), prefs.volumes[static_cast<std::size_t>(c)]);
        for (const auto& [id, v] : prefs.sound_volumes) audio.set_sound_volume(id, v);
        for (const auto& [id, on] : prefs.sound_enabled) audio.set_sound_enabled(id, on);
    };
    apply_volumes();
    std::mt19937 sound_rng{std::random_device{}()};
    // Citations à l'achat d'un prêtre ou d'un philosophe (client/assets/quotes.json), tirées sans répétition.
    iraklia::QuoteDeck quotes;
    for (const char* file : {"client/assets/quotes.json", "assets/quotes.json", "../client/assets/quotes.json", "../../client/assets/quotes.json", "../../../client/assets/quotes.json"})
        if (std::ifstream in(file); in) {
            try { quotes.load(json::parse(in)); } catch (const std::exception& ex) { std::printf("quotes.json illisible : %s\n", ex.what()); }
            break;
        }
    float anim_now = 0.f;  // horloge des sons programmés et des pièces qui s'envolent (secondes)
    // Fin des enchères : les pièces de chaque offrande sautent du pion, montent en ralentissant, grossissent et
    // s'effacent, chacune avec son tintement ; le pion reste affiché le temps de ses pièces.
    struct FlyingCoin { sf::Vector2f from; float start = 0.f; };
    struct FadingPawn { sf::Vector2f at; int player = 0; float until = 0.f; };
    std::vector<FlyingCoin> flying_coins;
    // Pièces gagnées (revenus, Apollon, Griffon, Grées, Sphinx) : l'inverse des offrandes, elles apparaissent au-dessus de
    // la pièce de notre réserve, descendent en rapetissant et y entrent ; le compteur monte d'une à chaque arrivée.
    struct IncomingCoin { float start = 0.f; };
    std::vector<IncomingCoin> incoming_coins;
    // Pièces qu'on nous prend (Griffon) : elles s'envolent de la réserve en se dissipant.
    // Nos dépenses aussi (recrutement, construction, créature) : la pièce monte de la réserve et s'efface ; les
    // offrandes ne dessinent rien ici (la pièce part déjà du pion de la mise), seul le compteur suit.
    enum class Loss { stolen, spent, offering };
    struct LostCoin { float start = 0.f; Loss kind = Loss::stolen; };
    std::vector<LostCoin> lost_coins;
    constexpr float kCoinVanish = 0.8f;
    // Recrutement : les pièces du prix partent de l'aide du dieu sur la piste (une par tintement) ; l'aide ne les
    // dessine plus (iraklia::RecapCoins) le temps que la recrue y soit grisée.
    // `stale` : la recrue a été libérée (fin du tour) ; la pièce s'envole encore mais ne cache plus rien dans l'aide.
    struct RecapCoin { std::string god; int cell = 0; sf::Vector2f from; float size = 0.f; float start = 0.f; bool stale = false; };
    std::vector<RecapCoin> recap_coins;
    constexpr float kRecapKeep = 3.f;
    // Recrues achetées ce tour dans l'aide du dieu qui joue : grisées en fondu ; à la fin du tour, le gris s'en va
    // et les pièces du prix reviennent une à une (kCoinReturnGap entre deux), en fondu et en grossissant.
    struct RecruitMark { std::string god; int cell = 0; float bought_at = 0.f; float released_at = -1.f; float coins_at = 0.f; };
    std::vector<RecruitMark> recruit_marks;
    constexpr float kGreyFade = 0.3f, kCoinReturnGap = 0.15f, kCoinReturn = 0.5f;
    // Cyclope : le bâtiment remplacé (le moteur n'envoie aucun événement, on compare les états) ; l'ancien
    // s'efface en tournant, le nouveau surgit, sur un anneau d'or.
    struct BuildingSwap { int island = 0; std::size_t slot = 0; std::string from, to; float start = 0.f; };
    std::vector<BuildingSwap> building_swaps;
    constexpr float kSwapTime = 1.4f;
    constexpr float kCoinFall = 0.55f;
    // Créature appelée : sa carte au milieu du plateau, pour tous ; la Chimère se déchire sur la créature rejouée.
    struct CardShow { std::string creature, under; float start = 0.f; };
    std::vector<CardShow> card_shows;
    // Déplacements : flottes et troupes glissent le long de leur chemin (case par case pour une flotte, en arc d'île
    // en île pour une troupe), puis restent à l'arrivée jusqu'au résultat (combat). Points en cases et en îles,
    // convertis à l'écran à chaque image (la fenêtre peut changer de taille).
    struct Mover {
        bool fleet = true;
        int player = 0, count = 1;
        std::vector<iraklia::Hex> path;  // flotte : départ puis chaque case
        int from_island = 0, to_island = 0;  // troupe
        float start = 0.f, duration = 0.f, until = 0.f;
        // Pas enchaînés (Zéphyr, chaînes de flottes : un événement par pas) : la même flotte passe de l'un à l'autre
        // sans s'arrêter ni laisser de fantôme ; seuls le premier départ et la dernière arrivée sont adoucis.
        bool ease_in = true, ease_out = true;
        int successor = -1;  // indice, dans le lot, du pas qui reprend cette flotte
        // Retirée de sa case dans le plateau retenu : dessinée immobile à son départ de cet instant (son étape est
        // montrée) jusqu'à `start` (la carte de Pégase, les sons d'avant), pour ne pas disparaître avant de partir.
        float waits_from = -1.f;
    };
    std::vector<Mover> movers;
    // Kraken : il glisse de sa case à la nouvelle (ou surgit de la mer), puis, s'il dévore des flottes, la case
    // tremble et des ondes s'en échappent ; le plateau garde l'état d'avant jusque-là.
    struct KrakenAnim {
        std::optional<iraklia::Hex> from;
        iraklia::Hex to{};
        bool eats = false;
        float start = 0.f, until = 0.f;
        // Plongée puis chemin (1.0.7, si le serveur les donne) : il s'enfonce à son ancienne case, remonte à la
        // première case de `route` et la suit case par case ; sinon il glisse de `from` à `to`.
        std::vector<iraklia::Hex> route;
        float glide = iraklia::snd::kKrakenGlide;
    };
    std::vector<KrakenAnim> kraken_anims;
    constexpr float kFleetStep = 0.3f, kTroopMove = 0.8f;
    std::vector<FadingPawn> fading_pawns;
    constexpr float kCoinFlight = 0.75f;
    // Ordre des dieux du cycle pour les signatures sonores : (joueur, dieu) et le tour en cours.
    std::vector<std::pair<int, std::string>> sound_order;
    int sound_cursor = -1;
    // Le plateau et la piste suivent les sons : pendant ceux d'une action, ils gardent l'état d'avant, jusqu'au son
    // qui en montre le résultat (l'unité qui apparaît, les coques brisées après les dés). Le serveur n'envoie que
    // l'état final. Plusieurs coups à la suite (un bot qui enchaîne) : une étape par mise à jour, chacune
    // montrée jusqu'au résultat du coup suivant ; le plateau avance coup par coup avec les animations.
    struct HeldStep { float until = 0.f; std::optional<iraklia::GameView> view; };
    std::deque<HeldStep> held_steps;
    sf::Clock idle_clock;          // rappel après 20 s sans rien faire pendant son tour
    bool reminded = false;
    ImGuiID last_hovered = 0;      // survol des boutons : un son par nouvel élément survolé
    float hover_cooldown = 0.f;
    std::uint64_t last_toast_id = 0;
    // Citation lue (1.0.7) : le toast qui la montre et le fichier, lancé quand le toast apparaît.
    struct PendingNarration { std::uint64_t toast = 0; std::string path; };
    std::optional<PendingNarration> pending_narration;
    iraklia::KonamiCode konami;
    bool was_my_turn = false;  // pour annoncer le début de notre tour une seule fois
    bool open_spawn = false, show_discard = false, open_creature_ctx = false;
    std::optional<iraklia::Toast> spotlight;  // toast (ou entrée d'historique) survolé à l'image précédente : illustré
    bool show_history = false;                // fenêtre d'historique des toasts
    bool settings_open = false;               // fenêtre des réglages (Affichage, Son), depuis l'accueil ou le menu Échap
    bool pause_open = false;                  // menu Échap en partie : reprendre, réglages, historique, quitter la partie
    bool open_leave_confirm = false;
    sf::Clock pulse_clock;                    // battement des îles mises en évidence par les toasts
    float shuffle_at = 0.f;    // remélange de la défausse dans la pioche : départ de l'animation (anim_now), avec son son
    bool shuffling = false;
    constexpr float kShuffleSeconds = 1.1f;
    // « C'est ton tour » : l'écran s'assombrit 1 à 2 s en dégradé, sauf ce qui est à jouer.
    struct TurnDim {
        enum class Focus { god, track, outbid } focus = Focus::god;  // dieu joué, toute la piste, dieu perdu
        bool active = false;
        std::string god;
        sf::Clock clock;
        float delay = 0.f;  // secondes avant que le voile commence (après les sons de fin d'enchères)
    } turn_dim;
    std::string window_title = "Iraklia";  // « À toi — Iraklia » pendant notre tour (onglet du navigateur aussi)
    int creature_ctx_slot = 0;
    std::optional<iraklia::CreatureHit> creature_hover;
    char raw[512] = "{\"_\": \"EndTurn\", \"player\": 1}";

    std::filesystem::create_directories("logs");
    std::ofstream logfile("logs/client.log", std::ios::app);
    auto say = [&](const std::string& s) {
        log.push_back(s);
        if (log.size() > 200) log.erase(log.begin());
        if (logfile) { logfile << s << '\n'; logfile.flush(); }
    };
    auto trace = [&](const std::string& s) { if (logfile) { logfile << "# " << s << '\n'; logfile.flush(); } };  // diagnostic, journal seul
    // Refus d'un clic sur le plateau : visible sur la case (plus seulement dans le journal).
    auto refuse = [&](iraklia::Hex h, const std::string& s) {
        bad_click = {h, s, 0.f};
        audio.play("ui_refuse");
        say(s);
    };
    // Journal lisible : les événements du serveur en français ; le JSON brut reste dans logs/client.log.
    auto describe_event = [&](const json& ev) -> std::string {
        const std::string t = ev.value("_", "");
        const auto who = [&](int p) { return pseudo(p) + (p == seat ? " (vous)" : ""); };
        const int pl = ev.value("player", 0);
        const auto unit = [](const std::string& u, int n) {
            if (u == "fleet") return n > 1 ? "flottes" : "flotte";
            if (u == "troop") return n > 1 ? "troupes" : "troupe";
            if (u == "priest") return n > 1 ? "prêtres" : "prêtre";
            return n > 1 ? "philosophes" : "philosophe";
        };
        if (t == "CycleStarted") return "=== Cycle " + std::to_string(ev.value("cycle", 0)) + " ===";
        if (t == "BidPlaced") return who(pl) + " mise " + std::to_string(ev.value("amount", 0)) + " sur " + std::string(god_label(ev.value("god", "")));
        if (t == "BidDisplaced") return "  la mise sur " + std::string(god_label(ev.value("god", ""))) + " de " + who(pl) + " est dépassée";
        if (t == "OfferingsPaid") return "Offrandes payées.";
        if (t == "ActionsStarted") return "Les dieux agissent.";
        if (t == "IncomeReceived") return who(pl) + " touche " + std::to_string(ev.value("amount", 0)) + " PO";
        if (t == "ApolloIncome") return who(pl) + " reçoit " + std::to_string(ev.value("amount", 0)) + " PO d'Apollon";
        if (t == "Recruited") return who(pl) + " recrute " + std::to_string(ev.value("count", 0)) + " " + unit(ev.value("unit", ""), ev.value("count", 0));
        if (t == "Built") return who(pl) + " construit " + ev.value("building", "") + " sur l'île " + std::to_string(ev.value("island", 0));
        if (t == "MetropolisCreated") return who(pl) + " fonde une Métropole sur l'île " + std::to_string(ev.value("island", 0)) + " !";
        if (t == "FleetsMoved") return who(pl) + " déplace ses flottes";
        if (t == "TroopsMoved") return who(pl) + " envoie " + std::to_string(ev.value("count", 0)) + " troupe(s) de l'île " + std::to_string(ev.value("origin", 0)) + " vers l'île " + std::to_string(ev.value("destination", 0));
        if (t == "IslandCaptured") return who(pl) + " prend l'île " + std::to_string(ev.value("island", 0));
        if (t == "BattleStarted") return "COMBAT : " + who(ev.value("attacker", 0)) + " attaque " + who(ev.value("defender", 0));
        if (t == "AssaultResolved") return "  assaut : dés " + std::to_string(ev.value("attacker_roll", 0)) + " contre " + std::to_string(ev.value("defender_roll", 0)) + ", reste " + std::to_string(ev.value("attackers_left", 0)) + " contre " + std::to_string(ev.value("defenders_left", 0));
        if (t == "BattleEnded") {
            const auto w = ev.find("winner");
            return (w != ev.end() && w->is_number()) ? "Combat terminé : victoire de " + who(w->get<int>()) : std::string("Combat terminé : personne ne l'emporte");
        }
        if (t == "RetreatOffered") return "  retraite possible pour " + who(pl);
        if (t == "CreatureBought") return who(pl) + " achète " + iraklia::creature_name(ev.value("creature", "")) + " (" + std::to_string(ev.value("cost", 0)) + " PO)";
        if (t == "CreatureEffect") {
            const std::string creature = ev.value("creature", ""), detail = ev.value("detail", "");
            if (creature == "griffin")
                if (const auto g = griffin_theft(detail))
                    return who(pl) + " : le Griffon vole " + std::to_string((*g)[0]) + " PO à " + who((*g)[1]) + ", qui garde " + std::to_string((*g)[2]) + " PO";
            return who(pl) + " : " + iraklia::creature_name(creature) + (detail.empty() ? "" : " — " + name_players(detail));
        }
        if (t == "TrackReplaced") return who(pl) + " remplace " + iraklia::creature_name(ev.value("discarded", "")) + " par " + iraklia::creature_name(ev.value("drawn", ""));
        if (t == "TurnEnded") return who(pl) + " termine son tour";
        if (t == "TurnRewound") {
            const int n = ev.value("undone", 0);
            return "RETOUR EN ARRIÈRE : " + who(pl) + (ev.value("all", false) ? " recommence son tour (" : " annule (") +
                   std::to_string(n) + (n > 1 ? " coups)" : " coup)");
        }
        if (t == "GameWon") return "VICTOIRE !";
        return t;
    };
    // Panneau de gauche et journal (F1) : fermés au départ (l'accueil, les réglages et le menu Échap les remplacent).
    bool panel_open = show_panels && !hide_panels, log_open = panel_open;
    // Hors partie (accueil), ni panneau ni journal : l'accueil et le défilé prennent l'écran.
    auto panel_w = [&] { return panel_open && view ? kPanelW : 0.f; };
    auto log_h = [&] { return log_open && view ? kLogH : 0.f; };
    // +16 px depuis que les cartes des créatures ont grandi : la pioche s'élargit pour garder le format du dos de carte
    auto track_w = [&] { return std::clamp(static_cast<float>(window.getSize().x) * 0.30f + 16.f, kTrackMin, 696.f); };
    auto refit = [&] {
        if (!board) return;
        const auto size = sf::Vector2f(window.getSize());
        layout = iraklia::HexLayout::fit(*board, {size.x - panel_w() - track_w(), size.y - log_h() - kEndBar}, 64.f);
        layout.origin.x += panel_w() + track_w();  // le plateau occupe la zone à droite du panneau
    };
    auto track_area = [&] {
        return sf::FloatRect({panel_w(), 0.f}, {track_w(), static_cast<float>(window.getSize().y) - log_h()});
    };
    auto my_bid = [&] { return view && view->phase == "offerings" && view->bidder() == seat; };
    std::optional<iraklia::TrackHit> track_hover;
    std::optional<std::string> plus10_god;  // dieu dont la case « +10 » est armée
    int plus_tens = 1;                      // nombre de dizaines armées (un clic de plus sur « +10 » : +10)
    auto send_now = [&](const json& a) {
        say("-> " + a.dump());
        awaiting_reply = true;
        net.send(proto::ActionMsg{a});
    };
    // Attaque de la dernière île d'un adversaire (Arès, Pégase, Chimère en Pégase) : on demande confirmation
    // avant d'envoyer (docs/derniere-ile.md : la partie se termine, des actions peuvent être imposées, plus
    // aucun combat jusqu'à la fin du tour).
    std::optional<json> last_island_attack;
    bool open_last_island = false;
    auto last_island_target = [&](const json& a) -> int {
        if (!view || !view->rules.last_island_proof) return 0;  // règles d'avant la 1.0.4 : pas de preuve
        int island = 0;
        if (a.value("_", "") == "MoveTroops") island = a.value("destination", 0);
        else if (a.value("_", "") == "BuyCreature" && a.contains("effect")) {
            const json* e = &a.at("effect");
            if (e->value("_", "") == "ChimeraEffect" && e->contains("effect")) e = &e->at("effect");
            if (e->value("_", "") == "PegasusEffect") island = e->value("destination", 0);
        }
        const auto it = view->island_owner.find(island);
        if (island == 0 || it == view->island_owner.end() || it->second == 0 || it->second == seat) return 0;
        int owned = 0;
        for (const auto& [isl, owner] : view->island_owner) owned += owner == it->second ? 1 : 0;
        return owned == 1 ? island : 0;
    };
    // Vrai si l'action est partie ; faux si elle attend la confirmation de la dernière île.
    auto send_action = [&](const json& a) {
        if (last_island_target(a) != 0) {
            last_island_attack = a;
            open_last_island = true;
            return false;
        }
        send_now(a);
        return true;
    };
    // Îles où la Métropole peut se poser : les nôtres sans Métropole, sinon n'importe laquelle des nôtres.
    auto metro_islands = [&]() {
        std::vector<int> mine, free_ones;
        if (!view) return mine;
        for (const auto& [i2, owner] : view->island_owner) {
            if (owner != seat) continue;
            mine.push_back(i2);
            bool has = false;
            if (const auto bs = view->buildings.find(i2); bs != view->buildings.end())
                for (const auto& b : bs->second) if (b && *b == "metropolis") has = true;
            if (!has) free_ones.push_back(i2);
        }
        return free_ones.empty() ? mine : free_ones;
    };
    // Bâtiments de base de chaque type (île, emplacement), y compris celui qu'on vient de poser : candidats au retrait.
    auto metro_candidates = [&]() {
        std::map<std::string, std::vector<std::pair<int, int>>> cand;
        if (!view || metro.philosopher) return cand;
        for (const auto& [i2, owner] : view->island_owner) {
            if (owner != seat) continue;
            const auto bs = view->buildings.find(i2);
            if (bs == view->buildings.end()) continue;
            for (std::size_t sl = 0; sl < bs->second.size(); ++sl) {
                if (metro.cyclops && i2 == metro.island && static_cast<int>(sl) == metro.slot) continue;  // remplacé
                if (bs->second[sl] && *bs->second[sl] != "metropolis") cand[*bs->second[sl]].emplace_back(i2, static_cast<int>(sl));
            }
        }
        if (!metro.conquest) cand[metro.kind].emplace_back(metro.island, metro.slot);  // le bâtiment qu'on pose
        return cand;
    };
    // Réserves communes (18 Prêtres, 17 Philosophes : Material du cœur) : plus rien à recruter quand elles sont vides.
    auto priests_left = [&]() {
        int used = 0;
        if (view) for (const auto& pl : view->players) used += pl.priests;
        return 18 - used;
    };
    // Zeus / Athéna : une unité de plus (4 PO). Le 4e philosophe devient une Métropole : choix de l'île d'abord.
    auto recruit_mind = [&](const std::string& god) {
        if (!view) return;
        if (god == "zeus") send_action(act::recruit_priests(seat, 1));
        else if (god == "athena") {
            const auto me = view->player(seat);
            if (me && me->philosophers + 1 >= 4) { metro = {}; metro.active = true; metro.philosopher = true; }
            else send_action(act::recruit_philosophers(seat, 1, {}));
        }
    };
    // Prix d'une case de la piste après réductions de Temple (miroir de creatures.creature_cost).
    auto creature_price = [&](int slot) {
        if (!view) return 99;
        int temples = 0;
        for (const auto& [isl, owner] : view->island_owner) {
            if (owner != seat) continue;
            const auto bs = view->buildings.find(isl);
            if (bs == view->buildings.end()) continue;
            for (const auto& b : bs->second) if (b && (*b == "temple" || *b == "metropolis")) ++temples;
        }
        const int base = slot == 0 ? 4 : slot == 1 ? 3 : 2;
        return std::max(1, base - std::max(0, temples - view->turn_temple_used));
    };
    // Kraken : peut-on encore payer un pas (1 PO) en plus de la carte et des pas déjà tracés ?
    constexpr std::size_t kKrakenMaxPath = 16;  // le cœur refuse un chemin plus long (KrakenEffect::path, « chemin du Kraken trop long »)
    auto kraken_can_step = [&]() {
        const auto* me = view ? view->player(seat) : nullptr;
        const int gold = me && me->gold ? *me->gold : 0;
        return pending.syl_steps.size() < kKrakenMaxPath &&
               gold >= creature_price(pending.slot) + static_cast<int>(pending.syl_steps.size()) + 1;
    };
    auto creature_supported = [](const std::string& id) {
        for (const char* ok : {"fates", "griffin", "dryad", "satyr", "harpy", "giant", "minotaur", "medusa", "chiron", "pegasus", "siren", "kraken", "cyclops", "sphinx", "sylph", "chimera", "polyphemus"})
            if (id == ok) return true;
        return false;
    };
    auto buy = [&](json effect_json) {
        if (!pending.chimera_pick.empty()) effect_json = act::chimera_effect(pending.chimera_pick, std::move(effect_json));
        // en attente de confirmation (dernière île) : on garde la sélection, au cas où le joueur annule
        if (send_action(act::buy_creature(seat, pending.slot, std::move(effect_json)))) pending = {};
    };
    // Figurine posée sur une île qui en porte déjà une : les deux s'annuleront (sauf variante). On prévient
    // avant d'envoyer l'achat.
    std::optional<json> figurine_confirm;
    std::string figurine_confirm_text;
    bool open_figurine_confirm = false;
    auto buy_figurine = [&](int island, json effect_json) {
        std::string other;
        if (view && !view->rules.figurines_coexist)
            for (const auto& f : view->figurines) if (f.island == island) { other = f.creature; break; }
        if (other.empty()) { buy(std::move(effect_json)); return; }
        const std::string mine = pending.chimera_pick.empty() ? pending.id : pending.chimera_pick;
        if (!pending.chimera_pick.empty()) effect_json = act::chimera_effect(pending.chimera_pick, std::move(effect_json));
        figurine_confirm = act::buy_creature(seat, pending.slot, std::move(effect_json));
        figurine_confirm_text = iraklia::creature_name(mine) + " et " + iraklia::creature_name(other) + " s'annuleront sur l'île " +
                                std::to_string(island) + " :\nles deux cartes iront à la défausse, sans effet.";
        open_figurine_confirm = true;
    };
    static constexpr int kNx[6] = {1, -1, 0, 0, 1, -1}, kNy[6] = {0, 0, 1, -1, 1, -1};
    // Deux cases de mer voisines.
    auto sea_adjacent = [&](iraklia::Hex a, iraklia::Hex b) {
        const auto* t = board ? board->tile_at(b) : nullptr;
        if (!t || t->land) return false;
        for (int i = 0; i < 6; ++i)
            if (iraklia::Hex{a.x + kNx[i], a.y + kNy[i]} == b) return true;
        return false;
    };
    // Zéphyr : flottes du plateau une fois les pas prévus joués (un pas chez l'adversaire ouvre un combat :
    // ses navires quittent leur case sans arriver).
    auto zephyr_fleets = [&]() {
        std::map<iraklia::Hex, std::pair<int, int>> out;
        if (!view) return out;
        out = view->fleets;
        for (const auto& hp : pending.zep_hops) {
            auto& from = out[hp.from];
            from.second -= hp.count;
            auto& to = out[hp.to];
            if (to.second > 0 && to.first != seat) continue;
            to = {seat, to.second + hp.count};
        }
        return out;
    };
    // Cases qu'aucune flotte ne traverse : le Kraken et, sauf variante, le rivage d'un Polyphème.
    const auto fleet_walls = [&](const iraklia::GameView& gv) {
        std::set<iraklia::Hex> walls;
        if (gv.kraken) walls.insert(*gv.kraken);
        if (board && gv.rules.polyphemus_blocks_passage) {
            std::set<int> poly;
            for (const auto& f : gv.figurines) if (f.creature == "polyphemus") poly.insert(f.island);
            walls.merge(iraklia::sea_shore(*board, poly));
        }
        return walls;
    };
    // Variante du Zéphyr en un seul déplacement : cases atteignables depuis la case choisie, à 10 cases
    // au plus (plus court chemin ; une flotte adverse arrête le mouvement, on l'attaque).
    auto zephyr_jump_reach = [&]() {
        std::map<iraklia::Hex, iraklia::Path> out;
        if (!view || !board || !pending.zep_sel) return out;
        std::set<iraklia::Hex> enemies;
        for (const auto& [pos, f] : view->fleets) if (f.first != seat && f.second > 0) enemies.insert(pos);
        return iraklia::reachable_in(*board, *pending.zep_sel, 10, enemies, fleet_walls(*view));
    };
    // Plus de pas possible : les 10 sont prévus (variante : le déplacement est prévu), ou le dernier ouvre un combat.
    auto zephyr_closed = [&]() {
        if (pending.zep_hops.size() >= (view && view->rules.zephyr_jump ? 1U : 10U)) return true;
        if (pending.zep_hops.empty() || !view) return false;
        const auto f = view->fleets.find(pending.zep_hops.back().to);
        return f != view->fleets.end() && f->second.first != seat && f->second.second > 0;
    };
    // Polyphème : le joueur repousse lui-même chaque flotte du rivage, dans l'ordre de son choix, vers
    // une case voisine hors des rivages, sans Kraken ni flotte d'une autre couleur ; une flotte qui n'a
    // nulle part où aller est détruite. Le serveur revérifie.
    auto poly_options = [&](iraklia::Hex origin) {
        std::vector<iraklia::Hex> out;
        if (!view || !board) return out;
        const auto f = pending.poly_fleets.find(origin);
        if (f == pending.poly_fleets.end()) return out;
        for (int i = 0; i < 6; ++i) {
            const iraklia::Hex n{origin.x + kNx[i], origin.y + kNy[i]};
            const auto* nt = board->tile_at(n);
            if (!nt || nt->land || pending.poly_shore.count(n) || (view->kraken && *view->kraken == n)) continue;
            const auto there = pending.poly_fleets.find(n);
            if (there != pending.poly_fleets.end() && there->second.first != f->second.first) continue;
            out.push_back(n);
        }
        return out;
    };
    // Choix de l'île : prépare les flottes à repousser ; renvoie faux s'il n'y a rien à choisir.
    auto polyphemus_start = [&](int island) {
        pending.poly_fleets.clear(); pending.poly_shore.clear(); pending.poly_todo.clear();
        pending.poly_pushes.clear(); pending.poly_sel.reset();
        if (!view || !board) return false;
        const auto clash = std::find_if(view->figurines.begin(), view->figurines.end(), [&](const auto& f) { return f.island == island; });
        if (clash != view->figurines.end() && !view->rules.figurines_coexist) return false;  // deux figurines sur une île s'annulent
        std::set<int> poly_islands{island};
        for (const auto& f : view->figurines) if (f.creature == "polyphemus") poly_islands.insert(f.island);
        std::set<iraklia::Hex> shore, mine;
        for (const int isl : poly_islands) {
            const auto it = board->islands.find(isl);
            if (it == board->islands.end()) continue;
            for (const auto& t : it->second.tiles)
                for (int i = 0; i < 6; ++i) {
                    const iraklia::Hex n{t.x + kNx[i], t.y + kNy[i]};
                    const auto* nt = board->tile_at(n);
                    if (nt && !nt->land) { shore.insert(n); if (isl == island) mine.insert(n); }
                }
        }
        pending.poly_fleets = view->fleets;
        pending.poly_shore = shore;
        for (const auto& origin : mine)
            if (pending.poly_fleets.count(origin)) pending.poly_todo.insert(origin);
        return !pending.poly_todo.empty();
    };
    // Repousse `origin` vers `dest` (rien : la flotte est détruite).
    auto polyphemus_push = [&](iraklia::Hex origin, std::optional<iraklia::Hex> dest) {
        const auto f = pending.poly_fleets.find(origin);
        if (f == pending.poly_fleets.end()) return;
        const auto moved = f->second;
        pending.poly_fleets.erase(f);
        if (dest) {
            auto& slot = pending.poly_fleets[*dest];
            slot = {moved.first, slot.second + moved.second};
        }
        pending.poly_pushes.emplace_back(origin, dest);
        pending.poly_todo.erase(origin);
        pending.poly_sel.reset();
    };
    // Un clic du plateau pendant l'appel d'une créature.
    auto pending_click = [&](iraklia::Hex h) {
        if (!view || !board) return;
        const auto* t = board->tile_at(h);
        const int isl = t && t->land ? t->island : 0;
        const std::string& id = pending.id;
        if (id == "sphinx") {  // clic sur une de vos flottes ou armées : une unité de plus à revendre (retour à 0 après le maximum)
            if (const auto f = view->fleets.find(h); f != view->fleets.end() && f->second.first == seat) {
                int& n = pending.sph_fleets[h];
                n = n >= f->second.second ? 0 : n + 1;
            } else if (const auto tr = view->troops.find(isl); isl && tr != view->troops.end() && tr->second.first == seat) {
                int& n = pending.sph_troops[isl];
                n = n >= tr->second.second ? 0 : n + 1;
            } else say("Sphinx : cliquez une de vos flottes ou armées pour la revendre (ou saisissez les nombres).");
        } else if (id == "harpy") {
            // Une de vos troupes seulement s'il n'y a aucune troupe adverse ciblable (hors île de Chiron).
            const auto protected_island = [&](int i) {
                for (const auto& f : view->figurines) if (f.creature == "chiron" && f.island == i) return true;
                return false;
            };
            bool enemy = false;
            for (const auto& [i, stack] : view->troops) enemy = enemy || (stack.first != seat && stack.second > 0 && !protected_island(i));
            const auto tr = view->troops.find(isl);
            if (isl && tr != view->troops.end() && tr->second.second > 0 && (tr->second.first != seat || !enemy)) buy(act::harpy_effect(isl));
            else say(enemy ? "Harpie : cliquez une île où un adversaire a des troupes."
                           : "Harpie : aucune troupe adverse, cliquez une de vos îles (l'effet est obligatoire).");
        } else if (id == "giant") {
            if (isl) { pending.island_a = isl; pending.step = 1; } else say("Géant : cliquez une île.");
        } else if (id == "minotaur" || id == "medusa" || id == "chiron") {
            if (isl) buy_figurine(isl, act::figurine_effect(id, isl)); else say("Cliquez l'île où poser la figurine.");
        } else if (id == "pegasus") {
            const auto tr = view->troops.find(isl);
            if (pending.step == 0) {
                if (isl && tr != view->troops.end() && tr->second.first == seat) { pending.island_a = isl; pending.step = 1; }
                else say("Pégase : cliquez d'abord une île où vous avez des troupes.");
            } else if (isl && isl != pending.island_a) {
                pending.island_b = isl;
                pending.step = 2;
                // par défaut toute l'armée part (le nombre reste modifiable avant de valider)
                const auto from = view->troops.find(pending.island_a);
                pending.count = from != view->troops.end() ? std::max(1, from->second.second) : 1;
            }
            else say("Pégase : cliquez l'île d'arrivée.");
        } else if (id == "siren") {
            const auto f = view->fleets.find(h);
            int mine = 0;
            for (const auto& [cell, fl] : view->fleets) if (fl.first == seat) mine += fl.second;
            if (pending.step == 1) {  // réserve vide : il faut reprendre un de nos navires ailleurs
                if (f != view->fleets.end() && f->second.first == seat) buy(act::siren_effect(pending.syl_origin, h));
                else say("Sirène : cliquez une de vos flottes, dont un navire retournera en réserve.");
            } else if (f != view->fleets.end() && f->second.first != seat) {
                if (mine >= 8) { pending.syl_origin = h; pending.step = 1; }
                else buy(act::siren_effect(h));
            } else say("Sirène : cliquez une flotte adverse isolée.");
        } else if (id == "kraken") {
            bool adjacent = false;
            if (pending.syl_has_origin)
                for (int i = 0; i < 6; ++i) adjacent = adjacent || iraklia::Hex{pending.syl_pos.x + kNx[i], pending.syl_pos.y + kNy[i]} == h;
            if (!t || t->land) refuse(h, "Le Kraken va en mer : cliquez une case de mer.");
            else if (!pending.syl_has_origin) { pending.syl_has_origin = true; pending.syl_origin = pending.syl_pos = h; }
            else if (adjacent && !kraken_can_step()) refuse(h, pending.syl_steps.size() >= kKrakenMaxPath ? "Le Kraken avance de 16 cases au plus : « Plonger ici » pour finir."
                                                                                                : "Plus assez d'or pour avancer : « Plonger ici » pour finir.");
            else if (adjacent) { pending.syl_steps.push_back({h, 0, 0}); pending.syl_pos = h; }
            else refuse(h, "Cliquez une case voisine (en vert) pour avancer d'une case (1 PO).");
        } else if (id == "cyclops") {
            if (isl && view->island_owner.count(isl) && view->island_owner.at(isl) == seat) { pending.island_a = isl; pending.step = 1; }
            else say("Cyclope : cliquez une de vos îles.");
        } else if (id == "polyphemus") {
            if (pending.step == 0) {
                if (!isl) refuse(h, "Cliquez l'île où poser Polyphème.");
                else if (!polyphemus_start(isl)) buy_figurine(isl, act::polyphemus_effect(isl, {}));  // annulé, ou aucune flotte à repousser
                else { pending.island_a = isl; pending.step = 1; }
            } else if (pending.poly_todo.count(h)) {  // une flotte du rivage : on la prend en main
                if (poly_options(h).empty()) {
                    polyphemus_push(h, std::nullopt);
                    say("Cette flotte n'a nulle part où aller : elle est détruite.");
                } else pending.poly_sel = h;
            } else if (pending.poly_sel) {
                const auto opts = poly_options(*pending.poly_sel);
                if (std::find(opts.begin(), opts.end(), h) != opts.end()) polyphemus_push(*pending.poly_sel, h);
                else refuse(h, "Cliquez une case proposée (en vert) pour cette flotte.");
            } else refuse(h, "Cliquez une flotte du rivage à repousser (en jaune).");
            if (pending.step == 1 && pending.poly_todo.empty()) buy(act::polyphemus_effect(pending.island_a, pending.poly_pushes));
        } else if (id == "sylph") {
            // Zéphyr : on choisit une case où l'on a des navires (après les pas déjà prévus), puis une case
            // voisine ; chaque clic ajoute un pas d'une case et la sélection suit les navires.
            const auto fleets = zephyr_fleets();
            const auto here = fleets.find(h);
            const bool mine = here != fleets.end() && here->second.first == seat && here->second.second > 0;
            if (view->rules.zephyr_jump) {  // variante : un seul déplacement, jusqu'à 10 cases
                if (zephyr_closed()) say("Zéphyr : le déplacement est prévu. Appelez le Zéphyr ou annulez le déplacement.");
                else if (pending.zep_sel && h == *pending.zep_sel) pending.zep_sel.reset();
                else if (pending.zep_sel && zephyr_jump_reach().count(h)) {
                    const auto from = fleets.find(*pending.zep_sel);
                    const int have = from == fleets.end() ? 0 : from->second.second;
                    pending.zep_hops.push_back({*pending.zep_sel, h, std::clamp(pending.zep_count, 1, std::max(1, have))});
                } else if (mine) { pending.zep_sel = h; pending.zep_count = here->second.second; }
                else say(pending.zep_sel ? "Zéphyr : cette case est hors de portée (10 cases, sans traverser d'adversaire, de Kraken ni de rivage interdit)."
                                         : "Zéphyr : cliquez une case où vous avez des navires.");
            } else if (zephyr_closed()) say("Zéphyr : les 10 pas sont prévus, ou un combat clôt le déplacement. Appelez ou annulez le dernier pas.");
            else if (pending.zep_sel && h != *pending.zep_sel && sea_adjacent(*pending.zep_sel, h)) {
                if (fleet_walls(*view).count(h)) say("Zéphyr : case interdite (Kraken, ou rivage d'un Polyphème).");
                else {
                    const auto from = fleets.find(*pending.zep_sel);
                    const int have = from == fleets.end() ? 0 : from->second.second;
                    const int n = std::clamp(pending.zep_count, 1, std::max(1, have));
                    pending.zep_hops.push_back({*pending.zep_sel, h, n});
                    const bool battle = here != fleets.end() && here->second.first != seat && here->second.second > 0;
                    if (battle) pending.zep_sel.reset();
                    else { pending.zep_sel = h; pending.zep_count = n; }
                }
            } else if (mine) { pending.zep_sel = h; pending.zep_count = here->second.second; }
            else say(pending.zep_sel ? "Zéphyr : cliquez une case voisine, ou une autre case où vous avez des navires."
                                     : "Zéphyr : cliquez une case où vous avez des navires.");
        } else if (id == "satyr" && pending.step == 1) {
            if (isl && view->island_owner.count(isl) && view->island_owner.at(isl) == seat) buy(act::satyr_effect(pending.target, isl));
            else say("Cliquez une de vos îles pour la Métropole.");
        }
    };
    auto reset_input = [&] { plus10_god.reset(); };
    auto clear_selection = [&] { sel_hex.reset(); sel_island = 0; fleet_origin.reset(); troop_origin.reset(); };
    // Annulation du tour (docs/annulation.md) : seulement pendant son tour de dieu, s'il reste un coup à annuler.
    auto can_undo = [&] {
        return view && view->phase == "actions" && view->actor() == seat && view->undo > 0 && !awaiting_reply;
    };
    auto request_undo = [&](bool all) {
        if (!can_undo()) return;
        say(all ? "-> recommencer le tour" : "-> annuler le dernier coup");
        awaiting_reply = true;
        net.send(proto::Undo{all});
    };

    // Galerie en surimpression : la défausse (clic sur sa pile), ou le choix de la Chimère.
    // Défausse vide : pas de galerie, le panneau d'appel propose l'achat sans effet.
    auto chimera_picking = [&] {
        return view && pending.active && pending.id == "chimera" && pending.chimera_pick.empty() && !view->creature_discard.empty();
    };
    auto gallery_open = [&] { return view && (show_discard || chimera_picking()); };
    auto gallery_cards = [&] {
        std::vector<iraklia::GalleryCard> cards;
        if (!view) return cards;
        for (const auto& d : view->creature_discard)
            cards.push_back({d, !chimera_picking() || (d != "chimera" && creature_supported(d))});
        return cards;
    };

    // Plein écran : une fenêtre sans bordure à la taille de l'écran choisi (menu F1 ; par défaut celui où
    // est la fenêtre), sans changer la résolution. F11 ou la case du menu le demandent ; la fenêtre est
    // recréée en tête de la boucle suivante, hors de toute image ImGui. Le contexte ImGui est gardé (sections
    // ouvertes, fenêtres) : ImGui-SFML retrouve la fenêtre par l'objet `window`, le même, et les textures
    // SFML (dont l'atlas des polices) survivent à la recréation, les contextes OpenGL étant partagés.
    bool fullscreen = false;
    std::optional<bool> want_fullscreen;
#ifndef __EMSCRIPTEN__  // navigateur : la fenêtre est le canvas de la page, son plein écran est celui du navigateur
    if (prefs.fullscreen && !ui_shot_arg) want_fullscreen = true;  // pas pendant les captures automatiques
#endif
    sf::Vector2i windowed_pos = window.getPosition();
    sf::Vector2u windowed_size = window.getSize();
    // Ce que croit ImGui-SFML : il ignore souris et clavier tant qu'il pense la fenêtre sans focus, et ne
    // l'apprend que par les événements FocusGained / FocusLost. Un événement perdu laissait l'interface
    // sourde jusqu'au prochain Alt+Tab ; on recale donc son état sur hasFocus() à chaque image.
    bool imgui_focus = window.hasFocus();
    auto set_window_mode = [&](bool fs) {
        if (!fullscreen) { windowed_pos = window.getPosition(); windowed_size = window.getSize(); }
        const std::string target = prefs.monitor.empty() ? iraklia::monitor_of(window.getNativeHandle()) : prefs.monitor;
        fullscreen = fs;
        if (fs) {
            const auto list = iraklia::monitors();
            const auto& m = iraklia::pick_monitor(list, target);
            window.create(sf::VideoMode(m.size), "Iraklia", sf::Style::None, sf::State::Windowed, ctx);
            window.setPosition(m.position);
        } else {
            window.create(sf::VideoMode(windowed_size), "Iraklia", sf::Style::Default, sf::State::Windowed, ctx);
            window.setPosition(windowed_pos);
        }
        window_title = "Iraklia";  // nouvelle fenêtre : titre à reposer si c'est notre tour
        apply_icon();
        window.setFramerateLimit(60);
        window.setView(sf::View(sf::FloatRect({0.f, 0.f}, sf::Vector2f(window.getSize()))));
        refit();
        if (!ui_shot_arg && prefs.fullscreen != fs) { prefs.fullscreen = fs; save_prefs(prefs); }
    };
    sf::Clock clock;
    while (window.isOpen()) {
        if (want_fullscreen) {
            set_window_mode(*want_fullscreen);
            want_fullscreen.reset();
        }
        while (const auto event = window.pollEvent()) {
            ImGui::SFML::ProcessEvent(window, *event);
            if (event->is<sf::Event::FocusGained>()) imgui_focus = true;
            if (event->is<sf::Event::MouseButtonPressed>() || event->is<sf::Event::KeyPressed>()) idle_clock.restart();
            // Échap : ferme les réglages s'ils sont ouverts, sinon (en partie) ouvre ou ferme le menu de la partie.
            if (const auto* key = event->getIf<sf::Event::KeyPressed>();
                key && key->code == sf::Keyboard::Key::Escape && !ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
                if (settings_open) settings_open = false;
                else if (view) pause_open = !pause_open;
            }
            if (event->is<sf::Event::FocusLost>()) imgui_focus = false;
            if (event->is<sf::Event::Closed>()) window.close();
            if (const auto* key = event->getIf<sf::Event::KeyPressed>();
                key && key->code == sf::Keyboard::Key::Z && key->control && !key->shift && !ImGui::GetIO().WantTextInput && !undo_key_held) {
                undo_key_held = true;  // une touche maintenue ne répète pas l'annulation
                request_undo(false);  // Ctrl+Z : le dernier coup (tout le tour : bouton « Recommencer le tour »)
            }
            if (const auto* up = event->getIf<sf::Event::KeyReleased>(); up && up->code == sf::Keyboard::Key::Z) undo_key_held = false;
            if (const auto* key = event->getIf<sf::Event::KeyPressed>(); key && !ImGui::GetIO().WantTextInput) {
                using K = sf::Keyboard::Key;  // code Konami : une citation sur la triche et la vertu
                const char c = key->code == K::Up ? 'U' : key->code == K::Down ? 'D' : key->code == K::Left ? 'L'
                             : key->code == K::Right ? 'R' : key->code == K::B ? 'B' : key->code == K::A ? 'A' : '\0';
                if (konami.feed(c))
                    if (const auto* q = quotes.draw("virtue", sound_rng))
                        toasts.push(iraklia::Toast::Kind::info, iraklia::quote_text("Code Konami : à Iraklia, on ne triche pas.", *q), 14.f);
            }
            if (const auto* key = event->getIf<sf::Event::KeyPressed>();
                key && key->code == sf::Keyboard::Key::H && !key->control && !key->alt && !key->system &&
                !ImGui::GetIO().WantTextInput && view) {
                show_history = !show_history;  // H : historique des annonces
            }
            if (const auto* key = event->getIf<sf::Event::KeyPressed>(); key && key->code == sf::Keyboard::Key::F1) {
                panel_open = log_open = !panel_open;  // F1 : panneau de gauche et journal, ensemble
                refit();
            }
            if (const auto* key = event->getIf<sf::Event::KeyPressed>(); key && key->code == sf::Keyboard::Key::F11) {
                want_fullscreen = !fullscreen;  // plein écran <-> fenêtre, au début de l'image suivante
                break;
            }
            if (event->is<sf::Event::Resized>()) {
                window.setView(sf::View(sf::FloatRect({0.f, 0.f}, sf::Vector2f(window.getSize()))));
                refit();
            }
            const auto* click = event->getIf<sf::Event::MouseButtonPressed>();
            // Galerie ouverte : un clic gauche la ferme ; pour la Chimère, il choisit une carte ou annule l'achat.
            if (click && click->button == sf::Mouse::Button::Left && gallery_open() && !ImGui::GetIO().WantCaptureMouse) {
                const auto cards = gallery_cards();
                const auto hit = iraklia::gallery_hit(sf::Vector2f(window.getSize()), cards.size(), sf::Vector2f(click->position));
                if (chimera_picking()) {
                    if (hit && cards[*hit].enabled) { pending.chimera_pick = cards[*hit].id; pending.id = cards[*hit].id; pending.step = 0; }
                    else if (!hit) { pending = {}; say("Chimère annulée."); }
                } else show_discard = false;
                continue;
            }
            if (click && view && !ImGui::GetIO().WantCaptureMouse) {
                if (const auto ch = iraklia::creature_hit(track_area(), sf::Vector2f(click->position))) {
                    if (click->button == sf::Mouse::Button::Left && ch->kind == iraklia::CreatureHit::Kind::Discard) show_discard = !show_discard;
                    if (click->button == sf::Mouse::Button::Right && ch->kind == iraklia::CreatureHit::Kind::Slot) {
                        creature_ctx_slot = ch->slot;
                        open_creature_ctx = true;
                    }
                }
            }
            if (click && click->button == sf::Mouse::Button::Left && view && !ImGui::GetIO().WantCaptureMouse) {
                // Clic sur la piste des offrandes : on mise sur ce dieu à ce niveau.
                if (const auto hit = iraklia::track_hit(*view, track_area(), sf::Vector2f(click->position))) {
                    if (!my_bid()) say("Ce n'est pas à vous de miser.");
                    else if (hit->plus10) {
                        // chaque clic ajoute une dizaine tant qu'elle est jouable ; sinon on désarme
                        const bool again = plus10_god == hit->god;
                        const int tens = again ? plus_tens + 1 : 1;
                        if (iraklia::plus10_available(*view, seat, hit->god, tens)) {
                            plus10_god = hit->god;
                            plus_tens = tens;
                        } else if (again) {
                            plus10_god.reset();
                        } else {
                            say("La case +10 n'est pas utilisable ici (il faut pouvoir payer 11 ou plus).");
                        }
                    }
                    else {
                        const bool armed = plus10_god && *plus10_god == hit->god;
                        const int amount = hit->god == "apollo" ? 0 : iraklia::bid_amount(hit->amount, armed ? plus_tens : 0);
                        if (const auto why = iraklia::bid_refusal(*view, seat, hit->god, amount)) say(*why);
                        else send_action(act::place_bid(seat, hit->god, amount));
                        plus10_god.reset();
                    }
                }
            }
            if (click && click->button == sf::Mouse::Button::Left && board && !ImGui::GetIO().WantCaptureMouse) {
                const auto h = layout.from_screen(*board, sf::Vector2f(click->position));
                if (retreat_pick) {  // « Fuir » : un clic sur une destination, ailleurs rien
                    const auto* t = h ? board->tile_at(*h) : nullptr;
                    for (const auto& o : combat.options) {
                        if (!h) break;
                        if (o.is_array() && iraklia::Hex{o.at(0).get<int>(), o.at(1).get<int>()} == *h) {
                            send_action(act::retreat_sea(seat, {o.at(0).get<int>(), o.at(1).get<int>()}));
                            retreat_pick = false;
                            break;
                        }
                        if (!o.is_array() && t && t->land && t->island == o.get<int>()) {
                            send_action(act::retreat_land(seat, o.get<int>()));
                            retreat_pick = false;
                            break;
                        }
                    }
                } else if (h && metro.active) {
                    const auto* mt = board->tile_at(*h);
                    const auto ok = metro_islands();
                    if (mt && mt->land && std::find(ok.begin(), ok.end(), mt->island) != ok.end()) metro.target = mt->island;
                }
                else if (h && pending.active) pending_click(*h);
                else if (!h && !pending.active) {  // clic hors du plateau de jeu (mer assombrie) : on désélectionne
                    const auto ta = track_area();
                    if (!ta.contains(sf::Vector2f(click->position))) clear_selection();
                }
                else if (h) {
                    sel_hex = h;
                    const auto* t = board->tile_at(*h);
                    sel_island = t && t->land ? t->island : 0;
                    // Sélection : une de nos flottes, une île où nous avons des troupes, sinon la case/île.
                    fleet_origin.reset();
                    troop_origin.reset();
                    if (view) {
                        const auto f = view->fleets.find(*h);
                        if (f != view->fleets.end() && f->second.first == seat) fleet_origin = *h;
                        else if (sel_island) {
                            const auto tr = view->troops.find(sel_island);
                            if (tr != view->troops.end() && tr->second.first == seat) troop_origin = sel_island;
                        }
                    }
                }
            }
            // Clic droit : menu contextuel sur la case visée.
            if (click && click->button == sf::Mouse::Button::Right && board && view && !ImGui::GetIO().WantCaptureMouse) {
                if (const auto h = layout.from_screen(*board, sf::Vector2f(click->position))) {
                    ctx_hex = h;
                    open_ctx = true;
                }
            }
        }
        // La sélection peut avoir disparu (unités déplacées, détruites ou capturées) : on l'oublie.
        if (view && fleet_origin) {
            const auto f = view->fleets.find(*fleet_origin);
            if (f == view->fleets.end() || f->second.first != seat) fleet_origin.reset();
        }
        if (view && troop_origin) {
            const auto t = view->troops.find(*troop_origin);
            if (t == view->troops.end() || t->second.first != seat) troop_origin.reset();
        }
        // Portées affichées : recalculées à chaque image (peu coûteux).
        fleet_reach.clear();
        troop_reach.clear();
        if (board && view && fleet_origin) {
            std::set<iraklia::Hex> enemies;
            for (const auto& [pos, f] : view->fleets) if (f.first != seat) enemies.insert(pos);
            const std::set<iraklia::Hex> blocked = fleet_walls(*view);
            fleet_reach = iraklia::reachable_in(*board, *fleet_origin, 3, enemies, blocked);
        }
        if (board && view && troop_origin) {
            std::set<iraklia::Hex> own;
            for (const auto& [pos, f] : view->fleets) if (f.first == seat) own.insert(pos);
            troop_reach = iraklia::army_destinations(*board, own, *troop_origin);
        }
        if (const bool focus = window.hasFocus(); focus != imgui_focus) {  // voir imgui_focus
            ImGui::SFML::ProcessEvent(window, focus ? sf::Event(sf::Event::FocusGained{}) : sf::Event(sf::Event::FocusLost{}));
            imgui_focus = focus;
        }
        const sf::Time frame_dt = clock.restart();
        anim_now += frame_dt.asSeconds();
        audio.update(frame_dt.asSeconds());
        hover_cooldown -= frame_dt.asSeconds();
        {  // rappel après 20 s sans rien faire pendant son tour (le second signal, jamais plus)
            const bool my_turn = view && ((view->phase == "offerings" && view->bidder() == seat) || (view->phase == "actions" && view->actor() == seat));
            if (my_turn && !reminded && idle_clock.getElapsedTime().asSeconds() > iraklia::snd::kReminderSeconds) {
                audio.play(iraklia::snd::reminder_sound(std::uniform_int_distribution<int>(0, 99)(sound_rng)));
                reminded = true;
            }
        }
        for (const auto& t : toasts.items())  // un toast qui apparaît
            if (t.id > last_toast_id) { last_toast_id = t.id; audio.play("toast_open"); }
        if (pending_narration) {  // la citation lue part avec son toast (âge négatif : pas encore affiché)
            const auto it = std::ranges::find_if(toasts.items(), [&](const iraklia::Toast& t) { return t.id == pending_narration->toast; });
            if (it == toasts.items().end()) {
                trace("voix abandonnée (toast disparu) : " + pending_narration->path);
                pending_narration.reset();
            } else if (it->age >= 0.f) {
                const bool busy = audio.narrating(), ok = audio.narrate(pending_narration->path);
                trace("voix " + pending_narration->path + (ok ? " : lue" : busy ? " : refusée (une autre voix)" : " : refusée (volume nul ou fichier illisible)"));
                pending_narration.reset();
            }
        }
        flying_coins.erase(std::remove_if(flying_coins.begin(), flying_coins.end(), [&](const FlyingCoin& c) { return anim_now > c.start + kCoinFlight; }), flying_coins.end());
        std::erase_if(incoming_coins, [&](const IncomingCoin& c) { return anim_now > c.start + kCoinFall; });
        std::erase_if(lost_coins, [&](const LostCoin& c) { return anim_now > c.start + kCoinVanish; });
        std::erase_if(recap_coins, [&](const RecapCoin& c) { return anim_now > c.start + kRecapKeep; });
        std::erase_if(building_swaps, [&](const BuildingSwap& b) { return anim_now > b.start + kSwapTime; });
        fading_pawns.erase(std::remove_if(fading_pawns.begin(), fading_pawns.end(), [&](const FadingPawn& f) { return anim_now > f.until + 0.3f; }), fading_pawns.end());
        movers.erase(std::remove_if(movers.begin(), movers.end(), [&](const Mover& m) { return anim_now > m.until; }), movers.end());
        kraken_anims.erase(std::remove_if(kraken_anims.begin(), kraken_anims.end(), [&](const KrakenAnim& k) { return anim_now > k.until; }), kraken_anims.end());
        card_shows.erase(std::remove_if(card_shows.begin(), card_shows.end(), [&](const CardShow& c) {
            return anim_now > c.start + (c.creature == "chimera" ? iraklia::snd::kChimeraShow : iraklia::snd::kCardShow);
        }), card_shows.end());
        if (theme_changed) { apply_theme(prefs.classic_theme); theme_changed = false; }
        ImGui::SFML::Update(window, frame_dt);
        flash.t += frame_dt.asSeconds();
        bad_click.t += frame_dt.asSeconds();
        if (ui_shot_phase == "combat" && !combat.lines.empty()) flash = {combat.kind, combat.where, kFlashSeconds / 2.f};  // capture : zone au maximum

        for (auto& e : net.poll()) {
            if (!e.msg) {
                say(e.text);
                // Pendant la partie, une coupure (la connexion fermée, et rien d'autre : un message illisible ou
                // une erreur sur une connexion ouverte n'en sont pas) s'annonce une fois, puis le logo de
                // reconnexion, et le retour une fois : les tentatives ratées entre les deux ne font pas de toast.
                if (in_room && e.text == "déconnecté") {
                    if (!connection_lost)
                        toasts.push(iraklia::Toast::Kind::announce, "Connexion perdue : reconnexion automatique en cours…");
                    connection_lost = true;
                    reconnect_clock.restart();
                } else if (in_room && connection_lost && e.text != "connecté") {
                    // tentative de reconnexion ratée : le logo suffit
                } else if (in_room && e.text == "connecté") {
                    if (connection_lost) toasts.push(iraklia::Toast::Kind::info, "Reconnecté au serveur.");
                    connection_lost = false;
                    // Reconnexion automatique : on reprend sa place avec son jeton (sinon le serveur ne sait pas
                    // à quel siège rattacher la nouvelle connexion, et on ne reçoit plus rien).
                    if (!join_when_connected && !session_token.empty())
                        net.send(proto::Join{room, name, players, session_token, std::nullopt});
                } else if (e.text != "message reçu")
                    toasts.push(e.text == "connecté" ? iraklia::Toast::Kind::info : iraklia::Toast::Kind::error,
                                e.text == "connecté" ? "Connecté au serveur." : e.text == "déconnecté" ? "Déconnecté du serveur." : e.text);
                if (e.text == "connecté" && join_when_connected) {
                    join_when_connected = false;
                    // le jeton ne part que vers le serveur qui l'a donné
                    if (join_token && net.url() != iraklia::server_address(saved.url)) {
                        join_token.reset();
                        say("jeton de place non envoyé : ce n'est pas le serveur de votre place (" + saved.url + ")");
                        continue;
                    }
                    net.send(proto::Join{room, name, players, join_token, chosen_rules()});
                }
                continue;
            }
            if (const auto* j = std::get_if<proto::Joined>(&*e.msg)) {
                room_rules = iraklia::RoomRules::from_json(j->rules);
                quotes.reset();  // partie neuve (ou reprise) : toutes les citations reviennent
                in_room = true; seat = static_cast<int>(j->seat); std::snprintf(raw, sizeof raw, "{\"_\": \"EndTurn\", \"player\": %d}", seat); seats = j->seats; started = j->started;
                session_token = j->token;
                players = static_cast<int>(j->seats.size());
                // La session note le serveur qui a vraiment répondu. Une arrivée automatique (lien
                // d'invitation, test) n'efface pas la place d'une partie sur un autre serveur, et
                // seul un lien (--remember) l'enregistre : les lancements de test n'y touchent pas.
                // --remember l'emporte : la place de cette partie est notée, même si une autre l'était.
                const bool keep_other = auto_join && !remember && !saved.token.empty() && iraklia::server_address(saved.url) != net.url();
                if (!keep_other) saved = {net.url(), room, name, j->token};
                if (!auto_join || (remember && !keep_other)) save(saved);
                say("place " + std::to_string(seat) + " (" + player_name(seat) + ")");
                net.send(proto::GetBoard{players});
            } else if (const auto* l = std::get_if<proto::Lobby>(&*e.msg)) {
                if (in_room && !started && l->started) audio.play("game_start");  // la partie démarre (pas à la reprise)
                const auto filled = [](const auto& list) { return std::count_if(list.begin(), list.end(), [](const auto& x) { return static_cast<bool>(x); }); };
                if (in_room && !l->started && filled(l->seats) > filled(seats)) audio.play("player_join");  // arrivée dans le salon
                seats = l->seats; started = l->started;
                apply_colors(l->colors);
                if (!l->online.empty()) {
                    const bool game_over = view && view->phase == "finished";
                    for (std::size_t i = 0; i < l->online.size() && i < online.size() && !game_over; ++i)
                        if (online[i] && !l->online[i] && static_cast<int>(i) + 1 != seat) {
                            toasts.push(iraklia::Toast::Kind::announce, Pseudo(static_cast<int>(i) + 1) + " est déconnecté.");
                            audio.play("player_leave");
                        } else if (!online[i] && l->online[i] && static_cast<int>(i) + 1 != seat) {
                            toasts.push(iraklia::Toast::Kind::info, Pseudo(static_cast<int>(i) + 1) + " est de retour.");
                            audio.play("player_join");
                        }
                    online = l->online;
                }
                room_rules = iraklia::RoomRules::from_json(l->rules);
                if (view) view->rules = room_rules;
            } else if (const auto* b = std::get_if<proto::BoardMsg>(&*e.msg)) {
                try { board = iraklia::board_from_json(b->board); refit(); } catch (const std::exception& ex) { say(ex.what()); }
            } else if (const auto* u = std::get_if<proto::Update>(&*e.msg)) {
                try {
                    const int was_draw = view ? view->creature_draw : -1;
                    const auto was_discard = view ? view->creature_discard.size() : 0;
                    const std::vector<iraklia::Figurine> was_figurines = view ? view->figurines : std::vector<iraklia::Figurine>{};
                    const std::optional<iraklia::GameView> prev_view = view;  // mises de la fin des enchères (animation)
                    view = iraklia::game_view_from_json(u->state);
                    if (!prev_view) refit();  // le panneau et le journal reviennent avec la partie : le plateau se replace
                    // Sons de cette mise à jour : à la suite, chaque événement après la fin du précédent.
                    std::vector<iraklia::snd::Cue> lot;
                    std::vector<std::pair<std::size_t, sf::Vector2f>> lot_coins;  // pièce de l'animation : indice du son, départ
                    std::vector<std::size_t> lot_gains;  // pièces que nous gagnons : indice de leur son
                    std::vector<std::pair<std::size_t, Loss>> lot_losses;  // pièces qui nous quittent : indice de leur son
                    std::vector<std::pair<std::size_t, RecapCoin>> lot_recap;  // pièces qui partent d'une aide de dieu
                    std::map<std::string, int> lot_recruited;  // recrues du tour par dieu, au fil du lot
                    bool lot_new_turn = false;                 // un tour a fini dans ce lot : on repart de 0
                    std::vector<std::pair<std::size_t, FadingPawn>> lot_pawns;    // pion affiché jusqu'à la fin de ses pièces
                    std::vector<std::pair<std::size_t, CardShow>> lot_cards;      // carte montrée : indice du son où elle apparaît
                    std::optional<std::size_t> chimera_card;                      // la Chimère dont on attend la copie (lot_cards)
                    std::optional<std::size_t> flash_cue;                         // dés du dernier assaut : la zone du combat s'allume avec eux
                    std::vector<std::pair<std::size_t, Mover>> lot_movers;        // déplacement : indice du son où il part
                    std::vector<std::pair<std::size_t, KrakenAnim>> lot_krakens;  // Kraken : indice du son des vagues
                    std::optional<iraklia::Hex> lot_kraken_at = prev_view ? prev_view->kraken : std::nullopt;  // sa case, au fil du lot
                    std::uint64_t toast_mark = 0;                                 // les toasts de ce lot ont un identifiant plus grand
                    std::vector<BuildingSwap> lot_swaps;  // un bâtiment devenu un autre : seul le Cyclope fait ça
                    if (prev_view && view)
                        for (const auto& [isl, slots] : view->buildings) {
                            const auto old = prev_view->buildings.find(isl);
                            if (old == prev_view->buildings.end()) continue;
                            for (std::size_t i = 0; i < slots.size() && i < old->second.size(); ++i)
                                if (slots[i] && old->second[i] && *slots[i] != *old->second[i] && *slots[i] != "metropolis" &&
                                    *old->second[i] != "metropolis")
                                    lot_swaps.push_back({isl, i, *old->second[i], *slots[i], 0.f});
                        }
                    for (const auto& t : toasts.items()) toast_mark = std::max(toast_mark, t.id);
                    // Carte d'une créature appelée : elle apparaît avec `at` (son cri, ou un repère muet pour la Chimère) ;
                    // une pause muette qui « révèle » à la fin tient le plateau et les sons suivants jusque-là.
                    const auto show_card = [&](const std::string& creature) {
                        if (creature == "chimera") lot.push_back({"", 0.f, lot.empty() ? iraklia::snd::From::list : iraklia::snd::From::prev_end});
                        lot_cards.push_back({lot.size() - 1, CardShow{creature, "", 0.f}});
                        if (creature == "chimera") chimera_card = lot_cards.size() - 1;
                        lot.push_back({"", creature == "chimera" ? iraklia::snd::kChimeraShow : iraklia::snd::kCardShow,
                                       iraklia::snd::From::prev_start, 1.f, true});
                    };
                    // La Chimère rejoue `copied` : son cri quand la carte se déchire, et la carte dessous.
                    const auto chimera_copied = [&](const std::string& copied) {
                        if (!chimera_card || copied.empty() || copied == "chimera") return;
                        auto& [anchor, card] = lot_cards[*chimera_card];
                        card.under = copied;
                        // le cri juste après le repère ; la pause qui suit repart de lui
                        lot.insert(lot.begin() + static_cast<std::ptrdiff_t>(anchor) + 1,
                                   iraklia::snd::Cue{"creature_" + copied, iraklia::snd::kChimeraTear, iraklia::snd::From::prev_start});
                        lot[anchor + 2].at = iraklia::snd::kChimeraShow - iraklia::snd::kChimeraTear;
                        for (std::size_t k = *chimera_card + 1; k < lot_cards.size(); ++k) ++lot_cards[k].first;
                        chimera_card.reset();
                    };
                    const auto add_sounds = [&](std::vector<iraklia::snd::Cue> cues) {
                        if (cues.empty()) return;
                        if (!lot.empty() && cues[0].from == iraklia::snd::From::list) cues[0].from = iraklia::snd::From::prev_end;
                        lot.insert(lot.end(), cues.begin(), cues.end());
                    };
                    iraklia::snd::Context sound_ctx{seat, "", {}};
                    for (const auto& f : was_figurines) if (f.creature == "minotaur") sound_ctx.minotaur_islands.push_back(f.island);
                    std::map<std::string, iraklia::BidInfo> lot_bids = prev_view ? prev_view->bids : std::map<std::string, iraklia::BidInfo>{};
                    if (sound_order.empty() && view->phase == "actions") { sound_order = view->action_order; sound_cursor = view->action_cursor; }
                    const auto signature = [&] {  // dieu qui commence son tour
                        if (sound_cursor >= 0 && sound_cursor < static_cast<int>(sound_order.size()))
                            add_sounds({{iraklia::snd::god_signature(sound_order[static_cast<std::size_t>(sound_cursor)].second)}});
                    };
                    bool reshuffled = false;
                    if (was_draw >= 0 && view->creature_draw > was_draw && view->creature_discard.size() < was_discard) {
                        shuffling = true;  // la défausse est repartie dans la pioche (Chimère) ; départ calé sur son son
                        shuffle_at = anim_now;
                        reshuffled = true;
                    }
                    const bool shuffled_now = reshuffled;  // (reshuffled est remis à faux une fois annoncé)
                    // Récit d'un achat de créature : l'achat, puis ce qu'il a fait (effets, déplacements, prises),
                    // en un seul toast de 10 s, illustré au survol (carte, îles et cases sur le plateau).
                    struct Story {
                        int player = 0, cost = 0;
                        std::string creature, copied;
                        std::vector<std::string> lines;
                        std::vector<int> islands;
                        std::vector<std::array<int, 2>> cells;
                        bool cancel_announced = false;  // FigurinesCancelled reçu (serveur 1.0.4)
                    };
                    std::optional<Story> story;
                    const auto number_after = [](const std::string& s, const std::string& key) -> std::optional<int> {
                        const auto at = s.find(key);
                        if (at == std::string::npos) return std::nullopt;
                        std::size_t i = at + key.size();
                        int n = 0; bool any = false;
                        while (i < s.size() && s[i] >= '0' && s[i] <= '9') { n = n * 10 + (s[i] - '0'); ++i; any = true; }
                        return any ? std::optional<int>(n) : std::nullopt;
                    };
                    const auto flush_story = [&] {
                        if (!story) return;
                        const auto who_cap = [&](int p) { return p == seat ? std::string("Vous") : Pseudo(p); };
                        std::string text = who_cap(story->player) + (story->player == seat ? " achetez " : " achète ") +
                                           iraklia::creature_name(story->creature) + " (" + std::to_string(story->cost) + " PO)";
                        if (story->creature == "chimera")
                            text += story->copied.empty() ? "." : " et copie " + iraklia::creature_name(story->copied) + ".";
                        else text += ".";
                        for (const auto& l : story->lines) text += "\n" + l;
                        if (story->creature == "chimera" && reshuffled) {
                            text += "\nLa défausse est remélangée dans la pioche (" + std::to_string(view->creature_draw) + " cartes).";
                            reshuffled = false;  // annoncé ici, pas de toast à part
                        }
                        auto& t = toasts.push(story->player == seat ? iraklia::Toast::Kind::info : iraklia::Toast::Kind::announce, text, 10.f);
                        t.creature = story->copied.empty() ? story->creature : story->copied;
                        t.islands = story->islands;
                        t.cells = story->cells;
                        t.cycle = view->cycle;
                        story.reset();
                    };
                    view->rules = room_rules;
                    started = true;
                    // Les toasts de cette mise à jour forment un groupe : un retour en arrière les grise.
                    if (!u->events.empty()) toasts.begin_group();
                    for (const auto& ev : u->events) {
                        if (logfile) logfile << ev.dump() << '\n';
                        log.push_back(describe_event(ev));
                        if (log.size() > 200) log.erase(log.begin());
                        const std::string type = ev.value("_", "");
                        if (type == "TurnRewound") {  // les sons des coups annulés qui n'ont pas encore sonné se taisent
                            audio.cancel_pending();
                            lot.clear(); lot_coins.clear(); lot_gains.clear(); lot_losses.clear(); lot_pawns.clear(); lot_cards.clear(); chimera_card.reset(); lot_movers.clear(); lot_krakens.clear();
                            flying_coins.clear(); incoming_coins.clear(); lost_coins.clear(); recap_coins.clear(); recruit_marks.clear(); building_swaps.clear(); fading_pawns.clear(); card_shows.clear(); movers.clear(); kraken_anims.clear();
                            held_steps.clear();
                            lot_recap.clear(); lot_recruited.clear(); lot_new_turn = false; flash_cue.reset();
                            // repères du combat dans le lot effacé : la scène et ses dés se montrent sans attendre
                            combat.appear_cue = -1;
                            if (combat.appear_at > 1e8f) combat.appear_at = anim_now;
                            for (auto& l : combat.lines) l.cue = -1;
                        }
                        if (type == "BidPlaced") lot_bids[ev.value("god", "")] = {ev.value("player", 0), ev.value("amount", 0)};
                        if (type == "OfferingsPaid" && prev_view) {
                            // Animation de fin d'enchères : dieu par dieu (ordre de la piste), les pièces de chaque offrande.
                            std::map<int, int> paid;
                            for (const auto& pay : ev.value("payments", json::array()))
                                if (pay.is_array() && pay.size() == 2) paid[pay[0].get<int>()] = pay[1].get<int>();
                            iraklia::GameView at_bids = *prev_view;
                            at_bids.bids = lot_bids;
                            // Ce que coûte chaque mise : le paiement du joueur réparti entre ses dieux (2 à 2 joueurs).
                            std::map<std::string, int> god_cost;
                            for (const auto& [player, total] : paid) {
                                std::vector<std::string> gods;
                                std::vector<int> amounts;
                                for (const auto& god : prev_view->gods_visible)
                                    if (const auto b = lot_bids.find(god); b != lot_bids.end() && god != "apollo" && b->second.player == player) {
                                        gods.push_back(god);
                                        amounts.push_back(b->second.amount);
                                    }
                                const auto split = iraklia::snd::split_payment(amounts, total);
                                for (std::size_t g = 0; g < gods.size(); ++g) god_cost[gods[g]] = split[g];
                            }
                            for (const auto& god : prev_view->gods_visible) {
                                const auto bid = lot_bids.find(god);
                                if (bid == lot_bids.end() || god == "apollo") continue;
                                const int cost = god_cost.contains(god) ? god_cost[god] : 0;
                                const auto pawn = iraklia::bid_pawn_center(at_bids, track_area(), god);
                                if (cost <= 0 || !pawn) continue;
                                std::vector<iraklia::snd::Cue> coins;
                                iraklia::snd::append_coins(coins, cost, !lot.empty(), lot.empty() ? 0.f : 0.3f);
                                const std::size_t first = lot.size();
                                lot.insert(lot.end(), coins.begin(), coins.end());
                                for (std::size_t k = first; k < lot.size(); ++k) {
                                    lot_coins.emplace_back(k, *pawn);
                                    if (bid->second.player == seat) lot_losses.emplace_back(k, Loss::offering);
                                }
                                lot_pawns.emplace_back(lot.size() - 1, FadingPawn{*pawn, bid->second.player, 0.f});
                            }
                        }
                        // La Chimère rejoue une créature : laquelle, d'après ce qu'elle fait (comme le récit du toast).
                        if (sound_ctx.creature == "chimera") {
                            std::string copied;
                            if (type == "CreatureEffect" && ev.value("creature", "") != "chimera") copied = ev.value("creature", "");
                            else if (type == "TroopsMoved") copied = "pegasus";
                            else if (type == "FleetsMoved") copied = "sylph";
                            else if (type == "Built" || type == "MetropolisCreated") copied = "cyclops";
                            if (!copied.empty()) {
                                chimera_copied(copied);
                                sound_ctx.creature = copied;  // Pégase, Zéphyr : leur déplacement reste muet
                            }
                        }
                        const std::size_t before_sounds = lot.size();
                        add_sounds(iraklia::snd::event_sounds(ev, sound_ctx));
                        {   // nos gains : chaque tintement est une pièce qui entre dans notre réserve
                            const std::string cr = ev.value("creature", "");
                            const bool gain = ev.value("player", 0) == seat &&
                                              (type == "IncomeReceived" || type == "ApolloIncome" ||
                                               (type == "CreatureEffect" && (cr == "griffin" || cr == "fates" || cr == "sphinx")));
                            if (gain)
                                for (std::size_t k = before_sounds; k < lot.size(); ++k)
                                    if (lot[k].id == "coin") lot_gains.push_back(k);
                            // le Griffon d'un autre nous vole : chaque pièce part de notre réserve à son tintement
                            if (type == "CreatureEffect" && cr == "griffin" && ev.value("player", 0) != seat)
                                if (const auto g = griffin_theft(ev.value("detail", "")); g && (*g)[1] == seat)
                                    for (std::size_t k = before_sounds; k < lot.size(); ++k)
                                        if (lot[k].id == "coin") lot_losses.emplace_back(k, Loss::stolen);
                            // nos achats : une pièce quitte la réserve à chaque tintement (un recrutement : de l'aide du dieu,
                            // dessinée plus bas ; ici seul le compteur)
                            if (ev.value("player", 0) == seat && (type == "Recruited" || type == "Built" || type == "CreatureBought"))
                                for (std::size_t k = before_sounds; k < lot.size(); ++k)
                                    if (lot[k].id == "coin") lot_losses.emplace_back(k, type == "Recruited" ? Loss::offering : Loss::spent);
                            if (type == "TurnEnded") { lot_recruited.clear(); lot_new_turn = true; }
                            if (type == "Recruited" && (prev_view || view)) {  // pièces du prix, depuis l'aide du dieu
                                const std::string unit = ev.value("unit", "");
                                const std::string g = unit == "fleet" ? "poseidon" : unit == "troop" ? "ares" : unit == "priest" ? "zeus" : "athena";
                                const iraklia::GameView& at = prev_view ? *prev_view : *view;
                                if (!lot_recruited.contains(g))
                                    lot_recruited[g] = !lot_new_turn && at.acting_god() == std::optional<std::string>(g) ? at.turn_recruited : 0;
                                std::vector<std::size_t> coins;
                                for (std::size_t k = before_sounds; k < lot.size(); ++k) if (lot[k].id == "coin") coins.push_back(k);
                                std::size_t next = 0;
                                for (int u = 0; u < std::max(1, ev.value("count", 1)); ++u) {
                                    const int cell = lot_recruited[g]++;
                                    float size = 0.f;
                                    for (const auto& pos : iraklia::recruit_coin_centers(at, track_area(), g, cell, &size))
                                        if (next < coins.size()) lot_recap.emplace_back(coins[next++], RecapCoin{g, cell, pos, size, 0.f});
                                }
                            }
                        }
                        if (type == "CreatureBought") show_card(ev.value("creature", ""));
                        if (type == "CreatureEffect" && ev.value("creature", "") == "kraken") {
                            const std::string detail = ev.value("detail", "");
                            const auto x = number_after(detail, "Hex(x="), y = number_after(detail, ", y=");
                            if (x && y && lot.size() > before_sounds) {
                                KrakenAnim k;
                                k.from = lot_kraken_at;
                                k.to = iraklia::Hex{*x, *y};
                                const auto comma = detail.rfind(", ");
                                k.eats = comma != std::string::npos && iraklia::snd::leading_number(detail.substr(comma)) > 0;
                                const auto hex_of = [](const json& j) -> std::optional<iraklia::Hex> {
                                    if (!j.is_array() || j.size() != 2 || !j[0].is_number_integer() || !j[1].is_number_integer()) return std::nullopt;
                                    return iraklia::Hex{j[0].get<int>(), j[1].get<int>()};
                                };
                                if (const auto first = ev.contains("start") ? hex_of(ev["start"]) : std::nullopt;
                                    first && ev.contains("path") && ev["path"].is_array()) {
                                    k.route.push_back(*first);
                                    for (const auto& step : ev["path"])
                                        if (const auto h = hex_of(step)) k.route.push_back(*h);
                                    if (k.route.back() != k.to) k.route.clear();  // chemin incohérent : l'ancienne glissade
                                    else k.glide = iraklia::snd::kraken_glide(ev);
                                }
                                lot_krakens.push_back({before_sounds, k});
                                lot_kraken_at = k.to;
                            }
                        }
                        if ((type == "FleetsMoved" || type == "TroopsMoved") && board) {
                            // Le déplacement part avec son son (ou un repère muet : Pégase, Zéphyr) ; la suite attend l'arrivée.
                            Mover mv;
                            mv.player = ev.value("player", 0);
                            if (type == "FleetsMoved") {
                                const auto hex = [](const json& j) { return iraklia::Hex{j.at(0).get<int>(), j.at(1).get<int>()}; };
                                if (ev.contains("origin") && ev["origin"].is_array()) mv.path.push_back(hex(ev["origin"]));
                                for (const auto& c : ev.value("path", json::array())) if (c.is_array() && c.size() == 2) mv.path.push_back(hex(c));
                                // combien de navires : ce qui manque au départ (le serveur ne le dit pas)
                                int before = 1, left = 0;
                                if (!mv.path.empty()) {
                                    if (prev_view)
                                        if (const auto w = prev_view->fleets.find(mv.path.front()); w != prev_view->fleets.end() && w->second.first == mv.player)
                                            before = w->second.second;
                                    if (const auto n = view->fleets.find(mv.path.front()); n != view->fleets.end() && n->second.first == mv.player)
                                        left = n->second.second;
                                }
                                mv.count = std::max(1, before - left);
                                mv.duration = kFleetStep * static_cast<float>(std::max<std::size_t>(1, mv.path.size() - 1));
                            } else {
                                mv.fleet = false;
                                mv.from_island = ev.value("origin", 0);
                                mv.to_island = ev.value("destination", 0);
                                mv.count = std::max(1, ev.value("count", 1));
                                mv.duration = kTroopMove;
                            }
                            if ((mv.fleet && mv.path.size() >= 2) || (!mv.fleet && mv.from_island && mv.to_island)) {
                                // Ce pas reprend-il la flotte que le pas précédent vient d'amener ici ? Alors même flotte
                                // (même nombre de navires), sans pause ni fantôme à la jonction.
                                if (mv.fleet)
                                    for (std::size_t k = lot_movers.size(); k-- > 0;) {
                                        auto& prev = lot_movers[k].second;
                                        if (!prev.fleet || prev.player != mv.player || prev.successor >= 0) continue;
                                        if (prev.path.back() == mv.path.front()) {
                                            prev.successor = static_cast<int>(lot_movers.size());
                                            prev.ease_out = false;
                                            mv.ease_in = false;
                                            mv.count = prev.count;
                                        }
                                        break;
                                    }
                                if (lot.size() == before_sounds) lot.push_back({"", 0.f, lot.empty() ? iraklia::snd::From::list : iraklia::snd::From::prev_end});
                                lot_movers.push_back({lot.size() - 1, mv});
                                lot.push_back({"", mv.duration, iraklia::snd::From::prev_start, 1.f, true});  // arrivée : le plateau suit
                            }
                        }
                        if (type == "Recruited" && prefs.quotes && ev.value("player", 0) == seat) {  // nos achats seulement
                            const std::string unit = ev.value("unit", "");
                            if (unit == "priest" || unit == "philosopher")
                                if (const auto* q = quotes.draw(unit, sound_rng)) {
                                    auto& t = toasts.push(iraklia::Toast::Kind::info, iraklia::quote_toast(unit, ev.value("count", 1), *q), 10.f);
                                    t.cycle = view->cycle;
                                    if (!q->voice.empty() && !sounds_dir.empty() && !audio.narrating())  // jamais deux à la fois
                                        pending_narration = PendingNarration{t.id, sounds_dir + "/citations/" + q->voice};
                                    else trace("citation sans voix (" + std::string(q->voice.empty() ? "pas de fichier" : sounds_dir.empty() ? "pas de sons" : "une voix déjà lue") + ")");
                                }
                        }
                        if (type == "CreatureBought") sound_ctx.creature = ev.value("creature", "");
                        if (type == "ActionsStarted") {
                            sound_order.clear();
                            for (const auto& o : ev.value("order", json::array()))
                                if (o.is_array() && o.size() == 2) sound_order.emplace_back(o[0].get<int>(), o[1].get<std::string>());
                            sound_cursor = 0;
                            signature();
                        } else if (type == "TurnEnded") {
                            sound_ctx.creature.clear();
                            if (sound_cursor >= 0 && sound_cursor < static_cast<int>(sound_order.size())) {
                                const std::string before = sound_order[static_cast<std::size_t>(sound_cursor)].second;
                                ++sound_cursor;
                                if (sound_cursor < static_cast<int>(sound_order.size()) && sound_order[static_cast<std::size_t>(sound_cursor)].second != before)
                                    signature();
                            }
                            if (sound_cursor >= static_cast<int>(sound_order.size())) sound_cursor = -1;
                        }
                        if (type == "TurnEnded" && ev.value("player", 0) == seat) clear_selection();  // fin de mon tour : plus de sélection
                        if (type == "TurnRewound") {
                            // Annulation du tour : l'état reçu est celui d'avant les coups annulés. On oublie
                            // ce qui dépendait d'eux (sélection, saisie, animations, combat affiché) et on le dit.
                            flush_story();
                            const int pl = ev.value("player", 0), n = ev.value("undone", 0);
                            // Le pion gratuit de Zeus ou d'Athéna, recruté tout seul au début du tour : s'il vient d'être
                            // annulé, il revient aussitôt (il fait partie du tour, on ne le perd pas avec un Ctrl+Z de trop).
                            if (pl == seat) auto_recruit_key = -1;
                            toasts.mark_undone(static_cast<std::size_t>(std::max(n, 0)));
                            clear_selection();
                            reset_input();
                            pending = {};
                            figurine_confirm.reset();
                            shuffling = false;
                            combat = {};
                            const std::string count = std::to_string(n) + (n > 1 ? " coups" : " coup");
                            const std::string text =
                                pl == seat ? (ev.value("all", false) ? "Retour en arrière : vous recommencez votre tour (" + count + " annulé" + (n > 1 ? "s" : "") + ")."
                                                                      : "Retour en arrière : votre dernier coup est annulé.")
                                           : "Retour en arrière : " + Pseudo(pl) + (ev.value("all", false) ? " recommence son tour (" : " annule (") + count + ").";
                            auto& t = toasts.push(pl == seat ? iraklia::Toast::Kind::info : iraklia::Toast::Kind::announce, text);
                            t.cycle = view->cycle;
                        }
                        if (type == "CreatureBought") {
                            flush_story();
                            story = Story{ev.value("player", 0), ev.value("cost", 0), ev.value("creature", ""), "", {}, {}, {}};
                        } else if (type == "TurnEnded") {
                            flush_story();
                        } else if (story) {
                            const std::string creature = ev.value("creature", "");
                            const auto infer = [&](const char* c) { if (story->creature == "chimera" && story->copied.empty()) story->copied = c; };
                            if (type == "FigurinesCancelled") {  // deux figurines sur une île : les deux cartes à la défausse
                                const int isl = ev.value("island", 0);
                                if (isl && std::ranges::find(story->islands, isl) == story->islands.end()) story->islands.push_back(isl);
                                story->lines.push_back(iraklia::creature_name(ev.value("placed", "")) + " et " + iraklia::creature_name(ev.value("removed", "")) +
                                                       " s'annulent sur l'île " + std::to_string(isl) + " : les deux cartes vont à la défausse.");
                                story->cancel_announced = true;
                            } else if (type == "CreatureEffect") {
                                if (story->creature == "chimera" && story->copied.empty() && creature != "chimera") story->copied = creature;
                                const std::string detail = ev.value("detail", "");
                                if (const auto isl = number_after(detail, "île ")) story->islands.push_back(*isl);
                                if (const auto x = number_after(detail, "Hex(x=")) if (const auto y = number_after(detail, ", y=")) story->cells.push_back({*x, *y});
                                const bool figurine = creature == "minotaur" || creature == "medusa" || creature == "chiron" || creature == "polyphemus";
                                // Deux figurines sur la même île s'annulent : celle posée ne reste pas, celle qui y était disparaît.
                                std::optional<int> isl = number_after(detail, "île ");
                                const bool stays = isl && std::ranges::any_of(view->figurines, [&](const iraklia::Figurine& f) { return f.creature == creature && f.island == *isl; });
                                if (figurine && story->cancel_announced) {
                                    // déjà annoncé par FigurinesCancelled
                                } else if (figurine && !stays) {  // serveur d'avant la 1.0.4 : on le déduit de l'état
                                    std::string other;
                                    for (const auto& f : was_figurines) {
                                        const bool gone = std::ranges::none_of(view->figurines, [&](const iraklia::Figurine& g) { return g.creature == f.creature && g.island == f.island; });
                                        if (gone && (!isl || f.island == *isl)) { other = f.creature; isl = f.island; break; }
                                    }
                                    if (isl && std::ranges::find(story->islands, *isl) == story->islands.end()) story->islands.push_back(*isl);
                                    story->lines.push_back(iraklia::creature_name(creature) + (other.empty() ? "" : " et " + iraklia::creature_name(other)) +
                                                           " s'annulent" + (isl ? " sur l'île " + std::to_string(*isl) : "") + " : les deux cartes vont à la défausse.");
                                } else if (creature == "griffin") {
                                    story->lines.push_back(log.back());
                                } else {
                                    story->lines.push_back(iraklia::creature_name(creature) + (detail.empty() ? "" : " : " + name_players(detail)));
                                }
                            } else if (type == "TroopsMoved") {
                                infer("pegasus");
                                story->islands.push_back(ev.value("origin", 0));
                                story->islands.push_back(ev.value("destination", 0));
                                story->lines.push_back(log.back());
                            } else if (type == "FleetsMoved") {
                                infer("sylph");
                                if (ev.contains("path") && ev["path"].is_array())
                                    for (const auto& c : ev["path"]) if (c.is_array() && c.size() == 2) story->cells.push_back({c[0].get<int>(), c[1].get<int>()});
                                story->lines.push_back(log.back());
                            } else if (type == "Built" || type == "MetropolisCreated") {
                                infer("cyclops");
                                story->islands.push_back(ev.value("island", 0));
                                story->lines.push_back(log.back());
                            } else if (type == "IslandCaptured" || type == "BattleStarted") {
                                if (type == "IslandCaptured") story->islands.push_back(ev.value("island", 0));
                                story->lines.push_back(log.back());
                            }
                        }
                        // Revenus : ceux du début de cycle (prospérité) et ceux d'Apollon, avec l'or qu'on a ensuite.
                        if ((type == "IncomeReceived" || type == "ApolloIncome") && ev.value("player", 0) == seat) {
                            const int amount = ev.value("amount", 0);
                            const auto me = view->player(seat);
                            std::string msg = type == "ApolloIncome" ? "Apollon vous rapporte " + std::to_string(amount) + " PO"
                                                                     : "Revenus du cycle " + std::to_string(view->cycle) + " : +" + std::to_string(amount) + " PO";
                            if (type == "ApolloIncome" && ev.contains("island") && ev["island"].is_number() && ev["island"].get<int>() > 0)
                                msg += ", et la corne d'abondance sur l'île " + std::to_string(ev["island"].get<int>());
                            if (me && me->gold) msg += ". Vous avez " + std::to_string(*me->gold) + " PO.";
                            else msg += ".";
                            toasts.push(iraklia::Toast::Kind::info, msg);
                        }
                        if (type == "BattleStarted" && ev.value("defender", 0) == seat)
                            toasts.push(iraklia::Toast::Kind::announce, "Vous êtes attaqué par " + pseudo(ev.value("attacker", 0)) + " !");
                        if (type == "BattleStarted") {
                            combat = {};
                            combat.show = true;
                            combat.kind = ev.value("kind", "");
                            combat.where = ev.at("where");
                            combat.attacker = ev.value("attacker", 0);
                            combat.defender = ev.value("defender", 0);
                            combat.attackers0 = ev.value("attackers", 0);
                            if (lot.size() >= 2) {  // les deux repères muets de BattleStarted : apparition, puis les dés
                                combat.appear_cue = static_cast<int>(lot.size() - 2);
                                combat.appear_at = 1e9f;  // cachée jusqu'à son repère
                            }
                            flash = {combat.kind, combat.where, 0.f};
                        } else if (type == "AssaultResolved") {
                            combat.show = true;
                            if (!combat.where.is_null()) flash = {combat.kind, combat.where, 0.f};
                            if (lot.size() >= 2) flash_cue = lot.size() - 2;  // la zone s'allume avec les dés (puis le choc)
                            combat.options.clear();
                            combat.lines.push_back({ev.value("attacker", 0), ev.value("defender", 0), ev.value("attacker_roll", 0), ev.value("defender_roll", 0),
                                                    ev.value("defense_bonus", 0), ev.value("attackers_before", 0), ev.value("defenders_before", 0),
                                                    ev.value("attackers_left", 0), ev.value("defenders_left", 0), -1.f});
                            if (lot.size() >= 2) { combat.lines.back().cue = static_cast<int>(lot.size() - 2); combat.lines.back().roll_at = -1.f; }
                        } else if (type == "RetreatOffered") {
                            combat.options_player = ev.value("player", 0);
                            combat.options.clear();
                            for (const auto& o : ev.at("options")) combat.options.push_back(o);
                        } else if (type == "Retreated") {
                            combat.options.clear();
                            combat.retreat_player = ev.value("player", 0);
                            combat.retreat_to = ev.contains("to") ? ev["to"] : json();
                            combat.result = ev.value("player", 0) == seat ? std::string("Vous battez en retraite.") : Pseudo(ev.value("player", 0)) + " bat en retraite.";
                            combat.result_at = -1.f;
                        } else if (type == "BattleEnded") {
                            combat.options.clear();
                            const bool annihilated = ev.at("winner").is_null();
                            combat.result = annihilated ? "Les deux camps sont anéantis : la case reste vide."
                                                         : (ev.at("winner").get<int>() == seat ? std::string("Victoire") : "Victoire de " + pseudo(ev.at("winner").get<int>())) +
                                                               (ev.value("how", "") == "retreat" ? " (l'adversaire s'est retiré)." : " (adversaire éliminé).");
                            combat.result_at = -1.f;
                            // Résumé du combat dans un toast : où, qui contre qui, le gagnant, les pertes, la retraite ;
                            // au survol, le lieu et, s'il y a eu retraite, où sont partis les pions.
                            const bool sea = combat.kind == "sea";
                            std::string where_txt;
                            std::vector<int> t_islands;
                            std::vector<std::array<int, 2>> t_cells;
                            if (sea && combat.where.is_array() && combat.where.size() == 2) {
                                t_cells.push_back({combat.where[0].get<int>(), combat.where[1].get<int>()});
                                where_txt = "Combat naval";
                            } else if (combat.where.is_number()) {
                                t_islands.push_back(combat.where.get<int>());
                                where_txt = "Combat sur l'île " + std::to_string(combat.where.get<int>());
                            }
                            std::string text = where_txt + " : " + Pseudo(combat.attacker) + " attaque " + Pseudo(combat.defender) + ".";
                            if (!combat.lines.empty()) {
                                const auto& first = combat.lines.front();
                                const auto& last = combat.lines.back();
                                const int a_lost = std::max(0, first.a_before - last.a_left), d_lost = std::max(0, first.d_before - last.d_left);
                                const char* unit = sea ? "flotte" : "troupe";
                                const auto losses = [&](int n) { return std::to_string(n) + " " + unit + (n > 1 ? "s" : ""); };
                                text += "\n" + std::to_string(combat.lines.size()) + (combat.lines.size() > 1 ? " assauts" : " assaut") +
                                        " ; pertes : " + Pseudo(combat.attacker) + " " + losses(a_lost) + ", " + Pseudo(combat.defender) + " " + losses(d_lost) + ".";
                            }
                            if (combat.retreat_player) {
                                text += "\n" + Pseudo(combat.retreat_player) + " bat en retraite";
                                if (combat.retreat_to.is_array() && combat.retreat_to.size() == 2) {
                                    t_cells.push_back({combat.retreat_to[0].get<int>(), combat.retreat_to[1].get<int>()});
                                    text += " vers une case voisine.";
                                } else if (combat.retreat_to.is_number()) {
                                    t_islands.push_back(combat.retreat_to.get<int>());
                                    text += " vers l'île " + std::to_string(combat.retreat_to.get<int>()) + ".";
                                } else text += ".";
                            }
                            text += "\n" + (annihilated ? std::string("Les deux camps sont anéantis.")
                                                         : "Victoire de " + Pseudo(ev.at("winner").get<int>()) + ".");
                            // Île prise par le combat : le serveur n'envoie pas d'événement de prise (seulement pour une île
                            // vide) ; on le dit ici, avec ce qu'il y a dessus et les Métropoles du vainqueur.
                            if (!sea && !annihilated && combat.where.is_number() && ev.at("winner").get<int>() == combat.attacker) {
                                const int isl = combat.where.get<int>(), w = combat.attacker;
                                int metros = 0;
                                std::vector<std::string> on_island;
                                for (const auto& [i2, slots] : view->buildings) {
                                    const auto o = view->island_owner.find(i2);
                                    for (const auto& bld : slots) {
                                        if (!bld) continue;
                                        if (o != view->island_owner.end() && o->second == w && *bld == "metropolis") ++metros;
                                        if (i2 == isl) {
                                            const std::string& n = *bld;
                                            on_island.push_back(n == "metropolis" ? "sa Métropole" : n == "temple" ? "un Temple" : n == "port" ? "un Port"
                                                                : n == "fortress" ? "une Forteresse" : n == "university" ? "une Université" : n);
                                        }
                                    }
                                }
                                text += "\n" + Pseudo(w) + " prend l'île " + std::to_string(isl);
                                for (std::size_t b2 = 0; b2 < on_island.size(); ++b2)
                                    text += (b2 == 0 ? " avec " : b2 + 1 == on_island.size() ? " et " : ", ") + on_island[b2];
                                text += ".";
                                if (std::ranges::find(on_island, std::string("sa Métropole")) != on_island.end())
                                    text += "\n" + (w == seat ? std::string("Vous tenez") : Pseudo(w) + " tient") + " maintenant " +
                                            std::to_string(metros) + (metros > 1 ? " Métropoles." : " Métropole.");
                            }
                            const bool concerned = combat.attacker == seat || combat.defender == seat;
                            auto& t = toasts.push(concerned ? iraklia::Toast::Kind::announce : iraklia::Toast::Kind::info, text, 10.f);
                            t.islands = t_islands;
                            t.cells = t_cells;
                            t.cycle = view->cycle;
                            combat.retreat_player = 0;
                            combat.retreat_to = json();
                        }
                    }
                    flush_story();
                    // Cartes : remélange de la défausse dans la pioche (une carte par carte), ou créatures achetées au
                    // tour d'avant qui partent à la défausse (une par carte).
                    std::optional<std::size_t> shuffle_cue;  // premier son du remélange : l'animation part avec lui
                    if (shuffled_now) {
                        std::vector<iraklia::snd::Cue> cards;
                        iraklia::snd::append_shuffle(cards, view->creature_draw);
                        if (!cards.empty()) {
                            cards[0].reveal = true;  // la piste garde l'ancienne pioche jusque-là
                            shuffle_cue = lot.size();
                        }
                        add_sounds(cards);
                    } else if (prev_view && view->creature_discard.size() > was_discard &&
                               std::ranges::none_of(u->events, [](const json& ev) {
                                   const std::string t = ev.value("_", "");
                                   return t == "TrackReplaced" || t == "FigurinesCancelled" || t == "CreatureBought";
                               })) {
                        std::vector<iraklia::snd::Cue> cards;
                        iraklia::snd::append_discard(cards, static_cast<int>(view->creature_discard.size() - was_discard));
                        add_sounds(cards);
                    }
                    if (reshuffled)  // remélange sans achat de Chimère dans ce lot
                        toasts.push(iraklia::Toast::Kind::info, "La défausse est mélangée dans la pioche (" + std::to_string(view->creature_draw) + " cartes).");
                    toasts.end_group();
                    const bool mine = (view->phase == "offerings" && view->bidder() == seat) ||
                                      (view->phase == "actions" && view->actor() == seat);
                    if (mine && !was_my_turn) {
                        const auto god = view->acting_god();
                        const bool outbid = view->displaced && view->displaced->first == seat;
                        // Délogé : par qui et à combien (l'offre qui tient maintenant le dieu perdu).
                        std::string outbid_text = "Mise dépassée : misez sur un autre dieu (piste ou Apollon).";
                        if (outbid) {
                            const std::string& lost = view->displaced->second;
                            if (const auto b = view->bids.find(lost); b != view->bids.end() && b->second.player != seat)
                                outbid_text = "Mise dépassée : " + Pseudo(b->second.player) + " vous déloge de " +
                                              std::string(god_label(lost)) + " avec " + std::to_string(b->second.amount) +
                                              " PO. Misez sur un autre dieu (piste ou Apollon).";
                        }
                        // Notification hors du jeu (barre des tâches) et assombrissement autour de ce qui est à jouer.
                        if (!window.hasFocus()) iraklia::flash_taskbar(window.getNativeHandle());
                        idle_clock.restart();
                        reminded = false;
                        add_sounds({{"turn_start"}});
                        if (!(view->battle && view->battle->deciding == seat)) {
                            turn_dim = {};
                            turn_dim.active = true;
                            // après les sons qui précèdent (fin d'enchères) : le voile tombe avec « c'est à vous »
                            turn_dim.delay = lot.size() > 1 ? -1.f : 0.f;
                            if (view->phase == "actions") turn_dim.god = god.value_or("");
                            else if (outbid) { turn_dim.focus = TurnDim::Focus::outbid; turn_dim.god = view->displaced->second; }
                            else turn_dim.focus = TurnDim::Focus::track;
                        }
                        toasts.push(iraklia::Toast::Kind::turn,
                                    view->phase == "offerings"
                                        ? (outbid ? outbid_text
                                                  : "À vous de parier : cliquez une case de la piste d'un dieu, ou Apollon.")
                                    : view->battle && view->battle->deciding == seat ? "Combat : à vous de décider (retraite ou tenir bon)."
                                    : "À vous de jouer" + (god ? " (" + std::string(god_label(*god)) + ")" : std::string()) +
                                          " : clic droit sur le plateau pour agir, « Fin de tour » quand vous avez fini.");
                    }
                    if (!lot_swaps.empty()) chimera_copied("cyclops");  // la Chimère a rejoué le Cyclope (aucun autre indice)
                    if (!lot.empty()) {
                        const auto times = audio.play(lot, true);
                        float reveal = -1.f;  // départ du dernier son qui montre un résultat (+ 0,2 s : l'impact)
                        for (std::size_t k = 0; k < lot.size(); ++k) if (lot[k].reveal) reveal = std::max(reveal, times[k] + 0.2f);
                        float lot_until = 0.f;  // fin de l'étape de ce lot : le plateau montre son résultat
                        if (reveal > 0.05f && prev_view) {
                            // l'état d'avant ce coup, jusqu'à son résultat (après les étapes déjà en attente)
                            lot_until = std::max(anim_now + reveal, held_steps.empty() ? 0.f : held_steps.back().until);
                            const float step_shown = held_steps.empty() ? anim_now : held_steps.back().until;  // cette étape à l'écran
                            for (auto& [k, mv] : lot_movers) if (mv.ease_in) mv.waits_from = step_shown;
                            auto& held_view = held_steps.emplace_back(HeldStep{lot_until, prev_view}).view;
                            if (!lot_krakens.empty()) held_view->kraken.reset();  // le Kraken animé le remplace
                            // les unités qui partent quittent leur case de départ pendant le trajet
                            for (const auto& [k, mv] : lot_movers) {
                                if (!mv.ease_in) continue;  // pas enchaîné : sa flotte est déjà partie au pas d'avant
                                if (mv.fleet) {
                                    if (const auto f = held_view->fleets.find(mv.path.front()); f != held_view->fleets.end() && f->second.first == mv.player) {
                                        f->second.second -= mv.count;
                                        if (f->second.second <= 0) held_view->fleets.erase(f);
                                    }
                                } else if (const auto a = held_view->troops.find(mv.from_island); a != held_view->troops.end() && a->second.first == mv.player) {
                                    a->second.second -= mv.count;
                                    if (a->second.second <= 0) held_view->troops.erase(a);
                                }
                            }
                        }
                        for (auto [k, kr] : lot_krakens) {
                            kr.start = anim_now + times[k];
                            kr.until = std::max(kr.start + kr.glide + (kr.eats ? 1.f : 0.f), lot_until);
                            kraken_anims.push_back(kr);
                        }
                        for (std::size_t j = 0; j < lot_movers.size(); ++j) {
                            auto mv = lot_movers[j].second;
                            mv.start = anim_now + times[lot_movers[j].first];
                            mv.until = std::max(mv.start + mv.duration, lot_until);
                            if (mv.successor >= 0)  // la flotte passe au pas suivant : celui-ci s'efface à son départ
                                mv.until = anim_now + times[lot_movers[static_cast<std::size_t>(mv.successor)].first];
                            movers.push_back(mv);
                        }
                        const float at = reveal > 0.f ? anim_now + reveal : 0.f;
                        if (combat.appear_cue >= 0 && static_cast<std::size_t>(combat.appear_cue) < times.size()) {
                            combat.appear_at = anim_now + times[static_cast<std::size_t>(combat.appear_cue)];
                            combat.appear_cue = -1;
                        }
                        for (auto& l : combat.lines)  // chaque assaut à son tour : ses dés, puis son choc
                            if (l.cue >= 0 && static_cast<std::size_t>(l.cue) + 1 < times.size()) {
                                l.roll_at = anim_now + times[static_cast<std::size_t>(l.cue)];
                                l.reveal = anim_now + times[static_cast<std::size_t>(l.cue) + 1] + 0.2f;
                                l.cue = -1;
                            }
                        for (auto& l : combat.lines) if (l.reveal < 0.f) { l.reveal = at; l.cue = -1; if (l.roll_at < 0.f) l.roll_at = std::max(0.f, at - 0.6f); }
                        if (combat.result_at < 0.f) combat.result_at = at;
                        for (const auto& [k, from] : lot_coins) flying_coins.push_back({from, anim_now + times[k]});
                        for (const auto k : lot_gains)  // la pièce entre dans la réserve avec son tintement
                            incoming_coins.push_back({anim_now + std::max(0.f, times[k] - kCoinFall)});
                        for (const auto& [k, kind] : lot_losses) lost_coins.push_back({anim_now + times[k], kind});
                        if (logfile && !lot_losses.empty())  // diagnostic : le compteur de PO suit-il les tintements ?
                            logfile << "[anim] " << lot_losses.size() << " PO perdues, de +" << times[lot_losses.front().first] << " s à +"
                                    << times[lot_losses.back().first] << " s ; plateau retenu jusqu'à +" << (lot_until > 0.f ? lot_until - anim_now : 0.f)
                                    << " s" << '\n';
                        for (auto [k, rc] : lot_recap) { rc.start = anim_now + times[k]; recap_coins.push_back(std::move(rc)); }
                        for (auto sw : lot_swaps) {  // avec le résultat (le cri), quand le plateau change
                            sw.start = std::max(anim_now, lot_until > 0.f ? lot_until - 0.2f : anim_now);
                            building_swaps.push_back(std::move(sw));
                        }
                        for (auto [k, pawn] : lot_pawns) { pawn.until = anim_now + times[k] + 0.3f; fading_pawns.push_back(pawn); }
                        for (auto [k, card] : lot_cards) { card.start = anim_now + times[k]; card_shows.push_back(card); }
                        if (shuffle_cue && *shuffle_cue < times.size()) shuffle_at = anim_now + times[*shuffle_cue];
                        if (flash_cue && *flash_cue < times.size()) flash.t = -times[*flash_cue];  // négatif : pas encore
                        // Les toasts du lot (récit d'un achat, revenus...) arrivent avec le résultat, pas avant : un âge
                        // négatif les garde hors de l'écran (la Chimère ne dit pas qui elle rejoue avant de se déchirer).
                        if (reveal > 0.05f)
                            for (auto& t : toasts.items())
                                if (t.id > toast_mark) t.age = std::min(t.age, -reveal);
                        if (turn_dim.active && turn_dim.delay < 0.f) {
                            turn_dim.delay = times.back();  // « turn_start », le dernier son du lot
                            turn_dim.clock.restart();
                        }
                    }
                    // Repères du combat restés sans temps (lot sans son, ou repère hors du lot) : tout de suite, sinon la
                    // scène resterait cachée (pas de Fuir ni de Combattre) ou ne s'en irait jamais.
                    if (combat.appear_cue >= 0 || combat.appear_at > 1e8f) { combat.appear_cue = -1; combat.appear_at = anim_now; }
                    for (auto& l : combat.lines)
                        if (l.reveal < 0.f) { l.cue = -1; l.reveal = anim_now; if (l.roll_at < 0.f) l.roll_at = std::max(0.f, anim_now - 0.6f); }
                    if (!combat.result.empty() && combat.result_at < 0.f) combat.result_at = anim_now;
                    was_my_turn = mine;
                    // Une mise à jour d'un autre joueur ne doit pas effacer la saisie en cours.
                    if (awaiting_reply || !mine) reset_input();
                    awaiting_reply = false;
                } catch (const std::exception& ex) { toasts.end_group(); say(std::string("état invalide : ") + ex.what()); }
            } else if (const auto* err = std::get_if<proto::Error>(&*e.msg)) {
                say("ERREUR : " + err->reason);
                audio.play("ui_refuse");
                awaiting_reply = false;
                toasts.push(iraklia::Toast::Kind::error, err->reason.empty() ? "Le serveur a refusé la demande (sans précision)." : err->reason);
            }
        }

        // Contenus partagés par le menu F1 (à retirer à terme), l'accueil et la fenêtre des réglages.
        // Connexion : serveur, salon, nom, places, variantes, Rejoindre / Reprendre ma place, et le salon rejoint.
        const auto draw_connection_form = [&] {
            ImGui::BeginDisabled(in_room);
            ImGui::InputText("Serveur", url, sizeof url);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("L'adresse seule (127.0.0.1:8765, iraklia.tchkll.fr/ws). Sans port : connexion chiffrée seulement ;\n"
                                                          "avec un port : chiffrée puis en clair (en clair d'abord sur une adresse locale).");
            ImGui::InputText("Salon", room, sizeof room);
            ImGui::InputText("Nom", name, sizeof name);
            ImGui::SetNextItemWidth(80);
            ImGui::InputInt("Places", &players);
            players = std::clamp(players, 2, 5);
            if (ImGui::TreeNode("Variantes")) {
                ImGui::TextDisabled("Pour un nouveau salon : un salon existant garde les siennes.");
                ImGui::SetNextItemWidth(170);
                ImGui::Combo("Plafond d'offrande", &pick_bid_cap, "aucun (officiel)\0" "20\0" "25 (Legendary)\0" "10 (2 joueurs)\0");
                ImGui::Checkbox("Matériel limité : 18 Prêtres, 17 Philosophes", &pick_old_material);
                ImGui::Checkbox("Zéphyr : un seul déplacement (10 cases)", &pick_zephyr_jump);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Tout ou partie d'une flotte, en un seul déplacement jusqu'à 10 cases,\n"
                                      "au lieu de 10 pas d'une case partagés entre les flottes.");
                ImGui::Checkbox("Chimère sans remélange", &pick_no_reshuffle);
                ImGui::Checkbox("Pas de ramassage de navires", &pick_no_pickup);
                ImGui::Checkbox("Rivage d'un Polyphème traversable", &pick_polyphemus_passage);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("On le traverse sans s'y arrêter (lecture littérale du livret de base).");
                ImGui::Checkbox("Figurines cumulables sur une île", &pick_figurines_coexist);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Deux figurines posées sur la même île restent toutes les deux\n(règle officielle : elles s'annulent et partent à la défausse).");
                ImGui::TreePop();
            }
            if (ImGui::Button("Rejoindre")) {
                join_token.reset();
                // adresse sans protocole : le client essaie wss:// puis ws:// (net.cpp)
                std::snprintf(url, sizeof url, "%s", iraklia::server_address(url).c_str());
                if (net.connected() && net.url() == url) net.send(proto::Join{room, name, players, std::nullopt, chosen_rules()});
                else { join_when_connected = true; net.connect(url); }
            }
            // Reprendre vise toujours le serveur de la session (quel que soit le champ « Serveur », qu'un
            // lien ?url= du client navigateur a pu remplir) : le jeton ne part jamais ailleurs.
            if (!saved.token.empty()) {
                ImGui::SameLine();
                if (ImGui::Button("Reprendre ma place")) {
                    join_token = saved.token;
                    std::snprintf(url, sizeof url, "%s", iraklia::server_address(saved.url).c_str());
                    std::snprintf(room, sizeof room, "%s", saved.room.c_str());
                    if (net.connected() && net.url() == iraklia::server_address(saved.url)) net.send(proto::Join{room, name, players, join_token, chosen_rules()});
                    else { join_when_connected = true; net.connect(saved.url); }
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Salon « %s » sur %s", saved.room.c_str(), iraklia::server_address(saved.url).c_str());
            }
            ImGui::EndDisabled();
            if (in_room) {
                ImGui::Text("Salon « %s » - vous êtes %s (%s)", room, pseudo(seat).c_str(), player_name(seat));
                for (std::size_t i = 0; i < seats.size(); ++i)
                    ImGui::TextColored(imcolor(static_cast<int>(i) + 1), "%zu. %s", i + 1,
                                       seats[i] ? seats[i]->c_str() : "(libre)");
                if (!started) ImGui::TextUnformatted("En attente des autres joueurs…");
                const auto variants = room_rules.variants();
                if (variants.empty()) ImGui::TextDisabled("Règles officielles");
                else {
                    ImGui::TextUnformatted("Variantes :");
                    for (const auto& v : variants) ImGui::BulletText("%s", v.c_str());
                }
            }
        };
        // Réglages d'affichage.
        const auto draw_display_settings = [&] {
            bool persistent = toasts.persistent();
            if (ImGui::Checkbox("Annonces persistantes (clic droit pour fermer)", &persistent)) {
                toasts.set_persistent(persistent);
                prefs.persistent_toasts = persistent;
                save_prefs(prefs);
            }
            bool ingots = prefs.ingot_horns;
            if (ImGui::Checkbox("Cornes d'abondance en lingots d'or", &ingots)) {
                prefs.ingot_horns = ingots;
                iraklia::set_prosperity_ingots(ingots);
                save_prefs(prefs);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Sur le plateau et la case d'Apollon : des lingots d'or au lieu de la corne.");
            if (ImGui::Checkbox("Prévenir quand on construit sur la future Métropole", &prefs.city_warning)) save_prefs(prefs);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Menu Construire : une ligne quand la case sera recouverte par la Métropole,\n"
                                  "et une entrée pour construire ailleurs sur l'île.");
            if (ImGui::Checkbox("Ancien thème des fenêtres (gris)", &prefs.classic_theme)) {
                theme_changed = true;
                save_prefs(prefs);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Les fenêtres et les menus en gris sobre, comme avant la 1.0.7, au lieu de la nuit, du pourpre et de l'or.");
            if (ImGui::Checkbox("Citations (prêtres et philosophes)", &prefs.quotes)) save_prefs(prefs);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("À l'achat d'un prêtre : un passage d'Homère ou d'Hésiode ; d'un philosophe : une citation.\nTraductions du domaine public (Wikisource), source dans le toast.");
#ifndef __EMSCRIPTEN__
            // Réglages (en attendant un menu à part) : le plein écran et son écran.
            bool fs = fullscreen;
            if (ImGui::Checkbox("Plein écran (F11)", &fs)) want_fullscreen = fs;
            const auto screens = iraklia::monitors();
            const std::string shown = prefs.monitor.empty() ? "Celui de la fenêtre" : iraklia::pick_monitor(screens, prefs.monitor).label;
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::BeginCombo("##ecran", shown.c_str())) {
                const auto choose = [&](const std::string& id) {
                    prefs.monitor = id;
                    save_prefs(prefs);
                    if (fullscreen) want_fullscreen = true;  // déjà en plein écran : on change d'écran tout de suite
                };
                if (ImGui::Selectable("Celui de la fenêtre", prefs.monitor.empty())) choose("");
                for (const auto& m : screens)
                    if (ImGui::Selectable(m.label.c_str(), m.id == prefs.monitor)) choose(m.id);
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Écran du plein écran.");
#endif
        };
        // Réglages du son.
        const auto draw_sound_settings = [&] {
            // Volumes (1.0.6) : général, puis par catégorie ; les sons des toasts sont coupés par défaut.
            const auto slider = [&](const char* label, float& value, const char* help) {
                int pct = static_cast<int>(value * 100.f + 0.5f);
                ImGui::SetNextItemWidth(-90.f);
                if (ImGui::SliderInt(label, &pct, 0, 100, "%d %%")) { value = static_cast<float>(pct) / 100.f; apply_volumes(); }
                if (ImGui::IsItemDeactivatedAfterEdit()) save_prefs(prefs);
                if (help && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", help);
            };
            slider("Général", prefs.master_volume, nullptr);
            static constexpr std::array<const char*, iraklia::snd::kCategories> kHelp = {
                "Survol et clic des boutons, refus.",
                "« C'est à vous », rappel après 20 s, arrivées et départs des joueurs, début et fin de partie.",
                "Pièces, pions, cartes, dieux, troupes, flottes, combats, bâtiments, créatures.",
                "Apparition et fermeture des toasts (coupés par défaut : chaque toast suit un événement qui a déjà son son).",
                "Citations lues à l'achat de vos prêtres et philosophes (une à la fois)."};
            // Chaque catégorie : son curseur, puis ses sous-catégories, et dans chacune un curseur par son (avec
            // un bouton pour l'écouter).
            for (int c = 0; c < iraklia::snd::kCategories; ++c) {
                const auto cat = static_cast<iraklia::snd::Category>(c);
                ImGui::PushID(c);
                // La flèche seule (à la hauteur du curseur, FramePadding), pas toute la ligne : son surlignage
                // couvrait sinon la moitié haute du curseur posé par-dessus.
                const bool open = ImGui::TreeNodeEx("##cat", ImGuiTreeNodeFlags_FramePadding, "%s", "");
                ImGui::SameLine();
                slider(iraklia::snd::kCategoryNames[static_cast<std::size_t>(c)], prefs.volumes[static_cast<std::size_t>(c)], kHelp[static_cast<std::size_t>(c)]);
                if (open) {
                    std::vector<std::string_view> groups;
                    for (const auto& d : iraklia::snd::kSounds)
                        if (d.category == cat && std::ranges::find(groups, d.group) == groups.end()) groups.push_back(d.group);
                    for (const auto group : groups) {
                        const bool single = groups.size() == 1;  // une seule sous-catégorie : les sons directement
                        if (!single && !ImGui::TreeNode(std::string(group).c_str())) continue;
                        for (const auto& d : iraklia::snd::kSounds) {
                            if (d.category != cat || d.group != group) continue;
                            const std::string id(d.id);
                            ImGui::PushID(id.c_str());
                            bool on = audio.sound_enabled(id);
                            if (ImGui::Checkbox("##on", &on)) { prefs.sound_enabled[id] = on; audio.set_sound_enabled(id, on); save_prefs(prefs); }
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip(on ? "Actif (décocher pour le couper)" : "Coupé (cocher pour l'entendre)");
                            ImGui::SameLine();
                            ImGui::BeginDisabled(!on);
                            if (ImGui::SmallButton(">")) audio.play(id);
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Écouter");
                            ImGui::SameLine();
                            float v = audio.sound_volume(id);
                            int pct = static_cast<int>(v * 100.f + 0.5f);
                            ImGui::SetNextItemWidth(-140.f);
                            if (ImGui::SliderInt(std::string(d.label).c_str(), &pct, 0, 100, "%d %%")) {
                                prefs.sound_volumes[id] = static_cast<float>(pct) / 100.f;
                                audio.set_sound_volume(id, prefs.sound_volumes[id]);
                            }
                            if (ImGui::IsItemDeactivatedAfterEdit()) save_prefs(prefs);
                            if (!audio.has(id) && ImGui::IsItemHovered()) ImGui::SetTooltip("Muet dans ce jeu de sons.");
                            ImGui::EndDisabled();
                            ImGui::PopID();
                        }
                        if (!single) ImGui::TreePop();
                    }
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
            if (ImGui::Checkbox("Sons Gameboy", &prefs.gameboy_sounds)) { load_sounds(); save_prefs(prefs); }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Les premiers sons du jeu, synthétiques, à la place des vrais.\nSans la case, ils remplacent seulement les vrais sons qui manquent encore.");
            if (!audio.has("coin")) ImGui::TextDisabled("Aucun son trouvé (client/assets/sounds).");
            if (ImGui::Button("Rétablir les réglages par défaut")) {
                const Prefs defaults;
                prefs.master_volume = defaults.master_volume;
                prefs.volumes = defaults.volumes;
                prefs.sound_volumes.clear();
                prefs.sound_enabled.clear();
                const bool reload = prefs.gameboy_sounds != defaults.gameboy_sounds;
                prefs.gameboy_sounds = defaults.gameboy_sounds;
                audio.reset_sounds();
                apply_volumes();
                if (reload) load_sounds();
                save_prefs(prefs);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Volumes, sons actifs ou coupés et sons Gameboy : comme au premier lancement.");
        };
        // --- Panneau latéral (fixe) ------------------------------------------------------------
        const auto ws = window.getSize();
        ImGui::SetNextWindowPos({panel_w() > 0.f ? 0.f : -kPanelW - 20.f, 0.f});  // replié (ou hors partie) : hors de l'écran
        ImGui::SetNextWindowSize({kPanelW, static_cast<float>(ws.y)});
        ImGui::Begin("Iraklia", nullptr,
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                         ImGuiWindowFlags_NoTitleBar);
        if (in_room && !connexion_closed) {  // une fois dans le salon, on libère la place
            ImGui::SetNextItemOpen(false);
            connexion_closed = true;
        }
        if (ImGui::CollapsingHeader("Connexion", ImGuiTreeNodeFlags_DefaultOpen)) {
            draw_connection_form();
        }
        if (view) {
            const auto& v = *view;
            if (ImGui::CollapsingHeader("Actions", ImGuiTreeNodeFlags_DefaultOpen)) {
                const bool bid_turn = v.phase == "offerings" && v.bidder() == seat;
                const bool my_turn = v.phase == "actions" && v.actor() == seat && !v.pending_metropolis;
                if (sel_hex) {
                    ImGui::Text("Sélection : (%d, %d)%s", sel_hex->x, sel_hex->y, sel_island ? (", île " + std::to_string(sel_island)).c_str() : " - mer");
                    if (const auto f = v.fleets.find(*sel_hex); f != v.fleets.end())
                        ImGui::TextColored(imcolor(f->second.first), "  %d flotte(s) de %s%s", f->second.second, pseudo(f->second.first).c_str(),
                                           f->second.first == seat ? " (vous)" : "");
                    if (sel_island) {
                        if (const auto o = v.island_owner.find(sel_island); o != v.island_owner.end() && o->second)
                            ImGui::TextColored(imcolor(o->second), "  Île de %s", pseudo(o->second).c_str());
                        else ImGui::TextUnformatted("  Île libre");
                        if (const auto tr = v.troops.find(sel_island); tr != v.troops.end())
                            ImGui::TextColored(imcolor(tr->second.first), "  %d troupe(s) de %s", tr->second.second, pseudo(tr->second.first).c_str());
                        if (const auto bs = v.buildings.find(sel_island); bs != v.buildings.end()) {
                            ImGui::TextUnformatted("  Bâtiments :");
                            for (const auto& b : bs->second) {
                                ImGui::SameLine();
                                if (!b || !building_icon(*b, 24.f, false)) ImGui::TextDisabled("[%s]", b ? b->c_str() : "libre");
                            }
                        }
                    }
                }
                if (bid_turn) ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, "À vous de miser : cliquez une case de la piste d'un dieu.");
                if (v.battle) {
                    ImGui::TextColored({1.f, 0.4f, 0.4f, 1.f}, "Combat en cours : voir la fenêtre « Combat ».");
                } else if (my_turn) {
                    const std::string god = v.acting_god().value_or("");
                    const auto me = v.player(seat);
                    const int gold = me && me->gold ? *me->gold : 0;
                    // Un seul bouton par unité : son prix suit le nombre déjà recruté ce tour.
                    auto unit_button = [&](const char* first, const char* next, const auto& prices) {
                        const auto cost = iraklia::prices::recruit_cost(prices, v.turn_recruited, 1);
                        if (!cost) { ImGui::BeginDisabled(); ImGui::Button("Maximum recruté ce tour"); ImGui::EndDisabled(); return false; }
                        const std::string label = std::string(v.turn_recruited == 0 ? first : next) + (*cost ? " (" + std::to_string(*cost) + " PO)" : " (gratuit)");
                        ImGui::BeginDisabled(*cost > gold);
                        const bool clicked = ImGui::Button(label.c_str());
                        ImGui::EndDisabled();
                        return clicked;
                    };
                    if (god == "poseidon") ImGui::TextDisabled("Flottes : clic droit sur une mer voisine de vos îles. Déplacer : clic sur la flotte, puis clic droit sur la destination.");
                    else if (god == "ares") ImGui::TextDisabled("Troupes : clic droit sur vos îles. Déplacer : clic sur l'île, puis clic droit sur l'île d'arrivée.");
                    else if (god == "zeus") {
                        if (unit_button("Recruter un prêtre", "Recruter un 2e prêtre", iraklia::prices::kPriest)) recruit_mind("zeus");
                        ImGui::TextDisabled("Remplacer une créature : clic droit sur sa carte.");
                    } else if (god == "athena") {
                        if (unit_button("Recruter un philosophe", "Recruter un 2e philosophe", iraklia::prices::kPhilosopher)) recruit_mind("athena");
                    }
                    if (god != "apollo" && !god.empty()) ImGui::TextDisabled("Construire : clic droit sur une de vos îles.");
                    ImGui::Separator();
                    if (god == "apollo") { ImGui::SetNextItemWidth(60); ImGui::InputInt("Île (1er Apollon)", &apollo_island); }
                    ImGui::TextDisabled("Fin de tour : bouton en bas à droite, ou clic droit.");
                    ImGui::TextDisabled("Ctrl+Z : annuler votre dernier coup (%d possible%s).", v.undo, v.undo > 1 ? "s" : "");
                }
                if (view) {
                    ImGui::SeparatorText("Action JSON (créatures, cas particuliers)");
                    ImGui::InputText("##raw", raw, sizeof raw);
                    if (ImGui::Button("Envoyer")) {
                        try { send_action(json::parse(raw)); } catch (const std::exception& ex) { say(std::string("JSON invalide : ") + ex.what()); }
                    }
                }
            }
            if (ImGui::CollapsingHeader("Affichage")) {
                draw_display_settings();
            }
            if (ImGui::CollapsingHeader("Son")) {
                draw_sound_settings();
            }
            if (ImGui::CollapsingHeader("Partie", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::Text("Cycle %d - %s", v.cycle, v.phase == "offerings" ? "offrandes" : v.phase == "actions" ? "actions" : "terminée");
                for (const int w : v.winners) ImGui::TextColored(imcolor(w), "VICTOIRE de %s !", pseudo(w).c_str());
                if (ImGui::BeginTable("joueurs", 4)) {
                    ImGui::TableSetupColumn("Joueur"); ImGui::TableSetupColumn("PO");
                    ImGui::TableSetupColumn("Prêtres"); ImGui::TableSetupColumn("Philo.");
                    ImGui::TableHeadersRow();
                    for (const auto& p : v.players) {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        if (offline(p.id)) {  // déconnecté : nom grisé et pastille rouge (infobulle)
                            ImGui::TextDisabled("%s", pseudo(p.id).c_str());
                            ImGui::SameLine(0.f, 4.f);
                            const ImVec2 at = ImGui::GetCursorScreenPos();
                            const float h = ImGui::GetTextLineHeight();
                            ImGui::GetWindowDrawList()->AddCircleFilled({at.x + h * 0.3f, at.y + h * 0.5f}, h * 0.28f,
                                                                        ImGui::GetColorU32(ImVec4(0.95f, 0.32f, 0.28f, 1.f)));
                            ImGui::Dummy({h * 0.6f, h});
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s est déconnecté.", Pseudo(p.id).c_str());
                        } else {
                            ImGui::TextColored(imcolor(p.id), "%s", pseudo(p.id).c_str());
                        }
                        ImGui::TableNextColumn(); if (p.gold) ImGui::Text("%d", *p.gold); else ImGui::TextUnformatted("?");
                        ImGui::TableNextColumn(); ImGui::Text("%d", p.priests);
                        ImGui::TableNextColumn(); ImGui::Text("%d", p.philosophers);
                    }
                    ImGui::EndTable();
                }
                const auto to_play = v.phase == "offerings" ? v.bidder() : v.actor();
                if (to_play) {
                    ImGui::TextColored(imcolor(*to_play), "À %s de jouer%s", *to_play == seat ? "VOUS" : pseudo(*to_play).c_str(),
                                       v.phase == "actions" && v.acting_god() ? (std::string(" (") + god_label(*v.acting_god()) + ")").c_str() : "");
                }
                // Ordre de jeu : qui mise (puis qui agit), dans l'ordre, avec l'avancement.
                auto who = [&](int pl) {
                    std::string t = pseudo(pl);
                    if (pl == seat) t += " [vous]";
                    return t;
                };
                if (v.phase == "offerings") {
                    ImGui::SeparatorText("Ordre des offrandes");
                    const auto now = v.bidder();
                    for (std::size_t i = 0; i < v.turn_order.size(); ++i) {
                        const int pl = v.turn_order[i];
                        std::string line = std::to_string(i + 1) + ". " + who(pl);
                        for (const auto& [god, bid] : v.bids)
                            if (bid.player == pl) line += " : " + std::string(god_label(god)) + " (" + std::to_string(bid.amount) + ")";
                        if (std::find(v.apollo_order.begin(), v.apollo_order.end(), pl) != v.apollo_order.end())
                            line += " : Apollon";
                        const bool current = now && *now == pl;
                        const bool done = static_cast<int>(i) < v.bid_cursor && !current;
                        ImGui::TextColored(current ? ImVec4{0.4f, 1.f, 0.4f, 1.f} : done ? ImVec4{0.6f, 0.6f, 0.6f, 1.f} : imcolor(pl),
                                           "%s%s", current ? "> " : "  ", line.c_str());
                    }
                    ImGui::TextDisabled("Un joueur déplacé par une surenchère doit miser à nouveau.");
                } else if (v.phase == "actions") {
                    ImGui::SeparatorText("Ordre des actions");
                    for (std::size_t i = 0; i < v.action_order.size(); ++i) {
                        const auto& [pl, god] = v.action_order[i];
                        const bool current = static_cast<int>(i) == v.action_cursor;
                        const bool done = static_cast<int>(i) < v.action_cursor;
                        const std::string line = std::to_string(i + 1) + ". " + god_label(god) + " : " + who(pl) + (done ? "  (fait)" : "");
                        ImGui::TextColored(current ? ImVec4{0.4f, 1.f, 0.4f, 1.f} : done ? ImVec4{0.6f, 0.6f, 0.6f, 1.f} : imcolor(pl),
                                           "%s%s", current ? "> " : "  ", line.c_str());
                    }
                }
                if (v.battle) ImGui::TextColored({1.f, 0.4f, 0.4f, 1.f}, "COMBAT %s : %d contre %d (%d attaquant(s))",
                                                 v.battle->kind == "sea" ? "naval" : "terrestre", v.battle->attacker, v.battle->defender, v.battle->attackers);
            }
        }
        ImGui::End();

        // --- Journal (bas de l'écran, à droite du panneau) ---------------------------------------
        ImGui::SetNextWindowPos({panel_w(), log_h() > 0.f ? static_cast<float>(ws.y) - kLogH : static_cast<float>(ws.y) + 20.f});
        ImGui::SetNextWindowSize({static_cast<float>(ws.x) - panel_w(), kLogH});
        ImGui::Begin("Journal", nullptr,
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
        for (const auto& l : log) ImGui::TextWrapped("%s", l.c_str());
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) ImGui::SetScrollHereY(1.f);
        ImGui::End();

        // --- Déplacement case par case : lâcher / ramasser -----------------------------------------
        if (session.active && !(view && view->phase == "actions" && view->actor() == seat && view->acting_god() == std::optional<std::string>("poseidon")))
            session = {};
        if (session.active && view) {
            ImGui::SetNextWindowPos({panel_w() + track_w() + 20.f, 12.f}, ImGuiCond_Appearing);
            ImGui::Begin("##session", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse);
            ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, "Déplacement : %d navire(s) emmené(s), case %zu/3", session.carried, session.steps.size());
            if (session.steps.empty()) {
                ImGui::TextUnformatted("Clic droit sur une mer voisine (cases éclairées) : « Avancer ici ».");
            } else {
                auto& last = session.steps.back();
                ImGui::BeginDisabled(session.carried <= 1);
                if (ImGui::Button("Laisser une unité")) {
                    ++last.drop;
                    --session.carried;  // le dernier navire emmené continue : « Finir ici » ou « Avancer ici » (3 cases au plus)
                }
                ImGui::EndDisabled();
                int available = 0;  // navires amis ramassables ici : ceux de la case, moins ceux qu'on emmène, plus ceux laissés plus tôt
                if (const auto f = view->fleets.find(last.to); f != view->fleets.end() && f->second.first == seat) available = f->second.second;
                if (last.to == session.origin) available -= session.count;
                for (std::size_t k = 0; k + 1 < session.steps.size(); ++k)
                    if (session.steps[k].to == last.to) available += session.steps[k].drop - session.steps[k].pickup;
                available -= last.pickup;
                ImGui::SameLine();
                ImGui::BeginDisabled(available <= 0);
                if (ImGui::Button("Ramasser une unité")) { ++last.pickup; ++session.carried; }
                ImGui::EndDisabled();
                if (last.pickup > 0) { ImGui::SameLine(); ImGui::Text("(%d ramassée(s))", last.pickup); }
                if (session.active) {
                    if (last.drop > 0) { ImGui::SameLine(); ImGui::Text("(%d laissée(s) ici)", last.drop); }
                    ImGui::TextUnformatted(session.steps.size() >= 3 ? "Dernière case atteinte." : "Continuer : clic droit sur une mer voisine, « Avancer ici ».");
                    if (ImGui::Button("Finir ici (1 PO)")) {
                        send_action(act::move_fleets(seat, session.origin, session.count, session.steps));
                        session = {};
                    }
                    ImGui::SameLine();
                }
            }
            if (session.active && ImGui::Button("Annuler##session")) session = {};
            ImGui::End();
        }

        // --- Déplacement avancé (flotte) : combien de navires, et laisser / ramasser en chemin ? -------------------------
        if (open_part) { ImGui::OpenPopup("Déplacement avancé##flotte"); open_part = false; }
        if (ImGui::BeginPopupModal("Déplacement avancé##flotte", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            if (part_total > 1) {
                ImGui::Text("La flotte compte %d navires. Combien en emmener ? (tous, ou une partie : les autres restent)", part_total);
                ImGui::SetNextItemWidth(120);
                if (ImGui::BeginCombo("Navires", std::to_string(part_n).c_str())) {
                    for (int k = 1; k <= part_total; ++k)
                        if (ImGui::Selectable(std::to_string(k).c_str(), k == part_n)) part_n = k;
                    ImGui::EndCombo();
                }
            } else {
                ImGui::TextUnformatted("Un seul navire : case par case, il peut ramasser d'autres navires en chemin.");
            }
            if (ImGui::Button("Déplacer jusqu'à la case choisie (1 PO)")) {
                send_action(act::move_fleets(seat, part_origin, part_n, part_steps));
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::Button("Déplacer case par case (laisser ou ramasser des navires en chemin, 1 PO)…")) {
                session = {};
                session.active = true;
                session.origin = part_origin;
                session.pos = part_origin;
                session.count = session.carried = part_n;
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::Button("Annuler")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        // --- Zeus / Athéna : la première unité (gratuite) arrive toute seule au début du tour ------------
        if (view && view->phase == "actions" && view->actor() == seat && !view->battle && !metro.active) {
            const std::string g = view->acting_god().value_or("");
            const int key = view->cycle * 1000 + view->action_cursor;
            if ((g == "zeus" || g == "athena") && view->turn_recruited == 0 && key != auto_recruit_key && !awaiting_reply &&
                (g != "zeus" || priests_left() > 0)) {
                auto_recruit_key = key;
                recruit_mind(g);
            }
        }

        // --- Métropole : choix (obligatoire) de l'île, après le 4e bâtiment ou le 4e philosophe -----------
        // Conquête qui réunit les 4 types : le serveur attend notre FoundMetropolis, rien d'autre n'est accepté.
        const bool must_found = view && view->pending_metropolis == seat && view->phase == "actions";
        if (metro.active && metro.conquest && !must_found) metro = {};
        // (pas pendant l'attente de la réponse : la fenêtre se rouvre si le serveur refuse le choix)
        if (must_found && !metro.active && !awaiting_reply) { metro = {}; metro.active = true; metro.conquest = true; }
        if (metro.active && !metro.conquest && ui_shot_phase != "metro" && !(view && view->phase == "actions" && view->actor() == seat && !view->battle)) metro = {};
        if (metro.active && view) {
            const auto islands = metro_islands();
            if (metro.target != 0 && std::find(islands.begin(), islands.end(), metro.target) == islands.end()) metro.target = 0;
            if (metro.target == 0 && islands.size() == 1) metro.target = islands.front();
            static const std::pair<const char*, const char*> kKinds[] = {{"port", "Port"}, {"fortress", "Forteresse"}, {"temple", "Temple"}, {"university", "Université"}};
            auto cand = metro_candidates();  // bâtiments d'un type, dont celui qu'on vient de poser
            ImGui::SetNextWindowPos({panel_w() + track_w() + 20.f, 12.f}, ImGuiCond_Appearing);
            ImGui::Begin("##metropole", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse);
            ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, metro.philosopher ? "4e philosophe : une Métropole apparaît" : metro.conquest ? "Conquête : les 4 bâtiments sont réunis, fondez une Métropole" : metro.cyclops ? "Cyclope : les 4 bâtiments sont réunis, une Métropole apparaît" : "Les 4 bâtiments sont réunis : une Métropole apparaît");
            ImGui::TextUnformatted("Choisissez son île (clic sur une île éclairée, ou ici) :");
            for (const int i2 : islands)
                if (ImGui::RadioButton(("Île " + std::to_string(i2)).c_str(), metro.target == i2)) metro.target = i2;
            bool need_remove = false;
            for (const auto& [k, label] : kKinds) if (cand[k].size() > 1) need_remove = true;
            if (!metro.philosopher) {  // récapitulatif : ce qui sera retiré (surligné en blanc sur le plateau)
                ImGui::Separator();
                ImGui::TextUnformatted("Bâtiments retirés (en blanc sur le plateau) :");
                for (const auto& [k, label] : kKinds)
                    if (cand[k].size() == 1) { building_icon(k); ImGui::Text("%s : île %d, empl. %d", label, cand[k][0].first, cand[k][0].second); }
            }
            if (need_remove) {
                ImGui::Separator();
                ImGui::TextUnformatted("Plusieurs bâtiments d'un même type : lequel retirer ?");
                for (const auto& [k, label] : kKinds) {
                    auto& list = cand[k];
                    if (list.size() < 2) continue;
                    int& chosen = metro.pick[k];
                    chosen = std::clamp(chosen, 0, static_cast<int>(list.size()) - 1);
                    for (std::size_t c = 0; c < list.size(); ++c) {
                        building_icon(k);
                        if (ImGui::RadioButton((std::string(label) + " : île " + std::to_string(list[c].first) + ", empl. " + std::to_string(list[c].second) + "##" + k + std::to_string(c)).c_str(), chosen == static_cast<int>(c)))
                            chosen = static_cast<int>(c);
                    }
                }
            }
            ImGui::Separator();
            ImGui::BeginDisabled(metro.target == 0);
            if (ImGui::Button("Bâtir la Métropole")) {
                if (metro.philosopher) send_action(act::recruit_philosophers(seat, 1, {metro.target}));
                else {
                    std::vector<std::pair<int, int>> remove;
                    if (need_remove)
                        for (const auto& [k, label] : kKinds) remove.push_back(cand[k][static_cast<std::size_t>(metro.pick[k])]);
                    if (metro.conquest) {
                        send_action(act::found_metropolis(seat, metro.target, remove));
                    } else if (metro.cyclops) {
                        json eff = act::cyclops_effect(metro.island, metro.slot, metro.kind, metro.target, remove);
                        if (!metro.chimera.empty()) eff = act::chimera_effect(metro.chimera, std::move(eff));
                        send_action(act::buy_creature(seat, metro.old_slot_card, std::move(eff)));
                    } else send_action(act::build(seat, metro.island, metro.slot, metro.target, remove));
                }
                metro = {};
            }
            ImGui::EndDisabled();
            if (!metro.conquest) {  // après une conquête, la Métropole est obligatoire : pas d'annulation
                ImGui::SameLine();
                if (ImGui::Button("Annuler##metro")) metro = {};
            }
            ImGui::End();
        }

        // --- Déplacement avancé (armée) : combien de troupes ? -----------------------------------
        if (open_tpart) { ImGui::OpenPopup("Déplacement avancé##armée"); open_tpart = false; }
        if (ImGui::BeginPopupModal("Déplacement avancé##armée", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::Text("L'armée compte %d troupes. Combien en emmener ? (toutes, ou une partie : les autres restent)", tpart_total);
            ImGui::SetNextItemWidth(120);
            if (ImGui::BeginCombo("Troupes", std::to_string(tpart_n).c_str())) {
                for (int k = 1; k <= tpart_total; ++k)
                    if (ImGui::Selectable(std::to_string(k).c_str(), k == tpart_n)) tpart_n = k;
                ImGui::EndCombo();
            }
            if (ImGui::Button("Déplacer (1 PO)")) {
                send_action(act::move_troops(seat, tpart_origin, tpart_dest, tpart_n));
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Annuler##tpart")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        if (ui_shot_phase == "sphinx" && view && board && !pending.active) {  // démo pour les captures : Sphinx avec une sélection
            pending = {}; pending.active = true; pending.id = "sphinx";
            int k = 0;
            for (const auto& [cell, f] : view->fleets) if (f.first == seat && k++ == 0) pending.sph_fleets[cell] = 1;
            for (const auto& [i2, tr] : view->troops) if (tr.first == seat) { pending.sph_troops[i2] = 1; break; }
        }
        if (ui_shot_phase == "sylph" && view && board && !pending.active) {  // démo pour les captures : Zéphyr, un pas prévu
            pending = {}; pending.active = true; pending.id = "sylph";
            for (const auto& [cell, f] : view->fleets) {
                if (f.first != seat || !pending.zep_hops.empty()) continue;
                for (int i = 0; i < 6 && pending.zep_hops.empty(); ++i) {
                    const iraklia::Hex n{cell.x + kNx[i], cell.y + kNy[i]};
                    if (sea_adjacent(cell, n) && !view->fleets.count(n)) {
                        pending.zep_hops.push_back({cell, n, 1});
                        pending.zep_sel = n;
                    }
                }
            }
        }
        if (ui_shot_phase == "metro" && view && board && !metro.active) {  // démo pour les captures : fenêtre de la Métropole
            for (const auto& [i2, owner] : view->island_owner)
                if (owner == seat) { metro = {}; metro.active = true; metro.island = i2; metro.slot = 0; metro.kind = "port"; break; }
        }
        if (ui_shot_phase == "combat" && view && board && !view->battle) {  // démo pour les captures (le combat est réinjecté à chaque mise à jour)
            iraklia::BattleInfo b;
            b.kind = "sea";
            b.sea_where = view->fleets.empty() ? iraklia::Hex{0, 0} : view->fleets.begin()->first;
            b.attacker = seat; b.attackers = 2; b.defender = seat % 5 + 1; b.deciding = seat;
            view->battle = b;
            combat.show = true; combat.kind = "sea"; combat.where = json::array({b.sea_where->x, b.sea_where->y});
            combat.attacker = b.attacker; combat.defender = b.defender;
            combat.lines.clear(); combat.options.clear();
            combat.lines.push_back({b.attacker, b.defender, 2, 1, 1, 3, 2, 3, 1});
            combat.lines.push_back({b.attacker, b.defender, 0, 1, 1, 3, 1, 2, 1});
            for (const auto& d : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, -1}}) {
                const iraklia::Hex n{b.sea_where->x + d.first, b.sea_where->y + d.second};
                if (board->tile_at(n) && !board->tile_at(n)->land) combat.options.push_back(json::array({n.x, n.y}));
            }
            combat.options_player = seat;
        }
        // --- Quitter la partie : on ferme la connexion et on revient à l'accueil ; la place reste notée
        //     (« Reprendre ma place »), les autres joueurs nous voient déconnecté.
        const auto leave_game = [&] {
            net.disconnect();
            in_room = false; started = false; connexion_closed = false; connection_lost = false; join_when_connected = false;
            apply_colors({}); color_pick.open = false;
            view.reset(); board.reset(); held_steps.clear();
            seats.clear(); online.clear();
            combat = {}; pending = {}; figurine_confirm.reset(); metro = {};
            clear_selection(); reset_input();
            movers.clear(); card_shows.clear(); flying_coins.clear(); incoming_coins.clear(); lost_coins.clear(); recap_coins.clear(); recruit_marks.clear(); building_swaps.clear(); fading_pawns.clear();
            audio.cancel_pending(); audio.stop_narration(); pending_narration.reset();
            sound_order.clear(); sound_cursor = -1;
            kraken_anims.clear(); shuffling = false; flash = {};
            turn_dim = {}; show_history = false; pause_open = false;
            was_my_turn = false; reminded = false;  // en reprenant sa place, notre tour est annoncé de nouveau
            toasts = {}; toasts.set_persistent(prefs.persistent_toasts); last_toast_id = 0;  // les numéros repartent de 1
            window_title = "Iraklia";
            window.setTitle(window_title);
        };
        const ImVec2 screen_mid{static_cast<float>(window.getSize().x) / 2.f, static_cast<float>(window.getSize().y) / 2.f};
        // Accueil : tant qu'aucune partie n'est en cours, le tiers gauche de l'écran (le reste au défilé des
        // illustrations) : titre, onglets « Jouer » (connexion, salon) et « Réglages », « Quitter le jeu » en bas.
        if (!view && (!ui_shot_arg || ui_shot_phase == "attente")) {
            const sf::Vector2f full(window.getSize());
            ImGui::SetNextWindowPos({0.f, 0.f});
            ImGui::SetNextWindowSize({std::round(full.x / 3.f), full.y});
            ImGui::SetNextWindowBgAlpha(0.96f);
            ImGui::Begin("##accueil", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                                                  ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings);
            if (g_big_font) ImGui::PushFont(g_big_font);
            ImGui::TextColored({0.86f, 0.72f, 0.42f, 1.f}, "Iraklia");
            if (g_big_font) ImGui::PopFont();
            if constexpr (sizeof(IRAKLIA_VERSION) > 1) ImGui::TextDisabled("Version %s", IRAKLIA_VERSION);
            else ImGui::TextDisabled("Version de développement");
            ImGui::Spacing();
            if (ImGui::BeginTabBar("##accueil_onglets")) {
                if (ImGui::BeginTabItem("Jouer")) {
                    ImGui::Spacing();
                    if (in_room && started) ImGui::TextUnformatted("La partie commence…");
                    draw_connection_form();
                    if (in_room) {
                        ImGui::Spacing();
                        if (ImGui::Button("Quitter le salon")) leave_game();
                    }
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Réglages")) {
                    ImGui::Spacing();
                    if (ImGui::CollapsingHeader("Affichage", ImGuiTreeNodeFlags_DefaultOpen)) draw_display_settings();
                    if (ImGui::CollapsingHeader("Son")) draw_sound_settings();
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
#ifndef __EMSCRIPTEN__
            const float bottom = full.y - ImGui::GetFrameHeightWithSpacing() - ImGui::GetStyle().WindowPadding.y;
            if (ImGui::GetCursorPosY() < bottom) ImGui::SetCursorPosY(bottom);
            if (ImGui::Button("Quitter le jeu", {-FLT_MIN, 0.f})) window.close();
#endif
            ImGui::End();
        }
        // Menu Échap, en partie.
        if (view && pause_open) {
            ImGui::SetNextWindowPos(screen_mid, ImGuiCond_Always, {0.5f, 0.5f});
            ImGui::SetNextWindowBgAlpha(0.97f);
            ImGui::Begin("Partie##menu", &pause_open, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize |
                                                          ImGuiWindowFlags_NoSavedSettings);
            const ImVec2 wide{240.f, 34.f};
            if (ImGui::Button("Reprendre", wide)) pause_open = false;
            if (ImGui::Button("Réglages", wide)) { settings_open = true; pause_open = false; }
            if (ImGui::Button("Historique (H)", wide)) { show_history = true; pause_open = false; }
            if (ImGui::Button("Quitter la partie", wide)) open_leave_confirm = true;
            if (open_leave_confirm) { ImGui::OpenPopup("Quitter la partie ?"); open_leave_confirm = false; }
            if (ImGui::BeginPopupModal("Quitter la partie ?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGui::TextUnformatted("Vous revenez à l'accueil. Votre place reste à vous :\n« Reprendre ma place » vous y ramène.");
                if (ImGui::Button("Quitter", {120.f, 0.f})) { ImGui::CloseCurrentPopup(); leave_game(); }
                ImGui::SameLine();
                if (ImGui::Button("Rester", {120.f, 0.f})) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            ImGui::End();
        }
        // Réglages (Affichage, Son), depuis l'accueil ou le menu Échap.
        if (settings_open) {
            ImGui::SetNextWindowPos(screen_mid, ImGuiCond_Appearing, {0.5f, 0.5f});
            ImGui::SetNextWindowSize({560.f, 600.f}, ImGuiCond_Appearing);
            ImGui::SetNextWindowBgAlpha(0.97f);
            ImGui::Begin("Réglages", &settings_open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
            if (ImGui::BeginTabBar("##reglages")) {
                if (ImGui::BeginTabItem("Affichage")) { draw_display_settings(); ImGui::EndTabItem(); }
                if (ImGui::BeginTabItem("Son")) { draw_sound_settings(); ImGui::EndTabItem(); }
                ImGui::EndTabBar();
            }
            ImGui::End();
        }

        // --- Fenêtre « Combat » : détail des assauts et choix de retraite -----------------------------
        constexpr float kCombatLinger = 3.f;  // la scène du combat reste le temps de lire le résultat, puis s'efface
        if (view && !view->battle && !combat.pending(anim_now) &&
            (combat.result.empty() || (combat.result_at >= 0.f && anim_now > combat.result_at + kCombatLinger)))
            combat = {};
        if (view && view->battle && combat.kind.empty()) {  // reconnexion en plein combat : on reconstruit l'essentiel
            const auto& b = *view->battle;
            combat.show = true;
            combat.kind = b.kind;
            combat.where = b.kind == "sea" && b.sea_where ? json::array({b.sea_where->x, b.sea_where->y}) : json(b.island);
            combat.attacker = b.attacker;
            combat.defender = b.defender;
            combat.attackers0 = b.attackers;
        }
        if (!(view && view->battle && view->battle->deciding == seat)) retreat_pick = false;
        hover_option = -1;
        if (retreat_pick && hovered && board)  // la destination survolée s'éclaire en blanc
            for (std::size_t i = 0; i < combat.options.size(); ++i) {
                const auto& o = combat.options[i];
                const auto* t = board->tile_at(*hovered);
                if (o.is_array() ? iraklia::Hex{o.at(0).get<int>(), o.at(1).get<int>()} == *hovered : (t && t->land && t->island == o.get<int>()))
                    hover_option = static_cast<int>(i);
            }
        if (retreat_pick) {  // bandeau du choix de la retraite, seul à l'écran avec le plateau
            ImGui::SetNextWindowPos({static_cast<float>(window.getSize().x) / 2.f, 70.f}, ImGuiCond_Always, {0.5f, 0.f});
            ImGui::Begin("##fuir", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
            ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, "Fuir : cliquez la destination, éclairée en jaune.");
            ImGui::SameLine();
            if (ImGui::Button("Annuler")) retreat_pick = false;
            ImGui::End();
        }

        // --- Dernière île prise : acheter les créatures restantes (docs/derniere-ile.md §6) ------------
        if (view && view->pending_clear_track && view->phase == "actions" && !pending.active) {
            ImGui::SetNextWindowPos({panel_w() + track_w() + 20.f, 12.f}, ImGuiCond_Appearing);
            ImGui::Begin("##vider_piste", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse);
            if (view->pending_clear_track == seat) {
                ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, "Dernière île prise : achetez toutes les créatures restantes de la piste.");
                ImGui::TextUnformatted("Sinon un adversaire pourrait reprendre une Métropole et la partie continuerait.");
                ImGui::TextDisabled("Cliquez une créature de la piste ; son effet est obligatoire s'il est possible.");
            } else {
                ImGui::Text("%s a pris une dernière île : il achète les créatures restantes de la piste.",
                            Pseudo(view->pending_clear_track).c_str());
            }
            ImGui::End();
        }

        // --- Guide d'appel d'une créature ---------------------------------------------------------------
        if (pending.active && view && !chimera_picking()) {  // Chimère : le choix se fait dans la galerie, sans panneau
            ImGui::SetNextWindowPos({panel_w() + track_w() + 20.f, 12.f}, ImGuiCond_Appearing);
            ImGui::Begin("##appel", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse);
            const std::string& id = pending.id;
            ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, "Appel : %s (%d PO)", iraklia::creature_name(id).c_str(), creature_price(pending.slot));
            auto players_buttons = [&](auto&& on_pick) {
                for (const auto& pl : view->players)
                    if (pl.id != seat && ImGui::Button((pseudo(pl.id) + "##cible" + std::to_string(pl.id)).c_str())) on_pick(pl.id);
            };
            if (id == "fates") {
                const int gain = board ? iraklia::income(*board, *view, seat) : 0;
                ImGui::TextUnformatted("Vous touchez de nouveau vos revenus du début de cycle.");
                ImGui::TextColored({0.6f, 0.9f, 0.5f, 1.f}, "Gain : +%d PO (de %d à %d)", gain, view->player(seat) && view->player(seat)->gold ? *view->player(seat)->gold : 0,
                                   (view->player(seat) && view->player(seat)->gold ? *view->player(seat)->gold : 0) + gain);
                if (ImGui::Button(("Appeler et toucher " + std::to_string(gain) + " PO").c_str())) buy(act::fates_effect());
            } else if (id == "griffin") {
                ImGui::TextUnformatted("Voler la moitié des PO de qui ?");
                players_buttons([&](int pl) { buy(act::griffin_effect(pl)); });
            } else if (id == "dryad") {
                ImGui::TextUnformatted("Voler un prêtre à qui ?");
                players_buttons([&](int pl) { buy(act::dryad_effect(pl)); });
            } else if (id == "satyr") {
                if (pending.step == 0) {
                    ImGui::TextUnformatted("Voler un philosophe à qui ?");
                    players_buttons([&](int pl) {
                        const auto me = view->player(seat);
                        if (me && (me->philosophers + 1) / 4 > 0) { pending.target = pl; pending.step = 1; }
                        else buy(act::satyr_effect(pl));
                    });
                } else ImGui::TextUnformatted("Ce philosophe devient une Métropole : cliquez l'île où la bâtir.");
            } else if (id == "harpy") ImGui::TextUnformatted("Cliquez une île où un adversaire a des troupes (une des vôtres s'il n'y en a aucune).");
            else if (id == "giant") {
                if (pending.step == 0) ImGui::TextUnformatted("Cliquez l'île du bâtiment à détruire.");
                else {
                    ImGui::Text("Île %d : quel bâtiment détruire ?", pending.island_a);
                    const auto bs = view->buildings.find(pending.island_a);
                    if (bs != view->buildings.end())
                        for (std::size_t i = 0; i < bs->second.size(); ++i)
                            if (bs->second[i] && *bs->second[i] != "metropolis" && ImGui::Button((*bs->second[i] + "##" + std::to_string(i)).c_str()))
                                buy(act::giant_effect(pending.island_a, static_cast<int>(i)));
                }
            } else if (id == "minotaur" || id == "medusa" || id == "chiron") ImGui::TextUnformatted("Cliquez l'île où poser la figurine.");
            else if (id == "pegasus") {
                if (pending.step == 0) ImGui::TextUnformatted("Cliquez l'île de départ (vos troupes).");
                else if (pending.step == 1) ImGui::Text("Départ : île %d. Cliquez l'île d'arrivée.", pending.island_a);
                else {
                    const auto tr = view->troops.find(pending.island_a);
                    const int have = tr != view->troops.end() ? tr->second.second : 1;
                    ImGui::Text("Île %d -> île %d", pending.island_a, pending.island_b);
                    ImGui::SetNextItemWidth(120);
                    ImGui::InputInt("Troupes", &pending.count);
                    pending.count = std::clamp(pending.count, 1, std::max(1, have));
                    if (ImGui::Button("Valider")) buy(act::pegasus_effect(pending.island_a, pending.island_b, pending.count));
                }
            } else if (id == "siren")
                ImGui::TextUnformatted(pending.step == 0 ? "Cliquez une flotte adverse isolée." : "Réserve vide : cliquez une de vos flottes (un navire y est repris).");
            else if (id == "kraken") {
                if (!pending.syl_has_origin) ImGui::TextUnformatted("Cliquez la case de mer où plonger le Kraken.");
                else {
                    ImGui::Text("Kraken en (%d,%d), avance de %d case(s) (+%d PO).", pending.syl_pos.x, pending.syl_pos.y,
                                static_cast<int>(pending.syl_steps.size()), static_cast<int>(pending.syl_steps.size()));
                    if (kraken_can_step())
                        ImGui::TextDisabled("Cliquez une case voisine pour avancer ; les flottes de toutes les cases traversées sont détruites.");
                    else
                        ImGui::TextColored({1.f, 0.6f, 0.5f, 1.f}, pending.syl_steps.size() >= kKrakenMaxPath ? "16 cases au plus : plongez ici."
                                                                                                                   : "Plus assez d'or pour avancer : plongez ici.");
                    std::vector<iraklia::Hex> path;
                    for (const auto& st : pending.syl_steps) path.push_back(st.to);
                    if (ImGui::Button("Plonger ici")) buy(act::kraken_effect(pending.syl_origin, path));
                }
            }
            else if (id == "polyphemus") {
                if (pending.step == 0) ImGui::TextUnformatted("Cliquez l'île où poser Polyphème : vous repousserez ensuite les flottes du rivage.");
                else {
                    ImGui::Text("Polyphème sur l'île %d : %zu flotte(s) à repousser, dans l'ordre de votre choix.", pending.island_a, pending.poly_todo.size());
                    ImGui::TextDisabled("Pas de combat : une flotte va sur une mer voisine hors des rivages, sans autre couleur.");
                    ImGui::TextDisabled("Une flotte qui n'a nulle part où aller est détruite.");
                    if (pending.poly_sel) {
                        std::string where;
                        for (const auto& o : poly_options(*pending.poly_sel))
                            where += (where.empty() ? "" : ", ") + std::string("(") + std::to_string(o.x) + ", " + std::to_string(o.y) + ")";
                        ImGui::Text("Flotte (%d, %d) : cliquez sa case d'arrivée parmi %s.", pending.poly_sel->x, pending.poly_sel->y, where.c_str());
                    } else ImGui::TextUnformatted("Cliquez une flotte du rivage.");
                    for (const auto& [from, to] : pending.poly_pushes)
                        if (to) ImGui::BulletText("(%d, %d) -> (%d, %d)", from.x, from.y, to->x, to->y);
                        else ImGui::BulletText("(%d, %d) détruite", from.x, from.y);
                }
            }
            else if (id == "cyclops") {
                static const std::pair<const char*, const char*> kBuildings[] = {{"port", "Port"}, {"fortress", "Forteresse"}, {"temple", "Temple"}, {"university", "Université"}};
                if (pending.step == 0) ImGui::TextUnformatted("Cliquez l'île (à vous) du bâtiment à remplacer.");
                else {
                    ImGui::Text("Île %d : quel bâtiment remplacer ?", pending.island_a);
                    const auto bs = view->buildings.find(pending.island_a);
                    if (bs != view->buildings.end() && pending.step == 1) {
                        for (std::size_t i = 0; i < bs->second.size(); ++i)
                            if (bs->second[i] && *bs->second[i] != "metropolis") {
                                building_icon(*bs->second[i], 26.f);
                                if (ImGui::Button((*bs->second[i] + "##c" + std::to_string(i)).c_str())) { pending.island_b = static_cast<int>(i); pending.step = 2; }
                            }
                    } else if (pending.step == 2) {
                        ImGui::Text("Emplacement %d : remplacer par…", pending.island_b);
                        for (const auto& [key, label] : kBuildings) {
                            const auto cur = bs != view->buildings.end() ? bs->second[static_cast<std::size_t>(pending.island_b)] : std::nullopt;
                            if (cur && *cur == key) continue;
                            building_icon(key, 26.f);
                            if (!ImGui::Button(label)) continue;
                            std::set<std::string> kinds{key};  // types présents après le remplacement
                            for (const auto& [i2, owner] : view->island_owner)
                                if (owner == seat)
                                    if (const auto b2 = view->buildings.find(i2); b2 != view->buildings.end())
                                        for (std::size_t sl = 0; sl < b2->second.size(); ++sl)
                                            if (b2->second[sl] && !(i2 == pending.island_a && static_cast<int>(sl) == pending.island_b)) kinds.insert(*b2->second[sl]);
                            if (kinds.count("port") && kinds.count("fortress") && kinds.count("temple") && kinds.count("university")) {
                                const int card = pending.slot;
                                const std::string chim = pending.chimera_pick;
                                metro = {}; metro.active = true; metro.cyclops = true;
                                metro.island = pending.island_a; metro.slot = pending.island_b; metro.kind = key;
                                metro.old_slot_card = card; metro.chimera = chim;
                                pending = {};
                            } else buy(act::cyclops_effect(pending.island_a, pending.island_b, key));
                        }
                        ImGui::TextDisabled("Si cela réunit les 4 types, vous choisirez ensuite l'île de la Métropole.");
                    }
                }
            } else if (id == "sphinx") {
                ImGui::TextUnformatted("Revendre à 2 PO l'unité (clic sur le plateau : +1 ; en rouge = revendu) :");
                const auto me = view->player(seat);
                for (const auto& [cell, f] : view->fleets)
                    if (f.first == seat) {
                        int& n = pending.sph_fleets[cell];
                        ImGui::SetNextItemWidth(110);
                        ImGui::InputInt(("Flottes en (" + std::to_string(cell.x) + "," + std::to_string(cell.y) + ")").c_str(), &n);
                        n = std::clamp(n, 0, f.second);
                    }
                for (const auto& [isl, t] : view->troops)
                    if (t.first == seat) {
                        int& n = pending.sph_troops[isl];
                        ImGui::SetNextItemWidth(110);
                        ImGui::InputInt(("Troupes île " + std::to_string(isl)).c_str(), &n);
                        n = std::clamp(n, 0, t.second);
                    }
                ImGui::SetNextItemWidth(110);
                ImGui::InputInt("Prêtres", &pending.sph_priests);
                pending.sph_priests = std::clamp(pending.sph_priests, 0, me ? me->priests : 0);
                ImGui::SetNextItemWidth(110);
                ImGui::InputInt("Philosophes", &pending.sph_philos);
                pending.sph_philos = std::clamp(pending.sph_philos, 0, me ? me->philosophers : 0);
                std::vector<iraklia::Hex> fl;
                std::vector<int> tr;
                for (const auto& [c, n] : pending.sph_fleets) for (int i = 0; i < n; ++i) fl.push_back(c);
                for (const auto& [c, n] : pending.sph_troops) for (int i = 0; i < n; ++i) tr.push_back(c);
                const int sold = static_cast<int>(fl.size() + tr.size()) + pending.sph_priests + pending.sph_philos;
                ImGui::Text("Total : %d unité(s) = %d PO", sold, 2 * sold);
                if (sold > 0 && ImGui::Button("Revendre")) buy(act::sphinx_effect(fl, tr, pending.sph_priests, pending.sph_philos));
            } else if (id == "sylph" && view && view->rules.zephyr_jump) {  // variante : un seul déplacement
                ImGui::TextWrapped("Un seul déplacement : tout ou partie d'une flotte, jusqu'à 10 cases. Cliquez une case où vous avez "
                                   "des navires, puis la case d'arrivée (en jaune ; en rouge, un adversaire à attaquer).");
                if (pending.zep_sel && pending.zep_hops.empty()) {
                    const auto fleets = zephyr_fleets();
                    const auto f = fleets.find(*pending.zep_sel);
                    const int have = f == fleets.end() ? 0 : f->second.second;
                    ImGui::Text("Case (%d,%d) : %d navire(s)", pending.zep_sel->x, pending.zep_sel->y, have);
                    ImGui::SetNextItemWidth(110);
                    ImGui::InputInt("Navires emmenés", &pending.zep_count);
                    pending.zep_count = std::clamp(pending.zep_count, 1, std::max(1, have));
                }
                if (!pending.zep_hops.empty()) {
                    const auto& hp = pending.zep_hops.front();
                    ImGui::BulletText("%d navire(s) (%d,%d) -> (%d,%d)", hp.count, hp.from.x, hp.from.y, hp.to.x, hp.to.y);
                    if (ImGui::Button("Annuler le déplacement")) {
                        pending.zep_count = hp.count;
                        pending.zep_hops.clear();
                    } else if (ImGui::Button("Appeler le Zéphyr")) buy(act::sylph_effect(pending.zep_hops));
                }
            } else if (id == "sylph") {
                const int left = 10 - static_cast<int>(pending.zep_hops.size());
                ImGui::Text("Pas restants : %d / 10", left);
                ImGui::TextWrapped("Un pas emmène des navires d'une case à sa voisine. Cliquez une case où vous avez des navires, "
                                   "puis les cases voisines une à une ; entrer chez un adversaire ouvre un combat et termine le Zéphyr.");
                if (pending.zep_sel) {
                    const auto fleets = zephyr_fleets();
                    const auto f = fleets.find(*pending.zep_sel);
                    const int have = f == fleets.end() ? 0 : f->second.second;
                    ImGui::Text("Case (%d,%d) : %d navire(s)", pending.zep_sel->x, pending.zep_sel->y, have);
                    ImGui::SetNextItemWidth(110);
                    ImGui::InputInt("Navires emmenés", &pending.zep_count);
                    pending.zep_count = std::clamp(pending.zep_count, 1, std::max(1, have));
                }
                for (std::size_t i = 0; i < pending.zep_hops.size(); ++i) {
                    const auto& hp = pending.zep_hops[i];
                    ImGui::BulletText("%d : %d navire(s) (%d,%d) -> (%d,%d)", static_cast<int>(i + 1), hp.count, hp.from.x, hp.from.y,
                                      hp.to.x, hp.to.y);
                }
                if (!pending.zep_hops.empty() && ImGui::Button("Annuler le dernier pas")) {
                    pending.zep_sel = pending.zep_hops.back().from;
                    pending.zep_count = pending.zep_hops.back().count;
                    pending.zep_hops.pop_back();
                }
                if (!pending.zep_hops.empty() && ImGui::Button("Appeler le Zéphyr")) buy(act::sylph_effect(pending.zep_hops));
            }
            if (id == "chimera" && view->creature_discard.empty())
                ImGui::TextUnformatted("La défausse est vide : la Chimère n'a rien à copier.");
            ImGui::Separator();
            // Règle officielle (FAQ) : un effet possible est obligatoire ; sans cible, on achète la carte sans effet.
            if (ImGui::Button("Acheter sans effet")) buy(act::no_effect());
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Seulement si l'effet est impossible (aucune cible), ou pour le Sphinx et le Zéphyr :\n"
                                  "un effet possible est obligatoire, même contre vous.");
            if (ImGui::Button("Annuler")) pending = {};
            ImGui::End();
        }
        if (pending.active && ui_shot_phase != "sphinx" && ui_shot_phase != "sylph" && !(view && view->phase == "actions" && view->actor() == seat)) pending = {};

        // Défausse des créatures : galerie en surimpression (gallery_open), dessinée avec le jeu.

        // --- Menu d'une carte créature (clic droit) ---------------------------------------------------
        if (open_creature_ctx) { ImGui::OpenPopup("ctx_creature"); open_creature_ctx = false; }
        if (ImGui::BeginPopup("ctx_creature")) {
            const bool zeus = view && view->phase == "actions" && view->actor() == seat && view->acting_god() == std::optional<std::string>("zeus") &&
                              !(view->battle && view->battle->deciding);
            const auto me = view ? view->player(seat) : nullptr;
            const bool can_pay = me && me->gold && *me->gold >= 1;
            const bool filled = view && static_cast<std::size_t>(creature_ctx_slot) < view->creature_track.size() && view->creature_track[static_cast<std::size_t>(creature_ctx_slot)];
            if (!filled) ImGui::TextDisabled("Emplacement vide.");
            else {
                const std::string id = *view->creature_track[static_cast<std::size_t>(creature_ctx_slot)];
                const auto god = view->acting_god().value_or("");
                const bool my_turn_now = view->phase == "actions" && view->actor() == seat && !view->pending_metropolis && !(view->battle && view->battle->deciding);
                const int price = creature_price(creature_ctx_slot);
                const bool can_call = my_turn_now && god != "apollo" && me && me->gold && *me->gold >= price && creature_supported(id);
                const std::string label = "Appeler " + iraklia::creature_name(id) + " (" + std::to_string(price) + " PO)" + (creature_supported(id) ? "" : " - pas encore dans l'interface");
                if (ImGui::MenuItem(label.c_str(), nullptr, false, can_call)) {
                    pending = {};
                    pending.active = true;
                    pending.slot = creature_ctx_slot;
                    pending.id = id;
                    pending.count = 1;
                }
                if (zeus && ImGui::MenuItem("Remplacer cette créature (1 PO)", nullptr, false, can_pay)) send_action(act::replace_creature(seat, creature_ctx_slot));
                if (!zeus) ImGui::TextDisabled("Remplacer : seulement quand Zeus joue.");
            }
            ImGui::EndPopup();
        }

        // --- Recrutement de plusieurs unités sur une même case/île -----------------------------------
        if (open_spawn) { ImGui::OpenPopup("Recruter plusieurs"); open_spawn = false; }
        if (ImGui::BeginPopupModal("Recruter plusieurs", nullptr, ImGuiWindowFlags_AlwaysAutoResize) ) {
            if (!view || spawn_kind == Spawn::None) ImGui::CloseCurrentPopup();
            else {  // flottes uniquement : plusieurs arrivent ensemble pour attaquer ; les troupes se recrutent une par une
                const auto me = view->player(seat);
                const int gold = me && me->gold ? *me->gold : 0;
                const auto res = iraklia::reserve_of(*view, seat);
                const int total = static_cast<int>(iraklia::prices::kFleet.size());
                const int max_n = std::max(1, std::min(total - view->turn_recruited, res.fleets));
                ImGui::Text("Flottes à recruter en (%d, %d)", spawn_hex.x, spawn_hex.y);
                ImGui::SetNextItemWidth(140);
                ImGui::InputInt("Nombre", &spawn_n);
                spawn_n = std::clamp(spawn_n, 1, max_n);
                const auto cost = iraklia::prices::recruit_cost(iraklia::prices::kFleet, view->turn_recruited, spawn_n);
                ImGui::Text("Coût total : %d PO (maximum %d d'un coup)", cost.value_or(0), max_n);
                ImGui::BeginDisabled(!cost || *cost > gold);
                if (ImGui::Button("Recruter")) {
                    send_action(act::recruit_fleets(seat, std::vector<iraklia::Hex>(static_cast<std::size_t>(spawn_n), spawn_hex)));
                    spawn_kind = Spawn::None;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button("Annuler")) { spawn_kind = Spawn::None; ImGui::CloseCurrentPopup(); }
            }
            ImGui::EndPopup();
        }

        // --- Menu contextuel (clic droit) ---------------------------------------------------------
        if (open_ctx) { ImGui::OpenPopup("ctx"); open_ctx = false; }
        if (ImGui::BeginPopup("ctx")) {
            if (!ctx_hex || !view || !board) ImGui::CloseCurrentPopup();
            else {
                const auto& v = *view;
                const auto* tile = board->tile_at(*ctx_hex);
                const int isl = tile && tile->land ? tile->island : 0;
                const bool my_turn = v.phase == "actions" && v.actor() == seat && !v.pending_metropolis && !(v.battle && v.battle->deciding);
                const std::string god = v.acting_god().value_or("");
                if (isl) ImGui::Text("Île %d (%d, %d)", isl, ctx_hex->x, ctx_hex->y);
                else ImGui::Text("Mer (%d, %d)", ctx_hex->x, ctx_hex->y);
                ImGui::Separator();
                int shown = 0;
                auto item = [&](const std::string& label, bool enabled = true) { ++shown; return ImGui::MenuItem(label.c_str(), nullptr, false, enabled); };
                // Un déplacement (Poséidon, Arès) coûte 1 PO : prix affiché, entrée grisée si on ne peut pas payer.
                const std::string move_price = " (" + std::to_string(iraklia::prices::kMove) + " PO)";
                const bool can_move = v.player(seat) && v.player(seat)->gold && *v.player(seat)->gold >= iraklia::prices::kMove;
                const bool deciding = v.battle && v.battle->deciding && *v.battle->deciding == seat;
                if (deciding) {  // clic droit pendant un combat : continuer ou battre en retraite vers la case/île visée
                    ++shown;
                    ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, "Combat : votre décision");
                    if (ImGui::MenuItem("Continuer le combat (tenir bon)")) send_action(act::stand(seat));
                    bool found = false;
                    for (const auto& o : combat.options) {
                        const bool here = o.is_array() ? (iraklia::Hex{o.at(0).get<int>(), o.at(1).get<int>()} == *ctx_hex) : (isl != 0 && o.get<int>() == isl);
                        if (!here) continue;
                        found = true;
                        if (ImGui::MenuItem("Battre en retraite ici")) {
                            if (o.is_array()) send_action(act::retreat_sea(seat, {o.at(0).get<int>(), o.at(1).get<int>()}));
                            else send_action(act::retreat_land(seat, o.get<int>()));
                        }
                    }
                    if (!found) ImGui::TextDisabled(combat.options.empty() ? "Aucune retraite possible." : "Retraite : clic droit sur une case éclairée en jaune.");
                } else if (!my_turn) ImGui::TextDisabled("Pas votre tour.");
                else if (god == "poseidon" && session.active) {  // déplacement avancé en cours : seulement « Avancer ici »
                    bool offered = false;
                    if (!isl && session.steps.size() < 3) {
                        std::set<iraklia::Hex> enemies;
                        for (const auto& [pos, f] : v.fleets) if (f.first != seat) enemies.insert(pos);
                        const std::set<iraklia::Hex> blocked = fleet_walls(v);
                        offered = iraklia::reachable_in(*board, session.pos, 1, enemies, blocked).count(*ctx_hex) > 0;
                        if (offered && item("Avancer ici")) {
                            session.steps.push_back({*ctx_hex, 0, 0});
                            session.pos = *ctx_hex;
                            if (enemies.count(*ctx_hex)) {  // entrer chez un ennemi termine le trajet : bataille navale
                                send_action(act::move_fleets(seat, session.origin, session.count, session.steps));
                                session = {};
                            }
                        }
                    }
                    if (!offered) ImGui::TextDisabled("Déplacement en cours : cliquez une mer voisine éclairée (ou Finir / Annuler).");
                } else {
                    if (god == "poseidon" && fleet_origin && !isl) {
                        const auto it = fleet_reach.find(*ctx_hex);
                        if (it != fleet_reach.end()) {
                            const auto fl = v.fleets.find(*fleet_origin);
                            const int n = fl == v.fleets.end() ? 0 : fl->second.second;
                            std::vector<act::Step> steps;
                            for (const auto& c : it->second) steps.push_back({c, 0, 0});
                            if (n > 0 && item("Déplacer" + move_price, can_move))
                                send_action(act::move_fleets(seat, *fleet_origin, n, steps));
                            // un navire seul aussi : case par case, il peut ramasser d'autres navires en chemin
                            if (n > 0 && item("Déplacement avancé…" + move_price, can_move)) {
                                part_origin = *fleet_origin; part_total = n; part_n = 1; part_steps = steps; open_part = true;
                            }
                        }
                    }
                    if (god == "ares" && troop_origin && isl && isl != *troop_origin && troop_reach.count(isl)) {
                        const auto tl = v.troops.find(*troop_origin);
                        const int n = tl == v.troops.end() ? 0 : tl->second.second;
                        if (n > 0 && item("Déplacer" + move_price, can_move))
                            send_action(act::move_troops(seat, *troop_origin, isl, n));
                        if (n > 1 && item("Déplacement avancé…" + move_price, can_move)) {  // les autres restent sur place
                            tpart_origin = *troop_origin; tpart_dest = isl; tpart_total = n; tpart_n = 1; open_tpart = true;
                        }
                    }
                    const auto me = v.player(seat);
                    const int gold = me && me->gold ? *me->gold : 0;
                    const auto res = iraklia::reserve_of(v, seat);
                    const auto owner_of = [&](int island) { const auto o = v.island_owner.find(island); return o == v.island_owner.end() ? 0 : o->second; };
                    if (god == "poseidon" && !isl) {
                        // Une flotte ne peut apparaître que sur une mer voisine d'une de nos îles, libre d'ennemis et du Kraken.
                        static constexpr int kD[6][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, -1}};
                        bool next_to_own = false;
                        for (const auto& d : kD) {
                            const auto* nt = board->tile_at({ctx_hex->x + d[0], ctx_hex->y + d[1]});
                            if (nt && nt->land && owner_of(nt->island) == seat) next_to_own = true;
                        }
                        const auto fl = v.fleets.find(*ctx_hex);
                        const bool enemy_here = fl != v.fleets.end() && fl->second.first != seat;
                        const bool kraken_here = v.kraken && *v.kraken == *ctx_hex;
                        const auto one = iraklia::prices::recruit_cost(iraklia::prices::kFleet, v.turn_recruited, 1);
                        if (next_to_own && !kraken_here && one && res.fleets > 0) {
                            const std::string price = *one ? std::to_string(*one) + " PO" : "gratuit";
                            const std::string verb = enemy_here ? "Attaquer en recrutant une flotte" : "Recruter une flotte ici";
                            ++shown;
                            if (ImGui::MenuItem((verb + " (" + price + ")").c_str(), nullptr, false, *one <= gold))
                                send_action(act::recruit_fleets(seat, {*ctx_hex}));
                            // Plusieurs flottes d'un coup n'ont de sens que pour une attaque : elles arrivent ensemble.
                            if (enemy_here && iraklia::prices::recruit_cost(iraklia::prices::kFleet, v.turn_recruited, 2) && res.fleets > 1) {
                                ++shown;
                                if (ImGui::MenuItem("Attaquer en recrutant plusieurs flottes…")) {
                                    spawn_kind = Spawn::Fleets; spawn_hex = *ctx_hex; spawn_n = 2; open_spawn = true;
                                }
                            }
                        }
                    }
                    if (god == "ares" && isl && owner_of(isl) == seat) {
                        const auto one = iraklia::prices::recruit_cost(iraklia::prices::kTroop, v.turn_recruited, 1);
                        const auto tr = v.troops.find(isl);
                        const bool foreign_troops = tr != v.troops.end() && tr->second.first != seat;
                        if (one && res.troops > 0 && !foreign_troops) {
                            const std::string price = *one ? std::to_string(*one) + " PO" : "gratuit";
                            ++shown;
                            if (ImGui::MenuItem(("Recruter une troupe ici (" + price + ")").c_str(), nullptr, false, *one <= gold))
                                send_action(act::recruit_troops(seat, {isl}));
                        }
                    }
                    if (isl && god != "apollo" && !god.empty() && owner_of(isl) == seat) {
                        const auto bs = v.buildings.find(isl);
                        // Emplacement i = case i de l'île (même ordre que la carte). On construit sur la case cliquée si elle
                        // est libre, sinon sur la case libre la plus proche d'elle.
                        int free_slot = -1;
                        if (bs != v.buildings.end()) {
                            const auto island_it = board->islands.find(isl);
                            const sf::Vector2f clicked = layout.to_screen(*ctx_hex);
                            float best = 1e9f;
                            for (std::size_t i = 0; i < bs->second.size(); ++i) {
                                // L'emplacement 1 est bloqué par une Métropole qui occupe aussi l'emplacement 0 (miroir de slots.is_blocked).
                                if (bs->second[i] || (i == 1 && bs->second[0] && *bs->second[0] == "metropolis")) continue;
                                float d = static_cast<float>(i);  // sans la case : le premier libre
                                if (island_it != board->islands.end() && i < island_it->second.tiles.size()) {
                                    const sf::Vector2f at = layout.to_screen(island_it->second.tiles[i]) - clicked;
                                    d = at.x * at.x + at.y * at.y;
                                }
                                if (d < best) { best = d; free_slot = static_cast<int>(i); }
                            }
                        }
                        const char* bname = god == "poseidon" ? "un port" : god == "ares" ? "une forteresse" : god == "zeus" ? "un temple" : "une université";
                        if (free_slot >= 0) {
                            ++shown;
                            const std::string kind = god == "poseidon" ? "port" : god == "ares" ? "fortress" : god == "zeus" ? "temple" : "university";
                            const auto build_at = [&](int slot) {
                                // Les 4 types réunis donnent une Métropole : on la place sur cette île.
                                std::set<std::string> kinds{kind};
                                for (const auto& [i2, slots] : v.buildings)
                                    if (owner_of(i2) == seat) for (const auto& b : slots) if (b) kinds.insert(*b);
                                const bool complete = kinds.count("port") && kinds.count("fortress") && kinds.count("temple") && kinds.count("university");
                                if (complete) {  // le 4e bâtiment est posé, puis on choisit l'île de la Métropole (fenêtre dédiée)
                                    metro = {}; metro.active = true; metro.island = isl; metro.slot = slot; metro.kind = kind;
                                } else send_action(act::build(seat, isl, slot));
                            };
                            const bool can_pay = gold >= iraklia::prices::kBuild;
                            building_icon(kind, 20.f);
                            if (ImGui::MenuItem((std::string("Construire ") + bname + " ici (" + std::to_string(iraklia::prices::kBuild) + " PO)").c_str(), nullptr, false, can_pay))
                                build_at(free_slot);
                            // Emplacements 0 et 1 : ceux de la future Métropole, qui écrasera ce qui y est bâti.
                            const bool island_has_metro = std::ranges::any_of(bs->second, [](const auto& b) { return b && *b == "metropolis"; });
                            if (prefs.city_warning && !island_has_metro && bs->second.size() >= 2 && free_slot <= 1) {  // en option
                                ImGui::TextDisabled("Cette case sera recouverte par la future Métropole.");
                                for (std::size_t k = 2; k < bs->second.size(); ++k)
                                    if (!bs->second[k]) {
                                        if (ImGui::MenuItem("Construire hors de la future Métropole", nullptr, false, can_pay)) build_at(static_cast<int>(k));
                                        break;
                                    }
                            }
                        } else if (bs != v.buildings.end()) {
                            ++shown;
                            ImGui::TextDisabled("Aucun emplacement libre sur cette île.");
                        }
                    }
                    // Apollon : le premier joueur pose la corne d'abondance sur l'une de ses îles.
                    if (god == "apollo" && !v.apollo_order.empty() && v.apollo_order.front() == seat && isl && owner_of(isl) == seat) {
                        ++shown;
                        if (ImGui::MenuItem("Poser la corne d'abondance ici")) { apollo_island = isl; open_end_from_menu = true; }
                    }
                    if (god == "zeus" || god == "athena") {  // prêtre / philosophe supplémentaire (le premier arrive tout seul)
                        const auto cost = god == "zeus" ? iraklia::prices::recruit_cost(iraklia::prices::kPriest, v.turn_recruited, 1)
                                                        : iraklia::prices::recruit_cost(iraklia::prices::kPhilosopher, v.turn_recruited, 1);
                        if (cost && (god != "zeus" || priests_left() > 0)) {
                            ++shown;
                            const std::string what = god == "zeus" ? "un prêtre" : "un philosophe";
                            if (ImGui::MenuItem(("Recruter " + what + " (" + (*cost ? std::to_string(*cost) + " PO" : std::string("gratuit")) + ")").c_str(), nullptr, false, *cost <= gold))
                                recruit_mind(god);
                        }
                    }
                    if (shown == 0) ImGui::TextDisabled("Aucune action possible ici.");
                    ImGui::Separator();
                    if (ImGui::MenuItem("Terminer mon tour…")) open_end_from_menu = true;
                }
            }
            ImGui::EndPopup();
        }

        track_hover.reset();
        creature_hover.reset();
        if (view && !ImGui::GetIO().WantCaptureMouse && !gallery_open()) {
            const auto mouse = sf::Vector2f(sf::Mouse::getPosition(window));
            track_hover = iraklia::track_hit(*view, track_area(), mouse);
            creature_hover = iraklia::creature_hit(track_area(), mouse);
        }
        if (view && !spot_last_frame && creature_hover && creature_hover->kind == iraklia::CreatureHit::Kind::Slot &&
            static_cast<std::size_t>(creature_hover->slot) < view->creature_track.size() &&
            view->creature_track[static_cast<std::size_t>(creature_hover->slot)]) {
            const auto& id = *view->creature_track[static_cast<std::size_t>(creature_hover->slot)];
            ImGui::BeginTooltip();
            ImGui::TextUnformatted(iraklia::creature_name(id).c_str());
            if (const auto* info = iraklia::creature_info(id)) {
                ImGui::TextColored(info->figurine ? ImVec4{0.85f, 0.67f, 1.f, 1.f} : ImVec4{0.8f, 0.8f, 0.7f, 1.f}, "%s", info->figurine ? "Figurine (effet durable)" : "Effet immédiat");
                ImGui::PushTextWrapPos(320.f);
                ImGui::TextWrapped("%s", info->effect);
                ImGui::PopTextWrapPos();
            }
            ImGui::TextDisabled("Clic droit : actions");
            ImGui::EndTooltip();
        }
        hovered.reset();
        if (board && !ImGui::GetIO().WantCaptureMouse && !gallery_open())
            hovered = layout.from_screen(*board, sf::Vector2f(sf::Mouse::getPosition(window)));
        if (ui_shot_phase == "hover" && view && board && !hovered) {  // démo pour les captures : une île à bâtiments, l'infobulle à côté
            for (const auto& [i2, owner] : view->island_owner) {
                const auto bs = view->buildings.find(i2);
                const auto it = board->islands.find(i2);
                if (owner > 0 && bs != view->buildings.end() && it != board->islands.end() && bs->second.size() >= 2) { hovered = it->second.tiles.back(); break; }
            }
            if (hovered) ImGui::SetNextWindowPos({layout.to_screen(*hovered).x + 20.f, layout.to_screen(*hovered).y + 10.f});
        }
        if (hovered && board) {
            const auto* t = board->tile_at(*hovered);
            ImGui::BeginTooltip();
            ImGui::Text("(%d, %d)", hovered->x, hovered->y);
            if (t && t->land) {
                // cornes d'abondance de l'île : celles de la carte et celles posées par Apollon
                const auto isl = board->islands.find(t->island);
                int horns = isl == board->islands.end() ? 0 : isl->second.horns;
                if (view) if (const auto x = view->extra_prosperity.find(t->island); x != view->extra_prosperity.end()) horns += x->second;
                ImGui::Text("Île %d - %s", t->island,
                            horns == 0 ? "aucune corne d'abondance" : (std::to_string(horns) + (horns > 1 ? " cornes d'abondance" : " corne d'abondance")).c_str());
            } else ImGui::TextUnformatted(t && t->horn ? "Mer - une corne d'abondance (+1 PO de revenu au joueur dont la flotte y est)"
                                                       : "Mer - pas de corne d'abondance");
            if (view) {
                if (const auto f = view->fleets.find(*hovered); f != view->fleets.end())
                    ImGui::TextColored(imcolor(f->second.first), "%d flotte(s) de %s", f->second.second, pseudo(f->second.first).c_str());
                if (t && t->land) {
                    if (const auto o = view->island_owner.find(t->island); o != view->island_owner.end() && o->second)
                        ImGui::TextColored(imcolor(o->second), "Propriétaire : %s%s", pseudo(o->second).c_str(), o->second == seat ? " (vous)" : "");
                    if (const auto tr = view->troops.find(t->island); tr != view->troops.end())
                        ImGui::TextColored(imcolor(tr->second.first), "%d troupe(s) de %s", tr->second.second, pseudo(tr->second.first).c_str());
                    // Bâtiments de l'île, un emplacement par case ; celui de la case survolée est marqué d'une flèche.
                    if (const auto bs = view->buildings.find(t->island); bs != view->buildings.end()) {
                        static const std::map<std::string, const char*> kNames = {{"port", "Port"}, {"fortress", "Forteresse"}, {"temple", "Temple"},
                                                                                   {"university", "Université"}, {"metropolis", "Métropole"}};
                        int here = -1;
                        if (const auto it = board->islands.find(t->island); it != board->islands.end())
                            for (std::size_t k = 0; k < it->second.tiles.size(); ++k) if (it->second.tiles[k] == *hovered) here = static_cast<int>(k);
                        ImGui::Separator();
                        for (std::size_t k = 0; k < bs->second.size(); ++k) {
                            const auto& b = bs->second[k];
                            const bool blocked = !b && k == 1 && bs->second[0] && *bs->second[0] == "metropolis";
                            ImGui::TextUnformatted(static_cast<int>(k) == here ? ">" : " ");
                            ImGui::SameLine();
                            if (b && building_icon(*b, 22.f)) ImGui::TextUnformatted(kNames.count(*b) ? kNames.at(*b) : b->c_str());
                            else if (b) ImGui::TextUnformatted(b->c_str());
                            else ImGui::TextDisabled(blocked ? "occupé par la Métropole" : "emplacement libre");
                        }
                    }
                }
            }
            ImGui::EndTooltip();
        }

        // Plateau et piste : l'état d'avant tant que le son du résultat n'est pas parti (voir held_view).
        while (!held_steps.empty() && anim_now >= held_steps.front().until) held_steps.pop_front();
        const bool holding = !held_steps.empty() && held_steps.front().view && view;
        std::optional<iraklia::GameView> no_view;
        auto& held_view = holding ? held_steps.front().view : no_view;  // l'étape montrée (après l'échange : l'état réel)
        if (holding) std::swap(view, held_view);
        // Nos PO affichées : celles de l'état réel (pas du plateau retenu) moins les pièces gagnées encore en vol
        // (les arrivées sont retirées de incoming_coins), pour que le compteur monte d'une à chaque arrivée.
        // Pièces volées : comptées tant qu'elles ne sont pas parties, le compteur baisse d'une à chaque départ.
        const auto gold_shown = [&]() -> std::optional<int> {
            // Plateau retenu (animations d'un coup) : le compteur suit l'or réel, pas celui de l'état d'avant, même
            // une fois les pièces envolées (sinon il remontait à l'ancien montant, puis rebaissait à la fin).
            if (incoming_coins.empty() && lost_coins.empty() && !holding) return std::nullopt;
            const auto& live = holding ? held_view : view;
            const auto* me = live ? live->player(seat) : nullptr;
            if (!me || !me->gold) return std::nullopt;
            const auto leaving = std::ranges::count_if(lost_coins, [&](const LostCoin& c) { return anim_now < c.start; });
            return std::max(0, *me->gold - static_cast<int>(incoming_coins.size()) + static_cast<int>(leaving));
        };
        window.clear(sf::Color(18, 52, 86));  // mer
        iraklia::hover_spots().clear();
        const bool waiting_screen = !view && !art_dir.empty();
        if (waiting_screen) {  // en attendant la partie : le défilé des illustrations, en plein écran
            if (!showcase.scanned) {
                showcase.scanned = true;
                std::error_code ec;
                for (const auto& e : std::filesystem::directory_iterator(std::filesystem::path(art_dir) / "full", ec))
                    if (e.path().extension() == ".jpg") showcase.files.push_back(e.path());
                std::shuffle(showcase.files.begin(), showcase.files.end(), sound_rng);
                showcase.current = load_slide(0);
            }
            showcase.t += frame_dt.asSeconds();
            if (showcase.t > kShowcaseSlide - kShowcaseFade && !showcase.next && showcase.files.size() > 1) {
                showcase.next = load_slide(showcase.index + 1);
                if (!showcase.next) {  // illisible : retirée du défilé, plutôt que relue à chaque image
                    showcase.index %= showcase.files.size();
                    const std::size_t bad = (showcase.index + 1) % showcase.files.size();
                    showcase.files.erase(showcase.files.begin() + static_cast<std::ptrdiff_t>(bad));
                    if (bad < showcase.index) --showcase.index;  // l'image affichée garde sa place
                }
            }
            if (showcase.t >= kShowcaseSlide && showcase.next) {  // la suivante continue son zoom : son âge = durée du fondu
                showcase.current = std::move(showcase.next);
                showcase.next.reset();
                ++showcase.index;
                showcase.t -= kShowcaseSlide - kShowcaseFade;
            }
            window.clear(kShowcaseBg);
            // les deux tiers droits de l'écran (le tiers gauche : l'accueil)
            const sf::Vector2f full(window.getSize());
            const float left = std::round(full.x / 3.f);  // le tiers gauche : l'accueil
            const sf::FloatRect free_area({left, 0.f}, {full.x - left, full.y});
            const sf::Vector2f ws = free_area.size, origin = free_area.position;
            // `backing` : un rectangle du fond brun des images sous celle-ci, au même fondu (l'image qui arrive cache
            // l'ancienne ; là où l'ancienne dépasse, elle s'efface en douceur).
            const auto draw_slide = [&](const sf::Texture& tex, float alpha, float age, bool backing) {
                sf::Sprite sprite(tex);
                const sf::Vector2f ts(tex.getSize());
                const float scale = std::min(ws.x / ts.x, ws.y / ts.y) * (1.f + 0.04f * age / kShowcaseSlide);  // léger zoom
                const auto a = static_cast<std::uint8_t>(255.f * std::clamp(alpha, 0.f, 1.f));
                sprite.setOrigin(ts / 2.f);
                sprite.setScale({scale, scale});
                sprite.setPosition(origin + ws / 2.f);
                if (backing) {
                    sf::RectangleShape back(ts * scale);
                    back.setOrigin(ts * scale / 2.f);
                    back.setPosition(origin + ws / 2.f);
                    back.setFillColor(sf::Color(kShowcaseBg.r, kShowcaseBg.g, kShowcaseBg.b, a));
                    window.draw(back);
                }
                sprite.setColor(sf::Color(255, 255, 255, a));
                window.draw(sprite);
            };
            const float fade = std::clamp((showcase.t - (kShowcaseSlide - kShowcaseFade)) / kShowcaseFade, 0.f, 1.f);
            const float fade_in = std::clamp(showcase.t / kShowcaseFade, 0.f, 1.f);
            if (showcase.current) draw_slide(*showcase.current, (showcase.index == 0 ? fade_in : 1.f) * (showcase.next ? 1.f - fade : 1.f), showcase.t, false);
            if (showcase.next) draw_slide(*showcase.next, fade, showcase.t - (kShowcaseSlide - kShowcaseFade), true);  // par-dessus, en fondu
            // le nom, en bas (dieu ou créature)
            if (!showcase.files.empty()) {
                const auto name_of = [&](std::size_t i) {
                    const std::string id = showcase.files[i % showcase.files.size()].stem().string();
                    if (id == "zeus" || id == "poseidon" || id == "ares" || id == "athena" || id == "apollo") return std::string(god_label(id));
                    if (id == "hades") return std::string("Hadès");
                    return iraklia::creature_name(id);
                };
                if (ImFont* f = g_big_font ? g_big_font : ImGui::GetFont()) {
                    ImDrawList* dl = ImGui::GetBackgroundDrawList();
                    const auto caption = [&](const std::string& name, float alpha) {
                        const ImVec2 sz = f->CalcTextSizeA(f->FontSize, FLT_MAX, 0.f, name.c_str());
                        const ImVec2 at{std::round(origin.x + ws.x / 2.f - sz.x / 2.f), std::round(origin.y + ws.y - sz.y - 28.f)};
                        const int a = static_cast<int>(255.f * alpha);
                        dl->AddRectFilled({at.x - 16.f, at.y - 6.f}, {at.x + sz.x + 16.f, at.y + sz.y + 6.f}, IM_COL32(16, 12, 10, a * 190 / 255), 8.f);
                        dl->AddText(f, f->FontSize, at, IM_COL32(240, 226, 190, a), name.c_str());
                    };
                    caption(name_of(showcase.index), showcase.next ? 1.f - fade : (showcase.index == 0 ? fade_in : 1.f));
                    if (showcase.next) caption(name_of(showcase.index + 1), fade);
                }
            }
        }
        if (board && !waiting_screen) {
            // Combat en cours d'animation : la case montre l'emblème des deux camps, même si l'état reçu n'a déjà
            // plus de combat (un combat commencé et fini dans la même mise à jour : fuite immédiate, élimination).
            // dès que l'unité qui attaque arrive sur la case (sans déplacement animé : avec la scène du combat)
            const auto combat_arrived = [&] {
                const Mover* last = nullptr;  // le déplacement le plus récent vers la case du combat
                for (const auto& mv : movers) {
                    const bool here = mv.fleet ? (combat.where.is_array() && !mv.path.empty() &&
                                                  mv.path.back() == iraklia::Hex{combat.where.at(0).get<int>(), combat.where.at(1).get<int>()})
                                               : (combat.where.is_number() && mv.to_island == combat.where.get<int>());
                    if (here && (!last || mv.start > last->start)) last = &mv;
                }
                return last ? anim_now >= last->start + last->duration : anim_now >= combat.appear_at;
            };
            const bool combat_mark = view && !combat.kind.empty() && !combat.where.is_null() && combat_arrived() &&
                                     !(!combat.result.empty() && combat.result_at >= 0.f && anim_now >= combat.result_at);
            if (view && (!building_swaps.empty() || (combat_mark && !view->battle))) {
                auto shown = *view;
                if (combat_mark && !shown.battle) {
                    iraklia::BattleInfo b;
                    b.kind = combat.kind;
                    if (combat.kind == "sea" && combat.where.is_array()) b.sea_where = iraklia::Hex{combat.where.at(0).get<int>(), combat.where.at(1).get<int>()};
                    else if (combat.where.is_number()) b.island = combat.where.get<int>();
                    b.attacker = combat.attacker;
                    b.defender = combat.defender;
                    shown.battle = b;
                }
                for (const auto& sw : building_swaps)
                    if (anim_now >= sw.start)
                        if (auto it = shown.buildings.find(sw.island); it != shown.buildings.end() && sw.slot < it->second.size())
                            it->second[sw.slot].reset();
                iraklia::draw_game(window, *board, shown, layout, digits, sel_hex);
            } else if (view) iraklia::draw_game(window, *board, *view, layout, digits, sel_hex);
            // avant la partie : les départs de la carte, sauf s'ils seront tirés au sort (ils tromperaient chaque siège)
            else iraklia::draw_board(window, *board, layout, hovered, !(in_room && room_rules.shuffle_starts));
            {   // Place de la future Métropole : liseré pointillé sur l'île où l'on peut construire, survolée ou visée par le menu
                static std::map<int, float> city_hint;  // opacité du liseré, par île (fondu d'entrée et de sortie)
                int target_island = 0;
                if (view && view->phase == "actions" && view->actor() == seat && !view->battle && !view->pending_metropolis) {
                    const auto god = view->acting_god();
                    const std::optional<iraklia::Hex> at = ImGui::IsPopupOpen("ctx") ? ctx_hex : hovered;
                    if (god && (*god == "poseidon" || *god == "ares" || *god == "zeus" || *god == "athena") && at)
                        if (const auto* t = board->tile_at(*at); t && t->land) {
                            const auto o = view->island_owner.find(t->island);
                            const auto bs = view->buildings.find(t->island);
                            const bool metro_here = bs != view->buildings.end() &&
                                                    std::ranges::any_of(bs->second, [](const auto& b) { return b && *b == "metropolis"; });
                            if (o != view->island_owner.end() && o->second == seat && !metro_here) target_island = t->island;
                        }
                }
                if (target_island) city_hint.try_emplace(target_island, 0.f);
                for (auto it = city_hint.begin(); it != city_hint.end();) {
                    it->second = std::clamp(it->second + (it->first == target_island ? 1.f : -1.f) * frame_dt.asSeconds() / 0.2f, 0.f, 1.f);
                    if (it->second <= 0.f && it->first != target_island) { it = city_hint.erase(it); continue; }
                    iraklia::draw_city_hint(window, layout, *board, it->first, it->second);
                    ++it;
                }
            }
            for (const auto& sw : building_swaps) {
                const float t = anim_now - sw.start;
                const auto isl = board->islands.find(sw.island);
                if (t < 0.f || isl == board->islands.end() || sw.slot >= isl->second.tiles.size()) continue;
                const iraklia::Hex tile = isl->second.tiles[sw.slot];
                const float u = t / kSwapTime;
                {   // anneau d'or qui s'ouvre et s'éteint
                    const float rr = layout.size * (0.45f + 0.55f * u);
                    sf::CircleShape ring(rr, 48);
                    ring.setOrigin({rr, rr});
                    ring.setPosition(layout.to_screen(tile) + sf::Vector2f{0.f, layout.size * 0.12f});
                    ring.setFillColor(sf::Color(255, 210, 90, static_cast<std::uint8_t>(60.f * (1.f - u))));
                    ring.setOutlineColor(sf::Color(255, 220, 120, static_cast<std::uint8_t>(230.f * (1.f - u))));
                    ring.setOutlineThickness(3.f);
                    window.draw(ring);
                }
                const float out = std::clamp(t / 0.5f, 0.f, 1.f);  // l'ancien : tourne, rétrécit, s'efface
                if (out < 1.f) iraklia::draw_building(window, layout, tile, sw.from, 1.f - 0.8f * out, 1.f - out, 180.f * out * out);
                const float in = std::clamp((t - 0.4f) / 0.6f, 0.f, 1.f);  // le nouveau : surgit, dépasse un peu, se pose
                if (in > 0.f) {
                    const float pop = in < 0.7f ? in / 0.7f * 1.2f : 1.2f - 0.2f * (in - 0.7f) / 0.3f;
                    iraklia::draw_building(window, layout, tile, sw.to, pop, std::min(1.f, in * 2.f));
                }
            }
            auto glow = [&](iraklia::Hex h, sf::Color c, float r) {
                sf::CircleShape dot(layout.size * r, 48);
                dot.setOrigin({layout.size * r, layout.size * r});
                dot.setPosition(layout.to_screen(h));
                dot.setFillColor(c);
                window.draw(dot);
            };
            if (metro.active && view)  // îles possibles pour la Métropole (jaune), île choisie (blanc)
                for (const int i2 : metro_islands())
                    if (const auto it = board->islands.find(i2); it != board->islands.end())
                        for (const auto& t : it->second.tiles) glow(t, i2 == metro.target ? sf::Color(255, 255, 255, 150) : sf::Color(255, 230, 80, 120), 0.55f);
            if (pending.active && pending.id == "sphinx" && view) {  // Sphinx : unités revendables (clair), unités choisies (rouge, avec le nombre)
                const auto badge = [&](sf::Vector2f c, int n) {
                    sf::CircleShape d(layout.size * 0.3f, 24);
                    d.setOrigin({layout.size * 0.3f, layout.size * 0.3f});
                    d.setPosition(c + sf::Vector2f{layout.size * 0.45f, layout.size * 0.45f});
                    d.setFillColor(sf::Color(220, 50, 40));
                    d.setOutlineColor(sf::Color::White);
                    d.setOutlineThickness(2.f);
                    window.draw(d);
                    if (have_font) {
                        sf::Text txt(font, "-" + std::to_string(n), static_cast<unsigned>(std::max(10.f, layout.size * 0.36f)));
                        txt.setStyle(sf::Text::Bold);
                        const auto b = txt.getLocalBounds();
                        txt.setOrigin({b.position.x + b.size.x / 2.f, b.position.y + b.size.y / 2.f});
                        txt.setPosition(d.getPosition());
                        window.draw(txt);
                    }
                };
                for (const auto& [cell, f] : view->fleets) {
                    if (f.first != seat) continue;
                    const auto it = pending.sph_fleets.find(cell);
                    const int n = it == pending.sph_fleets.end() ? 0 : it->second;
                    glow(cell, n > 0 ? sf::Color(255, 70, 50, 150) : sf::Color(255, 255, 255, 70), 0.55f);
                    if (n > 0) badge(layout.to_screen(cell), n);
                }
                for (const auto& [isl2, tr] : view->troops) {
                    if (tr.first != seat) continue;
                    const auto it = pending.sph_troops.find(isl2);
                    const int n = it == pending.sph_troops.end() ? 0 : it->second;
                    if (const auto bi = board->islands.find(isl2); bi != board->islands.end() && !bi->second.tiles.empty()) {
                        for (const auto& tile : bi->second.tiles) glow(tile, n > 0 ? sf::Color(255, 70, 50, 130) : sf::Color(255, 255, 255, 50), 0.55f);
                        if (n > 0) badge(layout.to_screen(bi->second.tiles.front()), n);
                    }
                }
            }
            if (pending.active && pending.id == "sylph" && view) {  // Zéphyr : pas prévus, case choisie et voisines
                for (const auto& hp : pending.zep_hops) {
                    glow(hp.from, sf::Color(120, 255, 140, 90), 0.3f);
                    glow(hp.to, sf::Color(120, 255, 140, 170), 0.4f);
                }
                const auto fleets = zephyr_fleets();
                for (const auto& [cell, fl] : fleets) {  // flottes après les pas prévus, là où elles diffèrent
                    const auto now = view->fleets.find(cell);
                    if (now != view->fleets.end() && now->second == fl) continue;
                    if (fl.second > 0) glow(cell, sf::Color(120, 255, 140, 200), 0.25f);
                }
                if (pending.zep_sel && !zephyr_closed() && view->rules.zephyr_jump) {  // variante : toute la portée
                    glow(*pending.zep_sel, sf::Color(255, 255, 255, 150), 0.55f);
                    for (const auto& [n, path] : zephyr_jump_reach()) {
                        const auto f = fleets.find(n);
                        const bool enemy = f != fleets.end() && f->second.first != seat && f->second.second > 0;
                        glow(n, enemy ? sf::Color(255, 80, 60, 150) : sf::Color(255, 230, 80, 110), 0.45f);
                    }
                } else if (pending.zep_sel && !zephyr_closed()) {
                    glow(*pending.zep_sel, sf::Color(255, 255, 255, 150), 0.55f);
                    for (int i = 0; i < 6; ++i) {
                        const iraklia::Hex n{pending.zep_sel->x + kNx[i], pending.zep_sel->y + kNy[i]};
                        if (!sea_adjacent(*pending.zep_sel, n) || fleet_walls(*view).count(n)) continue;
                        const auto f = fleets.find(n);
                        const bool enemy = f != fleets.end() && f->second.first != seat && f->second.second > 0;
                        glow(n, enemy ? sf::Color(255, 80, 60, 150) : sf::Color(255, 230, 80, 110), 0.45f);
                    }
                }
            }
            // Flèche épaisse d'une case à une autre (pointe à l'arrivée).
            const auto arrow = [&](iraklia::Hex from, iraklia::Hex to, sf::Color c) {
                const sf::Vector2f a = layout.to_screen(from), b = layout.to_screen(to);
                const sf::Vector2f d = b - a;
                const float len = std::hypot(d.x, d.y);
                if (len < 1.f) return;
                const sf::Vector2f u = d / len, n{-u.y, u.x};
                const float w = layout.size * 0.14f, head = layout.size * 0.42f;
                const sf::Vector2f s = a + u * (layout.size * 0.35f), e = b - u * (layout.size * 0.3f);
                const sf::Vector2f base = e - u * head;
                sf::ConvexShape body(4);
                body.setPoint(0, s + n * (w / 2.f)); body.setPoint(1, base + n * (w / 2.f));
                body.setPoint(2, base - n * (w / 2.f)); body.setPoint(3, s - n * (w / 2.f));
                body.setFillColor(c); body.setOutlineColor(sf::Color(20, 20, 20, 160)); body.setOutlineThickness(1.f);
                sf::ConvexShape tip(3);
                tip.setPoint(0, e); tip.setPoint(1, base + n * (head * 0.6f)); tip.setPoint(2, base - n * (head * 0.6f));
                tip.setFillColor(c); tip.setOutlineColor(sf::Color(20, 20, 20, 160)); tip.setOutlineThickness(1.f);
                window.draw(body);
                window.draw(tip);
            };
            if (pending.active && pending.id == "polyphemus" && pending.step == 1 && view) {
                // Polyphème : flottes à repousser (jaune), flotte en main (blanc) et ses cases possibles (vert),
                // poussées déjà décidées (flèche), flottes détruites (rouge).
                for (const auto& h : pending.poly_todo) glow(h, sf::Color(255, 230, 80, 130), 0.55f);
                if (pending.poly_sel) {
                    glow(*pending.poly_sel, sf::Color(255, 255, 255, 170), 0.6f);
                    for (const auto& o : poly_options(*pending.poly_sel)) {
                        glow(o, sf::Color(90, 230, 110, hovered && *hovered == o ? 200 : 120), 0.5f);
                        if (hovered && *hovered == o) arrow(*pending.poly_sel, o, sf::Color(170, 255, 180, 200));
                    }
                }
                for (const auto& [from, to] : pending.poly_pushes) {
                    if (to) arrow(from, *to, sf::Color(255, 245, 200, 235));
                    else glow(from, sf::Color(230, 40, 30, 150), 0.5f);
                }
            }
            if (pending.active && pending.id == "kraken" && view) {
                // Kraken : case de départ (blanc), chemin en flèches, cases où avancer d'un pas (vert, 1 PO chacune).
                if (!pending.syl_has_origin) {
                    if (hovered)
                        if (const auto* t = board->tile_at(*hovered); t && !t->land) glow(*hovered, sf::Color(255, 255, 255, 110), 0.55f);
                } else {
                    glow(pending.syl_origin, sf::Color(255, 255, 255, 150), 0.55f);
                    iraklia::Hex prev = pending.syl_origin;
                    for (const auto& st : pending.syl_steps) {
                        arrow(prev, st.to, sf::Color(255, 120, 110, 235));
                        prev = st.to;
                    }
                    for (int i = 0; i < 6 && kraken_can_step(); ++i) {  // plus d'or : plus de case proposée
                        const iraklia::Hex n{pending.syl_pos.x + kNx[i], pending.syl_pos.y + kNy[i]};
                        const auto* t = board->tile_at(n);
                        if (!t || t->land) continue;
                        const bool hv = hovered && *hovered == n;
                        glow(n, sf::Color(90, 230, 110, hv ? 200 : 110), 0.5f);
                        if (hv) arrow(pending.syl_pos, n, sf::Color(170, 255, 180, 200));
                    }
                }
            }
            if (bad_click.t < kBadClickSeconds) {  // mauvais clic : la case rougeoie puis s'éteint
                const float k = 1.f - bad_click.t / kBadClickSeconds;
                glow(bad_click.where, sf::Color(235, 35, 25, static_cast<std::uint8_t>(190.f * k)), 0.6f);
            }
            if (sel_island && !fleet_origin)  // île sélectionnée : toutes ses cases
                if (const auto it = board->islands.find(sel_island); it != board->islands.end())
                    for (const auto& t : it->second.tiles) glow(t, sf::Color(255, 255, 255, 60), 0.55f);
            for (const auto& [cell, path] : fleet_reach) glow(cell, sf::Color(255, 230, 80, 140), 0.45f);
            if (flash.t >= 0.f && flash.t < kFlashSeconds && !flash.where.is_null()) {  // round de combat : zone rouge qui monte puis retombe
                const float u = flash.t / kFlashSeconds;
                const float k = std::sin(3.14159265f * u);
                const float strength = k * k;
                const auto soft = [&](iraklia::Hex h) {
                    for (int ring = 5; ring >= 1; --ring) {
                        const float r = 0.45f + 0.16f * static_cast<float>(ring);
                        glow(h, sf::Color(235, 30, 20, static_cast<std::uint8_t>(strength * 46.f)), r);
                    }
                };
                if (flash.kind == "sea" && flash.where.is_array()) soft({flash.where.at(0).get<int>(), flash.where.at(1).get<int>()});
                else if (flash.where.is_number_integer())
                    if (const auto it = board->islands.find(flash.where.get<int>()); it != board->islands.end())
                        for (const auto& t : it->second.tiles) soft(t);
            }
            if (view && view->battle) {  // lieu du combat en rouge, retraites possibles en jaune
                const auto& b = *view->battle;
                if (b.kind == "sea" && b.sea_where) glow(*b.sea_where, sf::Color(255, 60, 40, 150), 0.62f);
                else if (const auto it = board->islands.find(b.island); it != board->islands.end())
                    for (const auto& t : it->second.tiles) glow(t, sf::Color(255, 60, 40, 110), 0.6f);
                if (b.deciding == seat)
                    for (std::size_t i = 0; i < combat.options.size(); ++i) {
                        const auto& o = combat.options[i];
                        const sf::Color c = static_cast<int>(i) == hover_option ? sf::Color(255, 255, 255, 220) : sf::Color(255, 230, 80, 170);
                        if (o.is_array()) glow({o.at(0).get<int>(), o.at(1).get<int>()}, c, 0.5f);
                        else if (const auto it = board->islands.find(o.get<int>()); it != board->islands.end())
                            for (const auto& t : it->second.tiles) glow(t, c, 0.5f);
                    }
            }
            if (view && have_font && !combat.kind.empty() && !combat.where.is_null() && !retreat_pick && anim_now >= combat.appear_at) {
                // Scène du combat, au-dessus de sa case : les deux camps (emblème et effectif), les dés de chaque
                // assaut en roulette jusqu'au choc, l'armée qui perd tremble, celle qui n'a plus personne s'efface.
                const bool sea = combat.kind == "sea";
                // L'état réel : le plateau peut montrer un état retenu d'avant le combat (held_steps), sans combat.
                const auto& live_view = holding ? held_view : view;
                const iraklia::BattleInfo* live_battle = live_view && live_view->battle ? &*live_view->battle : nullptr;
                const bool over = !combat.result.empty() && combat.result_at >= 0.f;  // combat fini (résultat programmé)
                sf::Vector2f c{0.f, 0.f};
                if (sea && combat.where.is_array()) c = layout.to_screen({combat.where.at(0).get<int>(), combat.where.at(1).get<int>()});
                else if (const auto it = combat.where.is_number() ? board->islands.find(combat.where.get<int>()) : board->islands.end();
                         it != board->islands.end() && !it->second.tiles.empty()) {
                    for (const auto& t : it->second.tiles) c += layout.to_screen(t);
                    c /= static_cast<float>(it->second.tiles.size());
                }
                // assaut en cours ou dernier montré, et les effectifs d'avant le premier
                const CombatLine* cur = nullptr;
                for (const auto& l : combat.lines) if (l.cue < 0 && l.roll_at >= 0.f && l.roll_at <= anim_now) cur = &l;
                int a_count = combat.attackers0 > 0 ? combat.attackers0 : (live_battle ? live_battle->attackers : 0);
                int d_count = 0;
                if (!combat.lines.empty()) d_count = combat.lines.front().d_before;
                else if (sea && combat.where.is_array()) {
                    if (const auto f = view->fleets.find({combat.where.at(0).get<int>(), combat.where.at(1).get<int>()}); f != view->fleets.end()) d_count = f->second.second;
                } else if (combat.where.is_number())
                    if (const auto tr = view->troops.find(combat.where.get<int>()); tr != view->troops.end()) d_count = tr->second.second;
                if (!combat.lines.empty() && !cur) a_count = combat.lines.front().a_before;
                const bool rolling = cur && anim_now < cur->reveal;
                if (cur) { a_count = rolling ? cur->a_before : cur->a_left; d_count = rolling ? cur->d_before : cur->d_left; }
                // fondu de toute la scène à la fin, après le résultat
                float stage_alpha = std::clamp((anim_now - combat.appear_at) / iraklia::snd::kCombatAppear, 0.f, 1.f);  // fondu d'entrée
                if (over)
                    stage_alpha *= std::clamp(1.f - (anim_now - (combat.result_at + kCombatLinger - 0.6f)) / 0.6f, 0.f, 1.f);
                const float R = std::max(18.f, layout.size * 0.95f);
                const float gap = R * 2.1f;
                float top_y = c.y - layout.size * 1.4f - R * 1.6f;
                if (top_y < R * 1.5f) top_y = c.y + layout.size * 1.4f + R;  // trop haut : sous la case
                const sf::Vector2f a_pos{c.x - gap, top_y}, d_pos{c.x + gap, top_y};
                {   // tout le plateau s'assombrit, sauf le lieu du combat (en fondu avec la scène)
                    static sf::RenderTexture veil;
                    if (veil.getSize() != window.getSize()) (void)veil.resize(window.getSize());
                    veil.clear(sf::Color(8, 6, 14, static_cast<std::uint8_t>(175.f * stage_alpha)));
                    const sf::BlendMode erase(sf::BlendMode::Factor::Zero, sf::BlendMode::Factor::OneMinusSrcAlpha, sf::BlendMode::Equation::Add,
                                              sf::BlendMode::Factor::Zero, sf::BlendMode::Factor::OneMinusSrcAlpha, sf::BlendMode::Equation::Add);
                    const float hr = layout.size * 1.03f;
                    const auto hole = [&](iraklia::Hex h) {
                        sf::CircleShape hx(hr, 6);
                        hx.setOrigin({hr, hr});
                        hx.setPosition(layout.to_screen(h));
                        hx.setFillColor(sf::Color::White);
                        veil.draw(hx, erase);
                        // bord adouci : une couronne du bord de la case (voile ôté) vers l'extérieur (voile entier)
                        const sf::Vector2f c0 = layout.to_screen(h);
                        sf::VertexArray ring(sf::PrimitiveType::TriangleStrip, 14);
                        for (int k = 0; k <= 6; ++k) {
                            const float ang = (-90.f + 60.f * static_cast<float>(k % 6)) * 3.14159265f / 180.f;
                            const sf::Vector2f dir{std::cos(ang), std::sin(ang)};
                            ring[static_cast<std::size_t>(2 * k)] = {c0 + dir * hr, sf::Color(255, 255, 255, 255)};
                            ring[static_cast<std::size_t>(2 * k + 1)] = {c0 + dir * (hr * 1.55f), sf::Color(255, 255, 255, 0)};
                        }
                        veil.draw(ring, erase);
                    };
                    if (sea && combat.where.is_array()) hole({combat.where.at(0).get<int>(), combat.where.at(1).get<int>()});
                    else if (const auto it = combat.where.is_number() ? board->islands.find(combat.where.get<int>()) : board->islands.end();
                             it != board->islands.end())
                        for (const auto& t : it->second.tiles) hole(t);
                    veil.display();
                    window.draw(sf::Sprite(veil.getTexture()));
                }
                // un camp : emblème (fondu par une texture), tremblement s'il vient de perdre, effacé s'il est vide
                // dé : carré aux coins arrondis, origine au centre
                const auto rounded_die = [](float side) {
                    const float rad = side * 0.2f;
                    constexpr int kArc = 8;
                    sf::ConvexShape sh(4 * (kArc + 1));
                    const std::array<sf::Vector2f, 4> centers{sf::Vector2f{side - rad, rad}, {side - rad, side - rad}, {rad, side - rad}, {rad, rad}};
                    for (int q = 0; q < 4; ++q)
                        for (int k = 0; k <= kArc; ++k) {
                            const float a = (-90.f + 90.f * static_cast<float>(q) + 90.f * static_cast<float>(k) / kArc) * 3.14159265f / 180.f;
                            sh.setPoint(static_cast<std::size_t>(q * (kArc + 1) + k), centers[static_cast<std::size_t>(q)] + sf::Vector2f{std::cos(a), std::sin(a)} * rad);
                        }
                    sh.setOrigin({side / 2.f, side / 2.f});
                    return sh;
                };
                static sf::RenderTexture med;  // emblème d'un camp, pour le fondre (lissé comme la fenêtre)
                const auto side = [&](sf::Vector2f at, int player, int count, int before, bool retreated) {
                    float alpha = stage_alpha, dx = 0.f;
                    if (cur && !rolling) {
                        const float t = anim_now - cur->reveal;
                        if (before > count && t < 0.5f) dx = std::sin(t * 70.f) * R * 0.14f * (1.f - t / 0.5f);  // il vient de perdre
                        if (count <= 0) alpha *= std::clamp(1.f - (t - 0.35f) / 0.7f, 0.f, 1.f);                   // plus personne
                    }
                    if (retreated && combat.result_at >= 0.f && anim_now >= combat.result_at)
                        alpha *= std::clamp(1.f - (anim_now - combat.result_at) / 0.7f, 0.f, 1.f);
                    if (alpha <= 0.f) return;
                    auto px = static_cast<unsigned>(std::ceil(R * 3.f));
                    px += px % 2;  // centre sur un pixel entier : rien de rééchantillonné
                    if (med.getSize().x != px) smooth_render_texture(med, px);
                    med.clear(sf::Color::Transparent);
                    const sf::Vector2f mid{static_cast<float>(px / 2), static_cast<float>(px / 2)};
                    const sf::Font* numbers = digits ? digits : &font;  // la police des effectifs du plateau
                    if (sea) iraklia::draw_fleet(med, mid, R, player, std::max(count, 0), numbers);
                    else iraklia::draw_army(med, mid, R, player, std::max(count, 0), numbers);
                    med.display();
                    sf::Sprite sp(med.getTexture());
                    sp.setOrigin(mid);
                    sp.setPosition({std::round(at.x + dx), std::round(at.y)});
                    sp.setColor(sf::Color(255, 255, 255, static_cast<std::uint8_t>(255.f * alpha)));
                    window.draw(sp);
                    if (cur && !rolling && before > count) {  // « −1 » rouge qui monte
                        const float t = anim_now - cur->reveal;
                        if (t < 1.f) {
                            sf::Text lost(digits ? *digits : font, "-" + std::to_string(before - count), static_cast<unsigned>(R * 0.8f));
                            lost.setStyle(sf::Text::Bold);
                            lost.setFillColor(sf::Color(255, 80, 60, static_cast<std::uint8_t>(255.f * (1.f - t) * stage_alpha)));
                            lost.setOutlineColor(sf::Color(30, 10, 10, static_cast<std::uint8_t>(200.f * (1.f - t) * stage_alpha)));
                            lost.setOutlineThickness(2.f);
                            const auto lb = lost.getLocalBounds();
                            lost.setPosition({at.x + R * 0.9f - lb.position.x, at.y - R * 1.1f - 30.f * t - lb.position.y});
                            window.draw(lost);
                        }
                    }
                };
                const bool a_fled = combat.retreat_player != 0 && combat.retreat_player == combat.attacker;
                const bool d_fled = combat.retreat_player != 0 && combat.retreat_player == combat.defender;
                side(a_pos, combat.attacker, a_count, cur ? cur->a_before : a_count, a_fled);
                side(d_pos, combat.defender, d_count, cur ? cur->d_before : d_count, d_fled);
                {
                    sf::Text vs(font, "VS", static_cast<unsigned>(R * 0.7f));
                    vs.setFillColor(sf::Color(255, 120, 100, static_cast<std::uint8_t>(255.f * stage_alpha)));
                    vs.setOutlineColor(sf::Color(20, 10, 10, static_cast<std::uint8_t>(200.f * stage_alpha)));
                    vs.setOutlineThickness(2.f);
                    vs.setStyle(sf::Text::Bold);
                    const auto vb = vs.getLocalBounds();
                    vs.setPosition({c.x - vb.position.x - vb.size.x / 2.f, top_y - vb.position.y - vb.size.y / 2.f});
                    window.draw(vs);
                }
                // les dés : roulette (faces 0, 0, 1, 1, 2, 3) pendant leur son, puis la vraie valeur et le total
                if (!cur)  // avant le premier assaut : les dés, vides, apparaissent avec la scène
                    for (const auto& [at, player] : {std::pair{a_pos, combat.attacker}, std::pair{d_pos, combat.defender}}) {
                        const float s = R * 0.95f;
                        auto sq = rounded_die(s);
                        sq.setPosition({at.x, at.y + R * 1.55f});
                        sq.setFillColor(sf::Color(255, 255, 255, static_cast<std::uint8_t>(255.f * stage_alpha)));
                        const auto pc = iraklia::player_color(player);
                        sq.setOutlineColor(sf::Color(pc.r, pc.g, pc.b, static_cast<std::uint8_t>(255.f * stage_alpha)));
                        sq.setOutlineThickness(3.f);
                        window.draw(sq);
                    }
                if (cur) {
                    static constexpr std::array<int, 6> kFaces{0, 0, 1, 1, 2, 3};
                    const int a_total = cur->a_roll + cur->a_before, d_total = cur->d_roll + cur->d_before + cur->bonus;
                    const float s = R * 0.95f;
                    const auto die = [&](sf::Vector2f at, int player, int value, int salt, int total, int other) {
                        // Rouleau : les six faces défilent de haut en bas à vitesse constante, la première entre par
                        // le haut ; le départ est tiré au hasard (fixe pour cet assaut) et le rouleau s'arrête sur la
                        // vraie valeur au moment du choc.
                        const float roll_end = std::max(cur->roll_at + 0.3f, cur->reveal - 0.2f);
                        // vitesse constante : la durée fixe le nombre de faces parcourues, le départ s'en déduit
                        constexpr float kFacesPerSecond = 11.f;
                        const float dur = roll_end - cur->roll_at;
                        const auto last = static_cast<std::size_t>(std::max(6.f, std::round(kFacesPerSecond * dur) - 1.f));
                        std::vector<std::size_t> targets;  // faces qui portent la valeur (deux pour 0 et 1)
                        for (std::size_t f = 0; f < kFaces.size(); ++f) if (kFaces[f] == value) targets.push_back(f);
                        if (targets.empty()) targets.push_back(0);
                        const std::size_t target = targets[(static_cast<unsigned>(cur->roll_at * 997.f) + static_cast<unsigned>(salt)) % targets.size()];
                        const std::size_t start = (target + kFaces.size() * 8 - last % kFaces.size()) % kFaces.size();
                        const float travel = static_cast<float>(last + 1);  // en faces : la face `last` finit au centre
                        const float prog = std::clamp((anim_now - cur->roll_at) / std::max(dur, 0.01f), 0.f, 1.f) * travel;
                        const sf::Vector2f p{at.x, at.y + R * 1.55f};
                        auto sq = rounded_die(s);
                        sq.setPosition(p);
                        sq.setFillColor(sf::Color(255, 255, 255, static_cast<std::uint8_t>(255.f * stage_alpha)));
                        const auto pc = iraklia::player_color(player);
                        sq.setOutlineColor(sf::Color(pc.r, pc.g, pc.b, static_cast<std::uint8_t>(255.f * stage_alpha)));
                        sq.setOutlineThickness(3.f);
                        window.draw(sq);
                        static sf::RenderTexture reel;  // l'intérieur du dé : les chiffres coupés à ses bords
                        auto px = static_cast<unsigned>(std::ceil(s));
                        px += px % 2;
                        if (reel.getSize().x != px) smooth_render_texture(reel, px);
                        const float half_px = static_cast<float>(px / 2);
                        reel.clear(sf::Color::Transparent);
                        const unsigned glyph = static_cast<unsigned>(s * 0.7f);
                        for (int k = static_cast<int>(prog) - 2; k <= static_cast<int>(prog) + 1; ++k) {
                            if (k < 0 || k > static_cast<int>(last)) continue;
                            const float y = (prog - static_cast<float>(k) - 1.f) * s;  // 0 : au centre ; négatif : au-dessus
                            if (std::abs(y) >= s) continue;
                            sf::Text d(digits ? *digits : font, std::to_string(kFaces[(start + static_cast<std::size_t>(k)) % kFaces.size()]), glyph);
                            d.setFillColor(sf::Color(20, 20, 20));
                            const auto db = d.getLocalBounds();
                            d.setOrigin({std::round(db.position.x + db.size.x / 2.f), std::round(db.position.y + db.size.y / 2.f)});
                            d.setPosition({half_px, std::round(half_px + y)});
                            reel.draw(d);
                        }
                        reel.display();
                        sf::Sprite face_sp(reel.getTexture());
                        face_sp.setOrigin({half_px, half_px});
                        face_sp.setPosition({std::round(p.x), std::round(p.y)});
                        face_sp.setColor(sf::Color(255, 255, 255, static_cast<std::uint8_t>(255.f * stage_alpha)));
                        window.draw(face_sp);
                        if (!rolling) {  // total : or pour le vainqueur de l'assaut, rouge pour le perdant
                            const float t = std::clamp((anim_now - cur->reveal) / 0.25f, 0.f, 1.f);
                            const sf::Color col = total > other ? sf::Color(255, 215, 90) : total < other ? sf::Color(255, 110, 90) : sf::Color(235, 235, 235);
                            sf::Text tt(digits ? *digits : font, "= " + std::to_string(total), static_cast<unsigned>(R * 0.6f));
                            tt.setStyle(sf::Text::Bold);
                            tt.setFillColor(sf::Color(col.r, col.g, col.b, static_cast<std::uint8_t>(255.f * t * stage_alpha)));
                            tt.setOutlineColor(sf::Color(15, 10, 10, static_cast<std::uint8_t>(220.f * t * stage_alpha)));
                            tt.setOutlineThickness(2.f);
                            const auto tb = tt.getLocalBounds();
                            tt.setPosition({p.x - tb.position.x - tb.size.x / 2.f, p.y + s * 0.65f - tb.position.y});
                            window.draw(tt);
                        }
                    };
                    die(a_pos, combat.attacker, cur->a_roll, 0, a_total, d_total);
                    die(d_pos, combat.defender, cur->d_roll, 1, d_total, a_total);
                    if (cur->bonus > 0) {  // défense de l'île (forteresse…) : « +N » à côté du dé du défenseur
                        sf::Text bt(font, "+" + std::to_string(cur->bonus), static_cast<unsigned>(R * 0.5f));
                        bt.setStyle(sf::Text::Bold);
                        bt.setFillColor(sf::Color(150, 200, 255, static_cast<std::uint8_t>(255.f * stage_alpha)));
                        bt.setOutlineColor(sf::Color(10, 10, 20, static_cast<std::uint8_t>(200.f * stage_alpha)));
                        bt.setOutlineThickness(2.f);
                        const auto bb = bt.getLocalBounds();
                        bt.setPosition({d_pos.x + s * 0.65f - bb.position.x, d_pos.y + R * 1.55f - bb.position.y - bb.size.y / 2.f});
                        window.draw(bt);
                    }
                }
                // le résultat, sous la scène
                if (over && anim_now >= combat.result_at) {
                    sf::Text rt(font, sf::String::fromUtf8(combat.result.begin(), combat.result.end()), static_cast<unsigned>(std::max(14.f, R * 0.55f)));
                    rt.setFillColor(sf::Color(255, 230, 120, static_cast<std::uint8_t>(255.f * stage_alpha)));
                    rt.setOutlineColor(sf::Color(15, 10, 10, static_cast<std::uint8_t>(230.f * stage_alpha)));
                    rt.setOutlineThickness(2.f);
                    const auto rb = rt.getLocalBounds();
                    rt.setPosition({c.x - rb.position.x - rb.size.x / 2.f, top_y - R * 1.3f - rb.size.y - rb.position.y});
                    window.draw(rt);
                }
                if (live_battle && live_battle->deciding && *live_battle->deciding != seat && !combat.pending(anim_now)) {
                    // un autre décide : « hésite… » sous son armée
                    const sf::Vector2f his = *live_battle->deciding == combat.attacker ? a_pos : d_pos;
                    static const std::string kHesitates = "hésite…";
                    sf::Text wt(font, sf::String::fromUtf8(kHesitates.begin(), kHesitates.end()), static_cast<unsigned>(std::max(13.f, R * 0.5f)));
                    wt.setStyle(sf::Text::Italic);
                    const float pulse = 0.6f + 0.4f * std::sin(anim_now * 4.f);
                    wt.setFillColor(sf::Color(235, 225, 200, static_cast<std::uint8_t>(255.f * pulse * stage_alpha)));
                    wt.setOutlineColor(sf::Color(15, 10, 10, static_cast<std::uint8_t>(200.f * stage_alpha)));
                    wt.setOutlineThickness(2.f);
                    const auto wb = wt.getLocalBounds();
                    wt.setPosition({his.x - wb.position.x - wb.size.x / 2.f, his.y + R * (cur ? 3.f : 1.25f) - wb.position.y});
                    window.draw(wt);
                }
                // notre décision : « Fuir » et « Combattre » sous notre armée
                if (live_battle && live_battle->deciding == seat && !combat.pending(anim_now)) {
                    const sf::Vector2f mine = seat == combat.attacker ? a_pos : d_pos;
                    ImGui::SetNextWindowPos({mine.x, mine.y + R * (cur ? 3.f : 1.25f)}, ImGuiCond_Always, {0.5f, 0.f});
                    ImGui::Begin("##decision", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                                            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
                    ImGui::BeginDisabled(combat.options.empty());
                    if (ImGui::Button("Fuir")) retreat_pick = true;
                    ImGui::EndDisabled();
                    if (combat.options.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                        ImGui::SetTooltip("Aucune retraite possible.");
                    ImGui::SameLine();
                    if (ImGui::Button("Combattre")) send_action(act::stand(seat));
                    ImGui::End();
                }
            }
            if (fleet_origin) glow(*fleet_origin, sf::Color(255, 255, 255, 90), 0.62f);
            if (session.active) {  // chemin déjà parcouru : points et trait
                glow(session.origin, sf::Color(255, 255, 255, 120), 0.5f);
                for (const auto& st : session.steps) glow(st.to, sf::Color(120, 255, 140, 170), st.to == session.pos ? 0.5f : 0.3f);
                if (view && session.steps.size() < 3) {  // cases où l'on peut avancer
                    std::set<iraklia::Hex> enemies;
                    for (const auto& [pos, f] : view->fleets) if (f.first != seat) enemies.insert(pos);
                    const std::set<iraklia::Hex> blocked = fleet_walls(*view);
                    for (const auto& [cell, path] : iraklia::reachable_in(*board, session.pos, 1, enemies, blocked))
                        glow(cell, sf::Color(255, 230, 80, 140), 0.4f);
                }
            }
            // Aperçu : le chemin vers la case survolée.
            if (const auto hv = hovered ? fleet_reach.find(*hovered) : fleet_reach.end(); hv != fleet_reach.end())
                for (const auto& c : hv->second) glow(c, sf::Color(255, 255, 255, 230), 0.2f);
            if (view && troop_origin)
                if (const auto it = board->islands.find(*troop_origin); it != board->islands.end())
                    for (const auto& t : it->second.tiles) glow(t, sf::Color(255, 255, 255, 90), 0.62f);
            if (view && troop_origin)
                for (const int isl : troop_reach)
                    if (const auto it = board->islands.find(isl); it != board->islands.end())
                        for (const auto& t : it->second.tiles) glow(t, sf::Color(255, 230, 80, 150), 0.5f);
        }
        if (board && view && metro.active) {  // Métropole : tout est grisé sauf l'île choisie et les bâtiments retenus
            static sf::RenderTexture mask;
            if (mask.getSize() != window.getSize()) (void)mask.resize(window.getSize());
            mask.clear(sf::Color(8, 6, 14, 185));
            const sf::BlendMode erase(sf::BlendMode::Factor::Zero, sf::BlendMode::Factor::OneMinusSrcAlpha, sf::BlendMode::Equation::Add,
                                      sf::BlendMode::Factor::Zero, sf::BlendMode::Factor::OneMinusSrcAlpha, sf::BlendMode::Equation::Add);
            const float hr = layout.size * 1.03f;
            const auto hex_at = [&](iraklia::Hex h, sf::Color fill, sf::Color line, float w) {
                sf::CircleShape hx(hr, 6);
                hx.setOrigin({hr, hr});
                hx.setPosition(layout.to_screen(h));
                hx.setFillColor(fill);
                hx.setOutlineColor(line);
                hx.setOutlineThickness(w);
                return hx;
            };
            std::vector<iraklia::Hex> lit_islands, lit_buildings;
            const auto islands_of = [&](int id, std::vector<iraklia::Hex>& out) {
                if (const auto it = board->islands.find(id); it != board->islands.end()) out.insert(out.end(), it->second.tiles.begin(), it->second.tiles.end());
            };
            if (metro.target) islands_of(metro.target, lit_islands);
            else for (const int i2 : metro_islands()) islands_of(i2, lit_islands);
            if (!metro.philosopher) {
                auto cand = metro_candidates();
                for (const char* k : {"port", "fortress", "temple", "university"}) {
                    const auto& list = cand[k];
                    if (list.empty()) continue;
                    const auto [i2, sl] = list[static_cast<std::size_t>(std::clamp(metro.pick[k], 0, static_cast<int>(list.size()) - 1))];
                    if (const auto it = board->islands.find(i2); it != board->islands.end() && static_cast<std::size_t>(sl) < it->second.tiles.size())
                        lit_buildings.push_back(it->second.tiles[static_cast<std::size_t>(sl)]);
                }
            }
            for (const auto& h : lit_islands) mask.draw(hex_at(h, sf::Color::White, sf::Color::Transparent, 0.f), erase);
            for (const auto& h : lit_buildings) mask.draw(hex_at(h, sf::Color::White, sf::Color::Transparent, 0.f), erase);
            mask.display();
            window.draw(sf::Sprite(mask.getTexture()));
            for (const auto& h : lit_islands) window.draw(hex_at(h, sf::Color::Transparent, sf::Color(255, 220, 90, 230), 3.f));
            for (const auto& h : lit_buildings) window.draw(hex_at(h, sf::Color::Transparent, sf::Color(255, 255, 255, 255), 4.f));
        }
        if (view) {
            iraklia::draw_track(window, *view, seat, track_area(), digits, my_bid(), track_hover, plus10_god, creature_hover,
                                board ? std::optional<int>(iraklia::income(*board, *view, seat)) : std::nullopt, plus_tens,
                                shuffling && anim_now >= shuffle_at ? (anim_now - shuffle_at) / kShuffleSeconds : -1.f,
                                gold_shown(), [&] {
                                    const auto price_of = [](const std::string& g, int cell) {
                                        const auto pick = [&](const auto& prices) {
                                            return cell >= 0 && cell < static_cast<int>(prices.size()) ? prices[static_cast<std::size_t>(cell)] : 0;
                                        };
                                        return g == "poseidon" ? pick(iraklia::prices::kFleet) : g == "ares" ? pick(iraklia::prices::kTroop)
                                             : g == "zeus"     ? pick(iraklia::prices::kPriest) : g == "athena" ? pick(iraklia::prices::kPhilosopher) : 0;
                                    };
                                    // Recrues achetées du tour : une marque par case, posée dès que la vue la montre achetée ou que
                                    // sa première pièce part (les deux peuvent arriver dans un ordre ou l'autre quand un bot
                                    // enchaîne). Elle n'est libérée que quand le tour passe à un autre dieu : la vue retenue
                                    // d'avant l'achat ne la libère pas. Libérée : le gris s'en va, les pièces reviennent.
                                    const auto acting = view->acting_god();
                                    const int n_bought = view->turn_recruited;
                                    const auto open_mark = [&](const std::string& g, int cell) {
                                        return std::ranges::any_of(recruit_marks, [&](const RecruitMark& m) { return m.god == g && m.cell == cell && m.released_at < 0.f; });
                                    };
                                    const auto add_mark = [&](const std::string& g, int cell, float at) {
                                        if (open_mark(g, cell)) return;
                                        std::erase_if(recruit_marks, [&](const RecruitMark& m) { return m.god == g && m.cell == cell; });
                                        recruit_marks.push_back({g, cell, at});
                                    };
                                    std::vector<RecruitMark*> freed;
                                    for (auto& m : recruit_marks)
                                        if (m.released_at < 0.f && acting != std::optional<std::string>(m.god)) freed.push_back(&m);
                                    std::ranges::sort(freed, [](const RecruitMark* a, const RecruitMark* b) { return std::tie(a->god, a->cell) < std::tie(b->god, b->cell); });
                                    float next_coin = anim_now;
                                    for (auto* m : freed) {
                                        m->released_at = anim_now;
                                        m->coins_at = next_coin;
                                        next_coin += kCoinReturnGap * static_cast<float>(price_of(m->god, m->cell));
                                        for (auto& c : recap_coins)  // ses pièces parties ne la vident plus
                                            if (c.god == m->god && c.cell == m->cell && c.start <= anim_now) c.stale = true;
                                    }
                                    if (acting)
                                        for (int k = 0; k < n_bought; ++k) add_mark(*acting, k, anim_now);
                                    for (const auto& c : recap_coins)
                                        if (!c.stale && c.start <= anim_now && acting == std::optional<std::string>(c.god)) add_mark(c.god, c.cell, c.start);
                                    std::erase_if(recruit_marks, [&](const RecruitMark& m) {
                                        return m.released_at >= 0.f &&
                                               anim_now > std::max(m.released_at + kGreyFade,
                                                                   m.coins_at + kCoinReturnGap * static_cast<float>(price_of(m.god, m.cell)) + kCoinReturn);
                                    });
                                    std::vector<iraklia::RecapCoins> out;
                                    const auto entry = [&](const std::string& g, int cell) -> iraklia::RecapCoins& {
                                        auto it = std::ranges::find_if(out, [&](const iraklia::RecapCoins& r) { return r.god == g && r.cell == cell; });
                                        if (it != out.end()) return *it;
                                        out.push_back({g, cell});
                                        return out.back();
                                    };
                                    for (const auto& c : recap_coins) {  // pièces parties, ou en attente de partir, de chaque recrue en paiement
                                        if (c.stale) continue;
                                        auto& e = entry(c.god, c.cell);
                                        if (anim_now < c.start) ++e.pending;
                                        else ++e.hidden;
                                    }
                                    for (const auto& m : recruit_marks) {
                                        auto& e = entry(m.god, m.cell);
                                        if (m.released_at < 0.f) {
                                            e.grey = std::clamp((anim_now - m.bought_at) / kGreyFade, 0.f, 1.f);
                                            continue;
                                        }
                                        e.hidden = e.pending = 0;  // les pièces reviennent toutes
                                        e.grey = 1.f - std::clamp((anim_now - m.released_at) / kGreyFade, 0.f, 1.f);
                                        for (int i = 0; i < price_of(m.god, m.cell); ++i)
                                            e.appear.push_back((anim_now - m.coins_at - kCoinReturnGap * static_cast<float>(i)) / kCoinReturn);
                                    }
                                    return out;
                                }());
            if (shuffling && anim_now - shuffle_at > kShuffleSeconds) shuffling = false;
        }
        // Fin des enchères : pions des offrandes, puis leurs pièces qui s'envolent.
        for (const auto& f : fading_pawns) {
            const float fade = std::clamp(1.f - (anim_now - f.until) / 0.3f, 0.f, 1.f);
            sf::CircleShape pawn(13.f);
            pawn.setOrigin({13.f, 13.f});
            pawn.setPosition(f.at);
            auto c = iraklia::player_color(f.player);
            c.a = static_cast<std::uint8_t>(230.f * fade);
            pawn.setFillColor(c);
            pawn.setOutlineColor(sf::Color(255, 255, 255, static_cast<std::uint8_t>(230.f * fade)));
            pawn.setOutlineThickness(2.f);
            window.draw(pawn);
        }
        if (const sf::Texture* coin_tex = iraklia::art_texture("icon_coin")) {
            for (const auto& c : flying_coins) {
                const float u = (anim_now - c.start) / kCoinFlight;
                if (u < 0.f || u > 1.f) continue;
                const float rise = 1.f - (1.f - u) * (1.f - u);  // vite, puis de plus en plus lentement
                const float size = 26.f * (1.f + 0.45f * u);       // grossit un peu
                sf::Sprite sprite(*coin_tex);
                const auto ts = sf::Vector2f(coin_tex->getSize());
                sprite.setOrigin(ts / 2.f);
                sprite.setScale({size / ts.x, size / ts.y});
                sprite.setPosition({c.from.x, c.from.y - 70.f * rise});
                sprite.setColor(sf::Color(255, 255, 255, static_cast<std::uint8_t>(255.f * (1.f - u) * std::min(1.f, u * 8.f + 0.4f))));
                window.draw(sprite);
            }
            if (view && !incoming_coins.empty()) {  // gains : l'inverse, de plus en plus vite vers la pièce de la réserve
                const sf::Vector2f to = iraklia::reserve_coin_center(track_area());
                for (const auto& c : incoming_coins) {
                    const float u = (anim_now - c.start) / kCoinFall;
                    if (u < 0.f || u > 1.f) continue;
                    const float size = 26.f * (1.f + 0.45f * (1.f - u));  // arrive grande, rapetisse
                    sf::Sprite sprite(*coin_tex);
                    const auto ts = sf::Vector2f(coin_tex->getSize());
                    sprite.setOrigin(ts / 2.f);
                    sprite.setScale({size / ts.x, size / ts.y});
                    sprite.setPosition({to.x, to.y - 70.f * (1.f - u * u)});
                    sprite.setColor(sf::Color(255, 255, 255, static_cast<std::uint8_t>(255.f * std::min(1.f, u * 4.f))));
                    window.draw(sprite);
                }
            }
            for (const auto& c : recap_coins) {  // recrutement : la pièce quitte l'aide du dieu, monte et s'efface
                const float u = (anim_now - c.start) / kCoinVanish;
                if (u < 0.f || u > 1.f) continue;
                const float rise = 1.f - (1.f - u) * (1.f - u);
                const float size = c.size * (1.f + 0.4f * u);
                sf::Sprite sprite(*coin_tex);
                const auto ts = sf::Vector2f(coin_tex->getSize());
                sprite.setOrigin(ts / 2.f);
                sprite.setScale({size / ts.x, size / ts.y});
                sprite.setPosition({c.from.x, c.from.y - 45.f * rise});
                sprite.setColor(sf::Color(255, 255, 255, static_cast<std::uint8_t>(255.f * (1.f - u))));
                window.draw(sprite);
            }
            if (view && !lost_coins.empty()) {  // vol : la pièce monte en tremblant, pâlit et s'évapore
                const sf::Vector2f from = iraklia::reserve_coin_center(track_area());
                for (std::size_t i = 0; i < lost_coins.size(); ++i) {
                    const float u = (anim_now - lost_coins[i].start) / kCoinVanish;
                    if (u < 0.f || u > 1.f || lost_coins[i].kind == Loss::offering) continue;
                    if (lost_coins[i].kind == Loss::spent) {  // dépense : l'inverse d'un gain, elle monte vite et s'efface
                        const float rise = 1.f - (1.f - u) * (1.f - u);
                        const float size = 26.f * (1.f + 0.45f * u);
                        sf::Sprite sprite(*coin_tex);
                        const auto ts = sf::Vector2f(coin_tex->getSize());
                        sprite.setOrigin(ts / 2.f);
                        sprite.setScale({size / ts.x, size / ts.y});
                        sprite.setPosition({from.x, from.y - 70.f * rise});
                        sprite.setColor(sf::Color(255, 255, 255, static_cast<std::uint8_t>(255.f * (1.f - u))));
                        window.draw(sprite);
                        continue;
                    }
                    const float size = 26.f * (1.f + 0.6f * u);  // se dilate en se dissipant
                    const float sway = 7.f * std::sin(u * 9.f + static_cast<float>(i) * 1.7f) * u;
                    sf::Sprite sprite(*coin_tex);
                    const auto ts = sf::Vector2f(coin_tex->getSize());
                    sprite.setOrigin(ts / 2.f);
                    sprite.setScale({size / ts.x, size / ts.y});
                    sprite.setRotation(sf::degrees(25.f * u * (i % 2 ? 1.f : -1.f)));
                    sprite.setPosition({from.x + sway, from.y - 60.f * u});
                    const auto grey = static_cast<std::uint8_t>(255.f - 110.f * u);  // l'or ternit
                    sprite.setColor(sf::Color(grey, grey, grey, static_cast<std::uint8_t>(255.f * (1.f - u) * (1.f - u))));
                    window.draw(sprite);
                }
            }
        }
        // Unités en mouvement, par-dessus le plateau retenu (voir held_view).
        if (board)
            for (const auto& mv : movers) {
                const float u = std::clamp((anim_now - mv.start) / std::max(mv.duration, 0.01f), 0.f, 1.f);
                if (anim_now < mv.start && !(mv.waits_from >= 0.f && anim_now >= mv.waits_from)) continue;  // u = 0 : à son départ
                // arrivée sur la case d'un combat : l'emblème des deux camps la remplace (draw_game)
                if (u >= 1.f && !combat.kind.empty() && !combat.where.is_null() &&
                    !(!combat.result.empty() && combat.result_at >= 0.f && anim_now >= combat.result_at)) {
                    const bool here = mv.fleet ? (combat.where.is_array() && !mv.path.empty() &&
                                                  mv.path.back() == iraklia::Hex{combat.where.at(0).get<int>(), combat.where.at(1).get<int>()})
                                               : (combat.where.is_number() && mv.to_island == combat.where.get<int>());
                    if (here) continue;
                }
                sf::Vector2f at;
                if (mv.fleet) {
                    // tout le trajet d'un seul mouvement, adouci au départ et à l'arrivée seulement (pas aux jonctions
                    // entre pas enchaînés)
                    const float w = mv.ease_in && mv.ease_out ? u * u * (3.f - 2.f * u) : mv.ease_in ? u * u : mv.ease_out ? 1.f - (1.f - u) * (1.f - u) : u;
                    const float f = w * static_cast<float>(mv.path.size() - 1);
                    const std::size_t i = std::min(static_cast<std::size_t>(f), mv.path.size() - 2);
                    const float k = f - static_cast<float>(i);
                    const auto a = layout.to_screen(mv.path[i]), b = layout.to_screen(mv.path[i + 1]);
                    at = a + (b - a) * k;
                    iraklia::draw_fleet(window, at, layout.size, mv.player, mv.count, digits);
                } else {
                    const auto a = iraklia::army_spot(*board, layout, mv.from_island), b = iraklia::army_spot(*board, layout, mv.to_island);
                    const float e = u * u * (3.f - 2.f * u);
                    const float lift = std::min(60.f, 0.25f * std::hypot(b.x - a.x, b.y - a.y));
                    at = a + (b - a) * e + sf::Vector2f{0.f, -lift * 4.f * e * (1.f - e)};  // un arc, d'île en île
                    iraklia::draw_army(window, at, layout.size, mv.player, mv.count, digits);
                }
            }
        // Kraken : glissade (ou surgissement), puis tremblement et ondes s'il dévore des flottes.
        if (board)
            for (const auto& k : kraken_anims) {
                const float t = anim_now - k.start;
                if (t < 0.f) continue;
                const float glide = k.glide;
                const auto smooth = [](float x) { x = std::clamp(x, 0.f, 1.f); return x * x * (3.f - 2.f * x); };
                const auto to = layout.to_screen(k.to);
                sf::Vector2f at = to;
                float scale = 1.f, alpha = 1.f;
                if (!k.route.empty()) {  // plongée, remontée, puis le chemin case par case
                    const float surf = iraklia::snd::kKrakenSurface, step = iraklia::snd::kKrakenStep;
                    if (t < surf) {
                        const float e = smooth(t / surf);
                        if (k.from && *k.from != k.route.front())  // il s'enfonce à son ancienne case
                            iraklia::draw_kraken(window, layout, layout.to_screen(*k.from), digits, 1.f - 0.65f * e, 1.f - e);
                        at = layout.to_screen(k.route.front());
                        scale = 0.35f + 0.65f * e;
                        alpha = e;
                    } else {
                        const float p = (t - surf) / step;
                        const std::size_t last = k.route.size() - 1;
                        const std::size_t i = std::min(static_cast<std::size_t>(std::max(p, 0.f)), last);
                        const auto a = layout.to_screen(k.route[i]);
                        at = i < last ? a + (layout.to_screen(k.route[i + 1]) - a) * smooth(p - static_cast<float>(i)) : a;
                    }
                } else {
                    const float e = smooth(t / glide);
                    if (k.from) at = layout.to_screen(*k.from) + (to - layout.to_screen(*k.from)) * e;
                    scale = k.from ? 1.f : 0.35f + 0.65f * e;
                    alpha = k.from ? 1.f : e;
                }
                if (k.eats && t > glide) {  // la case tremble, des ondes s'échappent
                    const float v = (t - glide) / 0.9f;
                    if (v < 1.f) at += sf::Vector2f{std::sin(t * 70.f) * 4.f * (1.f - v), std::cos(t * 53.f) * 3.f * (1.f - v)};
                    for (int ring = 0; ring < 3; ++ring) {
                        const float w = std::clamp(v - 0.18f * static_cast<float>(ring), 0.f, 1.f);
                        if (w <= 0.f || w >= 1.f) continue;
                        const float rr = layout.size * (0.7f + 1.4f * w);
                        sf::CircleShape wave(rr, 48);
                        wave.setOrigin({rr, rr});
                        wave.setPosition(to);
                        wave.setFillColor(sf::Color::Transparent);
                        wave.setOutlineColor(sf::Color(200, 230, 255, static_cast<std::uint8_t>(200.f * (1.f - w))));
                        wave.setOutlineThickness(std::max(1.5f, layout.size * 0.06f));
                        window.draw(wave);
                    }
                }
                iraklia::draw_kraken(window, layout, at, digits, scale, alpha);
            }
        // Créature appelée : sa carte en grand au milieu du plateau (pour tous) ; la Chimère se déchire en deux sur
        // la créature qu'elle rejoue. Le plateau, figé en dessous, attend la fin (voir show_card).
        for (const auto& show : card_shows) {
            const float t = anim_now - show.start;
            const bool tear = show.creature == "chimera" && !show.under.empty();
            const float total = show.creature == "chimera" ? iraklia::snd::kChimeraShow : iraklia::snd::kCardShow;
            if (t < 0.f || t > total) continue;
            const sf::Vector2f ws(window.getSize());
            const float x0 = panel_w() + track_w(), h_area = ws.y - log_h() - kEndBar;
            const float ch = std::min(h_area * 0.62f, 440.f), cw = ch * 17.f / 20.f;
            const sf::Vector2f mid{x0 + (ws.x - x0) / 2.f, h_area / 2.f};
            const auto ease = [](float u) { u = std::clamp(u, 0.f, 1.f); return u * u * (3.f - 2.f * u); };
            const float in = ease(t / 0.25f), out = 1.f - ease((t - (total - 0.4f)) / 0.4f);
            // une carte : cadre doré, illustration ; `part` : 0 entière, -1 moitié gauche, +1 moitié droite (déchirée)
            const auto draw_card = [&](const std::string& id, sf::Vector2f c, float scale, float alpha, int part, float shift, float angle) {
                const auto a = static_cast<std::uint8_t>(255.f * std::clamp(alpha, 0.f, 1.f));
                sf::Transform tr;
                tr.translate(c + sf::Vector2f{shift, 0.f}).rotate(sf::degrees(angle)).scale({scale, scale});
                const float w = cw, h = ch, b = 6.f;
                // bord irrégulier de la déchirure (le même pour les deux moitiés), en fractions de la largeur
                constexpr std::array<float, 9> jag = {0.50f, 0.46f, 0.55f, 0.48f, 0.53f, 0.44f, 0.52f, 0.47f, 0.51f};
                const auto edge_x = [&](std::size_t i) { return -w / 2.f - b + (w + 2.f * b) * jag[i]; };
                const auto edge_y = [&](std::size_t i) { return -h / 2.f - b + (h + 2.f * b) * static_cast<float>(i) / (jag.size() - 1); };
                // Dessinée dans la couche du dessus d'ImGui : la carte passe devant les toasts et les fenêtres.
                const auto quad_strip = [&](sf::Color col, const sf::Texture* tex, float inset) {
                    ImDrawList* dl = ImGui::GetForegroundDrawList();
                    const float l = -w / 2.f - inset, r = w / 2.f + inset, top = -h / 2.f - inset, bot = h / 2.f + inset;
                    const ImVec2 white = ImGui::GetFontTexUvWhitePixel();
                    const auto uv = [&](float x, float y) {
                        return tex ? ImVec2{(x - l) / (r - l), (y - top) / (bot - top)} : white;
                    };
                    const ImU32 c32 = IM_COL32(col.r, col.g, col.b, col.a);
                    std::vector<std::pair<ImVec2, ImVec2>> verts;
                    for (std::size_t i = 0; i + 1 < jag.size(); ++i) {
                        const float ya = std::clamp(edge_y(i), top, bot), yb = std::clamp(edge_y(i + 1), top, bot);
                        const float xa = part == 0 ? r : std::clamp(edge_x(i), l, r), xb = part == 0 ? r : std::clamp(edge_x(i + 1), l, r);
                        const float la = part > 0 ? xa : l, lb = part > 0 ? xb : l;
                        const float ra = part > 0 ? r : xa, rb = part > 0 ? r : xb;
                        for (const auto& [x, y] : std::array<std::pair<float, float>, 6>{{{la, ya}, {ra, ya}, {lb, yb}, {ra, ya}, {rb, yb}, {lb, yb}}}) {
                            const sf::Vector2f p = tr.transformPoint({x, y});
                            verts.push_back({ImVec2{p.x, p.y}, uv(x, y)});
                        }
                    }
                    if (tex) {  // même identifiant de texture qu'ImGui-SFML : le numéro OpenGL
                        ImTextureID id{};
                        const unsigned handle = tex->getNativeHandle();
                        std::memcpy(&id, &handle, sizeof(handle));
                        dl->PushTextureID(id);
                    }
                    dl->PrimReserve(static_cast<int>(verts.size()), static_cast<int>(verts.size()));
                    for (const auto& [p, t] : verts) dl->PrimVtx(p, t, c32);
                    if (tex) dl->PopTextureID();
                };
                quad_strip(sf::Color(212, 175, 90, a), nullptr, b);         // cadre doré
                quad_strip(sf::Color(26, 20, 18, a), nullptr, b - 2.f);     // filet sombre
                quad_strip(sf::Color(255, 255, 255, a), iraklia::art_texture(id), 0.f);
            };
            const float scale = 0.7f + 0.3f * in;
            if (!tear) {
                draw_card(show.creature, mid, scale, in * out, 0, 0.f, 0.f);
            } else {
                const float u = ease((t - iraklia::snd::kChimeraTear) / 0.6f);  // déchirure
                draw_card(show.under, mid, 1.f, std::min(1.f, (t - iraklia::snd::kChimeraTear + 0.15f) / 0.3f) * out, 0, 0.f, 0.f);
                if (u < 1.f) {
                    draw_card("chimera", mid, scale, (1.f - u) * in, -1, -u * cw * 0.6f, -u * 9.f);
                    draw_card("chimera", mid, scale, (1.f - u) * in, +1, u * cw * 0.6f, u * 9.f);
                }
            }
            // nom de la créature sous la carte
            const std::string name = iraklia::creature_name(tear && t > iraklia::snd::kChimeraTear ? show.under : show.creature);
            // police nette à sa taille (28 px, celle des titres des bandeaux), sur un fond sombre arrondi
            if (ImFont* f = g_big_font ? g_big_font : ImGui::GetFont()) {
                const float size = f->FontSize;
                const ImVec2 ts = f->CalcTextSizeA(size, FLT_MAX, 0.f, name.c_str());
                const auto alpha = static_cast<int>(255.f * in * out);
                const ImVec2 at{std::round(mid.x - ts.x / 2.f), std::round(mid.y + ch / 2.f + 16.f)};
                ImDrawList* dl = ImGui::GetForegroundDrawList();
                dl->AddRectFilled({at.x - 14.f, at.y - 5.f}, {at.x + ts.x + 14.f, at.y + ts.y + 5.f}, IM_COL32(18, 13, 11, alpha * 200 / 255), 8.f);
                dl->AddText(f, size, at, IM_COL32(245, 230, 190, alpha), name.c_str());
            }
        }
        if (holding) std::swap(view, held_view);  // le reste (boutons, fenêtres) suit l'état réel
        // --- Bouton « Fin de tour » : bandeau sous le plateau, avec confirmation ------------------------
        const bool can_end_turn = view && view->phase == "actions" && view->actor() == seat && !view->pending_metropolis && !view->pending_clear_track && !(view->battle && view->battle->deciding);
        auto first_apollo = [&] { return view && view->places_cornucopia(seat); };  // sans île : pas de corne à poser
        auto mine = [&](int isl) { return view && isl > 0 && view->island_owner.contains(isl) && view->island_owner.at(isl) == seat; };
        auto apollo_choice = [&] { return mine(apollo_island) ? apollo_island : mine(sel_island) ? sel_island : 0; };  // île choisie, sinon sélection (à soi)
        auto ask_end_turn = [&] {
            if (first_apollo() && apollo_choice() <= 0) say("Sélectionnez d'abord une de vos îles (corne d'abondance d'Apollon), puis terminez le tour.");
            else open_confirm_end = true;
        };
        // --- Boutons du tour, empilés en bas à droite, tous de la même taille : recruter un prêtre ou un
        //     philosophe de plus, annuler le dernier coup, tout annuler (« Recommencer le tour », ou « Revenir
        //     après … » quand un coup irréversible a fermé l'annulation), et « Fin de tour ». ----------------
        if (can_end_turn && view) {
            const float bottom = static_cast<float>(window.getSize().y) - log_h() - 8.f;
            ImGui::SetNextWindowPos({static_cast<float>(window.getSize().x) - 12.f, bottom}, ImGuiCond_Always, {1.f, 1.f});
            ImGui::PushStyleColor(ImGuiCol_WindowBg, {0.f, 0.f, 0.f, 0.f});
            ImGui::PushStyleColor(ImGuiCol_Border, {0.f, 0.f, 0.f, 0.f});
            ImGui::Begin("##boutons_du_tour", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize |
                                                           ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground);
            const ImVec2 button{kTurnButtonW, kTurnButtonH};
            // Recruter un prêtre / un philosophe de plus (Zeus, Athéna), avec son icône.
            const std::string g = view->acting_god().value_or("");
            if (!metro.active && (g == "zeus" || g == "athena")) {
                const auto cost = g == "zeus" ? iraklia::prices::recruit_cost(iraklia::prices::kPriest, view->turn_recruited, 1)
                                              : iraklia::prices::recruit_cost(iraklia::prices::kPhilosopher, view->turn_recruited, 1);
                const auto me = view->player(seat);
                if (cost && *cost > 0 && (g != "zeus" || priests_left() > 0)) {
                    // Le libellé le plus complet qui tient à droite de l'icône (« Recruter un philosophe (4 PO) » débordait).
                    const std::string price = " (" + std::to_string(*cost) + " PO)";
                    const float room = kTurnButtonW - (kTurnButtonH - 8.f) - 12.f - 8.f;  // icône, marges
                    std::string label;
                    for (const char* text : g == "zeus" ? std::initializer_list<const char*>{"Recruter un prêtre", "Un prêtre", "Prêtre"}
                                                        : std::initializer_list<const char*>{"Recruter un philosophe", "Un philosophe", "Philosophe"}) {
                        label = text + price;
                        if (ImGui::CalcTextSize(label.c_str()).x <= room) break;
                    }
                    const ImVec2 at = ImGui::GetCursorPos();
                    ImGui::BeginDisabled(!(me && me->gold && *cost <= *me->gold));
                    if (ImGui::Button("##buy_mind", button)) recruit_mind(g);
                    ImGui::EndDisabled();
                    const ImVec2 after = ImGui::GetCursorPos();
                    const float icon = kTurnButtonH - 8.f;
                    ImGui::SetCursorPos({at.x + 6.f, at.y + 4.f});
                    if (const auto* tex = iraklia::art_texture(g == "zeus" ? "icon_priest" : "icon_philosopher"))
                        ImGui::Image(*tex, sf::Vector2f(icon, icon));
                    const float text_w = ImGui::CalcTextSize(label.c_str()).x;  // centré dans la place laissée par l'icône
                    ImGui::SetCursorPos({at.x + icon + 12.f + std::max(0.f, (room - text_w) / 2.f), at.y + (kTurnButtonH - ImGui::GetTextLineHeight()) / 2.f});
                    ImGui::TextUnformatted(label.c_str());
                    ImGui::SetCursorPos(after);
                }
            }
            // Annulation du tour. Grisée quand il n'y a rien à annuler (début du dieu, ou juste après un coup
            // irréversible : dés, Griffon, carte retournée par Zeus).
            const std::string after = view->undo_after;
            const std::string back_label = after == "griffin" ? "Revenir après le Griffon"
                                         : after == "dice" ? "Revenir après les dés"
                                         : after == "draw" ? "Revenir après la pioche"
                                         : after == "decision" ? "Revenir après la décision"
                                         : after == "resume" ? "Revenir après la reprise"
                                                             : "Recommencer le tour";
            ImGui::BeginDisabled(!can_undo());
            if (ImGui::Button("Annuler", button)) request_undo(false);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip(view->undo > 0 ? "Annuler votre dernier coup (Ctrl+Z)."
                                                 : "Rien à annuler : début du tour, ou coup irréversible\n(dés, Griffon, carte retournée par Zeus).");
            if (ImGui::Button((back_label + "##revenir").c_str(), button)) request_undo(true);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && view->undo > 0)
                ImGui::SetTooltip(after.empty() ? "Annuler tous vos coups depuis le début du tour."
                                                : "Annuler tous vos coups depuis le dernier coup irréversible.");
            ImGui::EndDisabled();
            // Corne d'abondance du premier Apollon : l'île choisie, juste au-dessus de « Fin de tour ».
            if (first_apollo()) {
                const int isl = apollo_choice();
                if (isl > 0) ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, "Corne d'abondance : île %d", isl);
                else ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, "Sélectionnez votre île (corne d'abondance)");
            }
            ImGui::PushStyleColor(ImGuiCol_Button, {0.15f, 0.55f, 0.2f, 1.f});
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, {0.2f, 0.7f, 0.28f, 1.f});
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, {0.1f, 0.4f, 0.15f, 1.f});
            if (ImGui::Button("Fin de tour", button)) ask_end_turn();
            ImGui::PopStyleColor(3);
            ImGui::End();
            ImGui::PopStyleColor(2);
        }
        if (open_end_from_menu) { ask_end_turn(); open_end_from_menu = false; }

        // --- Message du mauvais clic (« À vous », annonces et refus : toasts, plus bas) --------------------
        {
            if (bad_click.t < kBadClickSeconds && board) {  // message du mauvais clic, au-dessus de la case
                const sf::Vector2f p = layout.to_screen(bad_click.where);
                ImGui::SetNextWindowPos({p.x, p.y - layout.size * 0.9f}, ImGuiCond_Always, {0.5f, 1.f});
                ImGui::SetNextWindowBgAlpha(0.9f * (1.f - bad_click.t / kBadClickSeconds));
                ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.9f, 0.2f, 0.15f, 1.f));
                ImGui::Begin("##mauvais_clic", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                                          ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings |
                                                          ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
                ImGui::TextColored({1.f, 0.6f, 0.55f, 1.f - bad_click.t / kBadClickSeconds}, "%s", bad_click.text.c_str());
                ImGui::End();
                ImGui::PopStyleColor();
            }
        }
        // --- Fin de partie : bandeau de victoire (dessiné par SFML avant le rendu ImGui) + bouton de fermeture ----
        static bool victory_dismissed = false;
        if (ui_shot_phase == "victory" && view) { view->phase = "finished"; view->winners = {seat}; }  // démo pour les captures
        if (view && view->phase != "finished") victory_dismissed = false;
        const bool victory_open = view && view->phase == "finished" && !victory_dismissed;
        if (victory_open) {
            const auto sz = sf::Vector2f(window.getSize());
            ImGui::SetNextWindowPos({sz.x / 2.f, sz.y / 2.f + 148.f}, ImGuiCond_Always, {0.5f, 1.f});
            ImGui::Begin("##victoire_ok", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_AlwaysAutoResize |
                                                    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.36f, 0.29f, 0.17f, 1.f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.50f, 0.40f, 0.22f, 1.f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.62f, 0.50f, 0.28f, 1.f));
            if (ImGui::Button("Fermer", {160.f, 30.f})) victory_dismissed = true;
            ImGui::PopStyleColor(3);
            ImGui::End();
        }
        if (view && view->phase == "actions" && board) {
            const int target = view->players.size() == 2 ? 3 : 2;
            std::map<int, int> metros;
            for (const auto& [isl2, slots] : view->buildings) {
                const auto o = view->island_owner.find(isl2);
                if (o == view->island_owner.end()) continue;
                for (const auto& b : slots) if (b && *b == "metropolis") ++metros[o->second];
            }
            for (const auto& [pl, n] : metros)
                if (n >= target) {
                    ImGui::SetNextWindowPos({static_cast<float>(window.getSize().x) / 2.f + 150.f, 8.f}, ImGuiCond_Always, {0.5f, 0.f});
                    ImGui::Begin(("##annonce" + std::to_string(pl)).c_str(), nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoInputs);
                    ImGui::TextColored(imcolor(pl), "%s %d Métropoles : victoire à la fin du cycle (le plus de PO départage)", pl == seat ? "Vous avez" : (Pseudo(pl) + " a").c_str(), n);
                    ImGui::End();
                }
        }

        // --- Toasts : glissent depuis la droite, s'empilent, s'effacent (survol : en pause ; clic : fermer) ---
        static bool toast_demo_done = false;
        if (ui_shot_arg && view && board && ui_shot_phase == "kraken") {  // capture : le Kraken arrive sur une flotte, instant figé
            if (kraken_anims.empty() && !view->fleets.empty()) {
                const auto target = view->fleets.begin()->first;
                std::optional<iraklia::Hex> from;
                for (const auto& t : board->tiles)
                    if (!t.land && t.pos != target && std::abs(t.pos.x - target.x) + std::abs(t.pos.y - target.y) <= 2) { from = t.pos; break; }
                kraken_anims.push_back({from, target, true, 0.f, 1e9f});
            }
            if (!kraken_anims.empty()) kraken_anims.back().start = anim_now - iraklia::snd::kKrakenGlide - 0.3f;
        }
        if (ui_shot_arg && view && ui_shot_phase == "menu") pause_open = true;          // capture : menu Échap
        if (ui_shot_arg && view && ui_shot_phase == "reglages") settings_open = true;   // capture : réglages
        if (ui_shot_arg && (ui_shot_phase == "card" || ui_shot_phase == "chimera") && view && !toast_demo_done) {  // capture : carte appelée
            toast_demo_done = true;
            card_shows.push_back(ui_shot_phase == "card" ? CardShow{"harpy", "", anim_now} : CardShow{"chimera", "pegasus", anim_now});
        }
        if (ui_shot_arg && (ui_shot_phase == "card" || ui_shot_phase == "chimera") && !card_shows.empty())  // instant figé
            card_shows.back().start = anim_now - (ui_shot_phase == "card" ? 0.9f : iraklia::snd::kChimeraTear + 0.22f);
        if (ui_shot_arg && ui_shot_phase == "quotes" && view && !toast_demo_done) {  // capture : deux toasts de citation
            toast_demo_done = true;
            toasts = {}; last_toast_id = 0;
            toasts.set_persistent(false);  // un toast persistant plafonne son âge : la capture l'attendrait sans fin
            std::mt19937 demo_rng(3);  // toujours les mêmes citations
            if (const auto* q = quotes.draw("priest", demo_rng)) toasts.push(iraklia::Toast::Kind::info, iraklia::quote_toast("priest", 1, *q), 600.f);
            if (const auto* q = quotes.draw("philosopher", demo_rng)) toasts.push(iraklia::Toast::Kind::info, iraklia::quote_toast("philosopher", 1, *q), 600.f);
        }
        if (ui_shot_arg && (ui_shot_phase == "toasts" || ui_shot_phase == "history") && view && board && !toast_demo_done) {  // démo pour les captures (une fois)
            toast_demo_done = true;
            if (ui_shot_phase == "history") show_history = true;  // et la fenêtre d'historique ouverte
            toasts = {}; last_toast_id = 0;
            toasts.set_persistent(prefs.persistent_toasts);
            toasts.push(iraklia::Toast::Kind::announce, "Le joueur 2 appelle le Griffon et vole 3 PO au joueur 1.");
            toasts.push(iraklia::Toast::Kind::error, "action refusée : l'effet de cette créature est possible : il est obligatoire");
            toasts.push(iraklia::Toast::Kind::turn, "À vous de parier : cliquez une case de la piste d'un dieu, ou Apollon.");
            toasts.push(iraklia::Toast::Kind::info, "Connecté au serveur.");
            if (board && !board->islands.empty()) {  // récit d'une Chimère, illustré (survol simulé ci-dessous)
                const int isl = board->islands.begin()->first;
                auto& t = toasts.push(iraklia::Toast::Kind::announce, "Le joueur 2 achète Chimère (2 PO) et copie Géant.\nGéant : bâtiment détruit sur l'île " + std::to_string(isl) +
                                                                       "\nLa défausse est remélangée dans la pioche (14 cartes).", 10.f);
                t.creature = "giant";
                t.islands = {isl};
            }
        }
        for (auto& t : toasts.items()) if (!t.logged && t.cycle == 0 && view) t.cycle = view->cycle;  // daté pour l'historique
        toasts.update(frame_dt.asSeconds());
        std::optional<iraklia::Toast> next_spotlight;
        // Historique : un vrai bouton en haut à droite, aux couleurs du panneau de victoire (raccourci H).
        if (view) {
            ImGui::SetNextWindowPos({static_cast<float>(window.getSize().x) - 16.f, 10.f}, ImGuiCond_Always, {1.f, 0.f});
            ImGui::PushStyleColor(ImGuiCol_WindowBg, {0.f, 0.f, 0.f, 0.f});
            ImGui::PushStyleColor(ImGuiCol_Border, {0.f, 0.f, 0.f, 0.f});
            ImGui::Begin("##histbtn", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                                    ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove |
                                                    ImGuiWindowFlags_NoBackground);
            ImGui::PushStyleColor(ImGuiCol_Button, show_history ? ImVec4(0.50f, 0.40f, 0.22f, 1.f) : ImVec4(0.36f, 0.29f, 0.17f, 1.f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.50f, 0.40f, 0.22f, 1.f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.62f, 0.50f, 0.28f, 1.f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.38f, 0.9f));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
            if (ImGui::Button("Historique", {kTurnButtonW, kTurnButtonH})) show_history = !show_history;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Annonces de la partie, par cycle (H).");
            ImGui::PopStyleVar();
            ImGui::PopStyleColor(4);
            ImGui::End();
            ImGui::PopStyleColor(2);
        }
        if (show_history) {
            const float W = static_cast<float>(window.getSize().x);
            // à gauche de la colonne des toasts (340 px au bord droit), pour ne pas passer dessous
            ImGui::SetNextWindowPos({std::max(8.f, W - 16.f - 340.f - 12.f - 380.f), 50.f}, ImGuiCond_Appearing);
            ImGui::SetNextWindowSize({380.f, 480.f}, ImGuiCond_Appearing);
            static int history_latest_seen = -1;  // dernier cycle vu : à chaque nouveau cycle, lui seul est ouvert
            if (ImGui::Begin("Historique des annonces (H)", &show_history, ImGuiWindowFlags_NoSavedSettings)) {
                bool persistent = toasts.persistent();
                if (ImGui::Checkbox("Annonces persistantes (clic droit pour fermer)", &persistent)) {
                    toasts.set_persistent(persistent);
                    prefs.persistent_toasts = persistent;
                    save_prefs(prefs);
                }
                ImGui::Separator();
                const auto& h = toasts.history();
                if (h.empty()) ImGui::TextDisabled("Rien pour l'instant.");
                // Cycles présents, du plus récent au plus ancien (0 : avant la partie).
                std::vector<int> cycles;
                for (const auto& t : h)
                    if (std::ranges::find(cycles, t.cycle) == cycles.end()) cycles.push_back(t.cycle);
                std::ranges::sort(cycles, std::greater<>());
                const int latest = cycles.empty() ? -1 : cycles.front();
                const bool reset_open = latest != history_latest_seen || ImGui::IsWindowAppearing();
                history_latest_seen = latest;
                for (const int cycle : cycles) {
                    if (reset_open) ImGui::SetNextItemOpen(cycle == latest, ImGuiCond_Always);
                    const std::string header = (cycle > 0 ? "Cycle " + std::to_string(cycle) : std::string("Avant la partie")) +
                                               "##cycle" + std::to_string(cycle);
                    if (!ImGui::CollapsingHeader(header.c_str())) continue;
                    for (std::size_t k = h.size(); k-- > 0;) {
                        const auto& t = h[k];
                        if (t.cycle != cycle) continue;
                        using K = iraklia::Toast::Kind;
                        const ImVec4 c = t.kind == K::error ? ImVec4(1.f, 0.42f, 0.38f, 1.f) : t.kind == K::announce ? ImVec4(1.f, 0.82f, 0.35f, 1.f)
                                       : t.kind == K::turn ? ImVec4(0.45f, 0.95f, 0.5f, 1.f) : ImVec4(0.6f, 0.75f, 0.95f, 1.f);
                        ImGui::PushID(static_cast<int>(k));
                        ImGui::BeginGroup();
                        if (t.undone) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.45f);  // coup annulé : grisé
                        ImGui::TextColored(c, "%s", t.kind == K::error ? "Refusé" : t.kind == K::announce ? "Annonce" : t.kind == K::turn ? "À vous" : "Info");
                        if (t.undone) { ImGui::SameLine(); ImGui::TextDisabled("(annulé)"); }
                        ImGui::PushTextWrapPos(0.f);
                        ImGui::TextUnformatted(t.text.c_str());
                        ImGui::PopTextWrapPos();
                        if (t.undone) ImGui::PopStyleVar();
                        ImGui::EndGroup();
                        if (ImGui::IsItemHovered() && (!t.islands.empty() || !t.cells.empty() || !t.creature.empty())) {
                            next_spotlight = t;
                            const ImVec2 wp = ImGui::GetWindowPos();
                            next_spotlight->screen_x = wp.x;
                            next_spotlight->screen_y = ImGui::GetItemRectMin().y;
                        }
                        ImGui::Separator();
                        ImGui::PopID();
                    }
                }
            }
            ImGui::End();
        }
        {
            constexpr float kToastW = 340.f;
            const float right = static_cast<float>(window.getSize().x) - 16.f;
            for (auto& t : toasts.items()) {
                using K = iraklia::Toast::Kind;
                const float a = iraklia::Toasts::alpha(t);
                const ImVec4 accent = t.kind == K::error      ? ImVec4(1.f, 0.42f, 0.38f, 1.f)
                                      : t.kind == K::announce ? ImVec4(1.f, 0.82f, 0.35f, 1.f)
                                      : t.kind == K::turn     ? ImVec4(0.45f, 0.95f, 0.5f, 1.f)
                                                              : ImVec4(0.6f, 0.75f, 0.95f, 1.f);
                ImGui::SetNextWindowPos({right + iraklia::Toasts::slide(t) * (kToastW + 40.f), 60.f + t.y}, ImGuiCond_Always, {1.f, 0.f});  // sous le bouton Historique
                ImGui::SetNextWindowSizeConstraints({kToastW, 0.f}, {kToastW, 400.f});
                ImGui::SetNextWindowBgAlpha(0.93f);
                ImGui::PushStyleVar(ImGuiStyleVar_Alpha, a);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.f, 10.f});
                ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(accent.x, accent.y, accent.z, 0.7f));
                ImGui::Begin(("##toast" + std::to_string(t.id)).c_str(), nullptr,
                             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove);
                const char* title = t.kind == K::error ? "Refusé" : t.kind == K::announce ? "Annonce" : t.kind == K::turn ? "À vous" : nullptr;
                if (title) ImGui::TextColored(accent, "%s", title);
                if (t.count > 1) { if (title) ImGui::SameLine(); ImGui::TextDisabled("(x%d)", t.count); }
                if (t.undone) { if (title || t.count > 1) ImGui::SameLine(); ImGui::TextDisabled("(annulé)"); }
                ImGui::PushTextWrapPos(kToastW - 16.f);
                if (t.undone) ImGui::TextDisabled("%s", t.text.c_str());  // coup annulé : grisé
                else ImGui::TextUnformatted(t.text.c_str());
                ImGui::PopTextWrapPos();
                const ImVec2 p0 = ImGui::GetWindowPos(), sz = ImGui::GetWindowSize();
                auto* dl = ImGui::GetWindowDrawList();
                const ImU32 bar = ImGui::GetColorU32(accent);
                // Liseré de couleur à gauche et temps restant en bas : traits fins et arrondis, à l'intérieur des coins
                // arrondis de la fenêtre (ils n'en dépassent pas).
                const float inset = std::max(ImGui::GetStyle().WindowRounding, 4.f);
                dl->AddRectFilled({p0.x + 6.f, p0.y + inset}, {p0.x + 8.5f, p0.y + sz.y - inset}, bar, 1.25f);
                if (!toasts.persistent())  // temps restant (un toast persistant n'en a pas, même en sortant)
                    dl->AddRectFilled({p0.x + inset, p0.y + sz.y - 4.5f},
                                      {p0.x + inset + (sz.x - 2.f * inset) * iraklia::Toasts::remaining(t), p0.y + sz.y - 2.5f},
                                      ImGui::GetColorU32(ImVec4(accent.x, accent.y, accent.z, 0.55f)), 1.f);
                t.hovered = ImGui::IsWindowHovered();
                if (t.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) { toasts.dismiss(t.id); audio.play("toast_close"); }  // clic droit : fermer
                t.height = sz.y;
                t.screen_x = p0.x; t.screen_y = p0.y;
                if (t.hovered) next_spotlight = t;
                ImGui::End();
                ImGui::PopStyleColor();
                ImGui::PopStyleVar(2);
            }
        }
        spotlight = next_spotlight;
        if (ui_shot_arg && ui_shot_phase == "toasts" && !toasts.items().empty() && !toasts.items().back().islands.empty())
            spotlight = toasts.items().back();  // capture : comme si la souris survolait le récit
        if (open_figurine_confirm) { ImGui::OpenPopup("Figurines annulées ?"); open_figurine_confirm = false; }
        if (ImGui::BeginPopupModal("Figurines annulées ?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            if (!figurine_confirm) ImGui::CloseCurrentPopup();
            else {
                ImGui::TextUnformatted("Il y a déjà une figurine sur cette île.");
                ImGui::TextUnformatted(figurine_confirm_text.c_str());
                if (ImGui::Button("Poser quand même", {160.f, 0.f})) {
                    send_action(*figurine_confirm);
                    figurine_confirm.reset();
                    pending = {};
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Annuler", {100.f, 0.f})) { figurine_confirm.reset(); ImGui::CloseCurrentPopup(); }
            }
            ImGui::EndPopup();
        }
        if (open_last_island) { ImGui::OpenPopup("Prendre sa dernière île ?"); open_last_island = false; }
        if (ImGui::BeginPopupModal("Prendre sa dernière île ?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            if (!last_island_attack) ImGui::CloseCurrentPopup();
            else {
                const int island = last_island_target(*last_island_attack);
                ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, "L'île %d est la dernière de son propriétaire : la prendre l'élimine.", island);
                ImGui::Spacing();
                ImGui::TextUnformatted("La partie se terminera à la fin de ce cycle quoi qu'il arrive,\n"
                                       "mais pas forcément en votre faveur : un autre joueur peut encore\n"
                                       "vous prendre une Métropole et gagner à votre place.");
                ImGui::Spacing();
                ImGui::TextUnformatted("Certaines actions pourront vous être imposées (acheter les créatures\n"
                                       "restantes de la piste). Jusqu'à la fin de votre tour, vous ne pourrez\n"
                                       "plus engager de combat, contre une flotte ou une île : si vous comptiez\n"
                                       "attaquer des navires, faites-le avant de prendre cette île.");
                ImGui::Spacing();
                ImGui::TextUnformatted("Êtes-vous sûr de vouloir prendre cette île ?");
                if (ImGui::Button("Prendre l'île", {160.f, 0.f})) {
                    send_now(*last_island_attack);
                    last_island_attack.reset();
                    pending = {};
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Annuler", {100.f, 0.f})) {
                    last_island_attack.reset();
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndPopup();
        }
        if (open_confirm_end) { ImGui::OpenPopup("Terminer le tour ?"); open_confirm_end = false; }
        if (ImGui::BeginPopupModal("Terminer le tour ?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            if (!can_end_turn) ImGui::CloseCurrentPopup();
            else {
                ImGui::TextUnformatted("Vous ne pourrez plus rien faire avec ce dieu ce cycle.");
                if (first_apollo()) ImGui::Text("Corne d'abondance sur l'île %d.", apollo_choice());
                if (ImGui::Button("Terminer mon tour", {160.f, 0.f})) {
                    send_action(act::end_turn(seat, first_apollo() ? std::optional<int>(apollo_choice()) : std::nullopt));
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Annuler", {100.f, 0.f})) ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        if (victory_open && view) {  // voile sombre, cartouche à liseré doré, titre en Cinzel
            const auto sz = sf::Vector2f(window.getSize());
            const sf::Vector2f mid = sz / 2.f;
            sf::RectangleShape dim(sz);
            dim.setFillColor(sf::Color(0, 0, 0, 150));
            window.draw(dim);
            constexpr float pw = 700.f, ph = 330.f;
            sf::RectangleShape panel({pw, ph});
            panel.setOrigin({pw / 2.f, ph / 2.f});
            panel.setPosition(mid);
            panel.setFillColor(sf::Color(26, 21, 19, 246));
            panel.setOutlineColor(sf::Color(196, 164, 98));
            panel.setOutlineThickness(3.f);
            window.draw(panel);
            sf::RectangleShape inner({pw - 22.f, ph - 22.f});
            inner.setOrigin({(pw - 22.f) / 2.f, (ph - 22.f) / 2.f});
            inner.setPosition(mid);
            inner.setFillColor(sf::Color::Transparent);
            inner.setOutlineColor(sf::Color(110, 88, 52));
            inner.setOutlineThickness(1.5f);
            window.draw(inner);
            const sf::Font& tf = title_font.getInfo().family.empty() ? font : title_font;
            const auto centered = [&](const sf::Font& f, const std::string& str, unsigned size, sf::Color col, float y, bool bold = false) {
                sf::Text txt(f, sf::String::fromUtf8(str.begin(), str.end()), size);
                if (bold) txt.setStyle(sf::Text::Bold);
                txt.setFillColor(col);
                const auto bb = txt.getLocalBounds();
                txt.setOrigin({std::round(bb.position.x + bb.size.x / 2.f), std::round(bb.position.y + bb.size.y / 2.f)});
                txt.setPosition({std::round(mid.x), std::round(mid.y + y)});
                window.draw(txt);
            };
            const bool i_won = std::find(view->winners.begin(), view->winners.end(), seat) != view->winners.end();
            centered(tf, i_won ? "VICTOIRE" : "FIN DE PARTIE", 72, sf::Color(224, 186, 100), -92.f);
            sf::RectangleShape rule({260.f, 2.f});  // filet doré, losange au centre
            rule.setOrigin({130.f, 1.f});
            rule.setPosition({mid.x, mid.y - 38.f});
            rule.setFillColor(sf::Color(150, 122, 70));
            window.draw(rule);
            sf::CircleShape gem(7.f, 4);
            gem.setOrigin({7.f, 7.f});
            gem.setPosition({mid.x, mid.y - 38.f});
            gem.setFillColor(sf::Color(224, 186, 100));
            window.draw(gem);
            // Métropoles tenues à la fin de la partie, par joueur : plus qu'il n'en faut pour gagner (2, ou 3 à
            // 2 joueurs), c'est écrit.
            const int need = view->players.size() == 2 ? 3 : 2;
            std::map<int, int> metros_at_end;
            for (const auto& [isl2, slots] : view->buildings)
                if (const auto o = view->island_owner.find(isl2); o != view->island_owner.end())
                    for (const auto& b : slots) if (b && *b == "metropolis") ++metros_at_end[o->second];
            float y = -2.f;
            for (const int w : view->winners) {
                const auto c = iraklia::player_color(w);
                const std::string who = w == seat ? "Vous avez gagné" : Pseudo(w) + " l'emporte";
                centered(have_font ? font : tf, who, 30, sf::Color(std::max<int>(c.r, 90), std::max<int>(c.g, 90), std::max<int>(c.b, 90)), y, true);
                y += 38.f;
                if (const int n = metros_at_end[w]; n > need) {
                    static constexpr std::array<const char*, 8> kWords = {"", "", "", "trois", "quatre", "cinq", "six", "sept"};
                    const std::string count = n < static_cast<int>(kWords.size()) ? kWords[static_cast<std::size_t>(n)] : std::to_string(n);
                    centered(tf, "avec " + count + " Métropoles en même temps !", 22, sf::Color(240, 205, 120), y - 6.f);
                    y += 30.f;
                }
            }
            centered(have_font ? font : tf, std::to_string(need) + " Métropoles à la fin d'un cycle  ·  à égalité, le plus de PO", 15, sf::Color(170, 160, 142), 62.f);
        }
        if (gallery_open()) {
            const auto cards = gallery_cards();
            const sf::Vector2f win(window.getSize());
            const auto mouse = sf::Vector2f(sf::Mouse::getPosition(window));
            const auto hover = ImGui::GetIO().WantCaptureMouse ? std::nullopt : iraklia::gallery_hit(win, cards.size(), mouse);
            if (chimera_picking())
                iraklia::draw_gallery(window, win, cards, hover, "Chimère : quelle créature copier ?",
                                      cards.empty() ? "La défausse est vide : cliquez pour annuler." : "Cliquez une carte de la défausse. Un clic ailleurs annule l'achat.",
                                      have_font ? &font : nullptr);
            else
                iraklia::draw_gallery(window, win, cards, hover, "Défausse (" + std::to_string(cards.size()) + " carte" + (cards.size() > 1 ? "s)" : ")"),
                                      cards.empty() ? "La défausse est vide. Cliquez pour fermer." : "Survolez une carte pour son pouvoir. Cliquez pour fermer.",
                                      have_font ? &font : nullptr);
        }
        // Illustration des toasts : les îles et cases concernées battent doucement tant que le toast est
        // affiché ; au survol (toast ou historique), elles s'allument et la carte de la créature apparaît.
        if (board && view && !gallery_open()) {
            const float pulse = 0.5f + 0.5f * std::sin(pulse_clock.getElapsedTime().asSeconds() * 4.f);
            const float hr = layout.size * 1.0f;
            const auto light = [&](const iraklia::Toast& t, bool strong) {
                const auto hex = [&](iraklia::Hex h) {
                    sf::CircleShape hx(hr, 6);
                    hx.setOrigin({hr, hr});
                    hx.setPosition(layout.to_screen(h));
                    const auto a = static_cast<std::uint8_t>(strong ? 70.f + 60.f * pulse : 18.f + 22.f * pulse);
                    hx.setFillColor(sf::Color(255, 210, 90, a));
                    hx.setOutlineColor(sf::Color(255, 225, 130, static_cast<std::uint8_t>(strong ? 230 : 90 + 60 * pulse)));
                    hx.setOutlineThickness(strong ? 2.5f : 1.5f);
                    window.draw(hx);
                };
                for (const int isl : t.islands)
                    if (const auto it = board->islands.find(isl); it != board->islands.end())
                        for (const auto& h : it->second.tiles) hex(h);
                for (const auto& c : t.cells) hex(iraklia::Hex{c[0], c[1]});
            };
            for (const auto& t : toasts.items()) if (!t.hovered) light(t, false);
            if (spotlight) {
                light(*spotlight, true);
                if (const auto* tex = iraklia::art_texture(spotlight->creature)) {  // la carte, à gauche du toast
                    const sf::Vector2f sz{170.f, 200.f};
                    const sf::Vector2f pos{std::max(4.f, spotlight->screen_x - sz.x - 12.f), std::max(4.f, spotlight->screen_y)};
                    sf::RectangleShape frame(sz);
                    frame.setPosition(pos);
                    frame.setTexture(tex);
                    frame.setOutlineColor(sf::Color(210, 170, 90));
                    frame.setOutlineThickness(2.f);
                    window.draw(frame);
                    sf::RectangleShape band({sz.x, 26.f});
                    band.setPosition({pos.x, pos.y + sz.y - 26.f});
                    band.setFillColor(sf::Color(10, 8, 14, 200));
                    window.draw(band);
                    if (have_font) {
                        const std::string name = iraklia::creature_name(spotlight->creature);
                        sf::Text label(font, sf::String::fromUtf8(name.begin(), name.end()), 15);
                        const auto b = label.getLocalBounds();
                        label.setPosition({std::round(pos.x + (sz.x - b.size.x) / 2.f - b.position.x), std::round(pos.y + sz.y - 20.f - b.position.y)});
                        label.setFillColor(sf::Color(240, 220, 170));
                        window.draw(label);
                    }
                }
            }
        }
        // Choix de sa couleur (vue par tous les joueurs ; le serveur refuse une couleur trop proche d'une autre).
        if (color_pick.open && in_room && seat > 0) {
            ImGui::SetNextWindowPos(ImVec2(static_cast<float>(window.getSize().x) / 2.f, static_cast<float>(window.getSize().y) / 2.f),
                                    ImGuiCond_Appearing, {0.5f, 0.5f});
            if (ImGui::Begin("Votre couleur", &color_pick.open, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
                ImGui::SetNextItemWidth(220.f);
                ImGui::ColorPicker3("##couleur", color_pick.rgb, ImGuiColorEditFlags_NoAlpha | ImGuiColorEditFlags_NoSidePreview |
                                                                     ImGuiColorEditFlags_PickerHueWheel);
                ImGui::TextUnformatted("Fond de vos pions :");
                ImGui::SameLine();
                if (ImGui::RadioButton("sombre", !color_pick.light)) color_pick.light = false;
                ImGui::SameLine();
                if (ImGui::RadioButton("clair", color_pick.light)) color_pick.light = true;
                {   // aperçu : le rond d'un pion, à la couleur et sur le fond choisis
                    const ImVec2 at = ImGui::GetCursorScreenPos();
                    auto* dl = ImGui::GetWindowDrawList();
                    const ImU32 back = color_pick.light ? IM_COL32(226, 220, 208, 255) : IM_COL32(30, 26, 24, 255);
                    const ImU32 ring = ImGui::GetColorU32(ImVec4(color_pick.rgb[0], color_pick.rgb[1], color_pick.rgb[2], 1.f));
                    dl->AddCircleFilled({at.x + 22.f, at.y + 22.f}, 18.f, back, 48);
                    dl->AddCircle({at.x + 22.f, at.y + 22.f}, 18.f, ring, 48, 4.f);
                    dl->AddCircleFilled({at.x + 22.f, at.y + 22.f}, 7.f, ring, 32);
                    ImGui::Dummy({44.f, 44.f});
                }
                ImGui::TextDisabled("Tous les joueurs la voient. Trop proche de celle d'un autre joueur : refusée.");
                if (ImGui::Button("Valider")) {
                    char hex[8];
                    std::snprintf(hex, sizeof hex, "#%02x%02x%02x", static_cast<int>(color_pick.rgb[0] * 255.f + 0.5f),
                                  static_cast<int>(color_pick.rgb[1] * 255.f + 0.5f), static_cast<int>(color_pick.rgb[2] * 255.f + 0.5f));
                    net.send(proto::SetColor{hex, color_pick.light ? "light" : "dark"});
                    color_pick.open = false;
                }
                ImGui::SameLine();
                if (ImGui::Button("Couleur du siège")) {
                    net.send(proto::SetColor{"", color_pick.light ? "light" : "dark"});
                    color_pick.open = false;
                }
                ImGui::SameLine();
                if (ImGui::Button("Annuler")) color_pick.open = false;
            }
            ImGui::End();
        }
        // Infobulles des zones enregistrées au dessin : pastille de joueur (son pseudo), icône (la règle).
        {
            std::optional<iraklia::HoverSpot> spot;
            if (!ImGui::GetIO().WantCaptureMouse) spot = iraklia::hover_spots().at(sf::Vector2f(sf::Mouse::getPosition(window)));
            if (spot) {
                ImGui::BeginTooltip();
                if (spot->player > 0) {
                    const auto i = static_cast<std::size_t>(spot->player);
                    const std::string name = i <= seats.size() && seats[i - 1] ? *seats[i - 1] : std::string("place libre");
                    ImGui::TextColored(imcolor(spot->player), "%s", name.c_str());
                    if (spot->player == seat)
                        ImGui::TextDisabled(spot->text == "ordre" ? "vous - cliquez pour choisir votre couleur" : "vous");
                    if (spot->player == seat && spot->text == "ordre" && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) open_color_pick(seat);
                } else {
                    ImGui::PushTextWrapPos(460.f);
                    ImGui::TextUnformatted(spot->text.c_str());
                    ImGui::PopTextWrapPos();
                }
                ImGui::EndTooltip();
            }
            spot_last_frame = spot.has_value();
        }
        // Client navigateur : pas de reconnexion automatique dans la bibliothèque, on retente toutes les 3 s.
#ifdef __EMSCRIPTEN__
        if (in_room && connection_lost && !net.connected() && reconnect_clock.getElapsedTime().asSeconds() > 3.f) {
            reconnect_clock.restart();
            net.connect(net.url());
        }
#endif
        // Déconnexion visible : petit logo sur chaque pièce d'un joueur déconnecté (piste, plateau), et grand
        // logo chez nous tant que notre propre connexion est perdue (reconnexion automatique, pas de bouton).
        {
            // Logo : trois arcs de signal barrés d'un trait, dans un rond sombre.
            const auto offline_logo = [](ImDrawList* dl, ImVec2 c, float r, float alpha) {
                const ImU32 back = ImGui::GetColorU32(ImVec4(0.08f, 0.06f, 0.06f, 0.92f * alpha));
                const ImU32 red = ImGui::GetColorU32(ImVec4(0.95f, 0.32f, 0.28f, alpha));
                const ImU32 white = ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, alpha));
                const float w = std::max(1.2f, r * 0.13f);
                dl->AddCircleFilled(c, r, back, 24);
                dl->AddCircle(c, r, red, 24, w);
                const ImVec2 base{c.x, c.y + r * 0.42f};
                for (int k = 1; k <= 3; ++k) {  // arcs du signal, de plus en plus grands
                    const float rr = r * 0.22f * static_cast<float>(k);
                    dl->PathArcTo(base, rr, -2.36f, -0.79f, 12);
                    dl->PathStroke(white, ImDrawFlags_None, w);
                }
                dl->AddCircleFilled(base, w * 0.9f, white);
                dl->AddLine({c.x - r * 0.62f, c.y + r * 0.62f}, {c.x + r * 0.62f, c.y - r * 0.62f}, red, w * 1.3f);  // barré
            };
            auto* bg = ImGui::GetBackgroundDrawList();  // sous les fenêtres ImGui, sur la piste et le plateau
            const bool game_over = view && view->phase == "finished";  // partie finie : partir n'a plus d'importance
            for (const auto& m : iraklia::hover_spots().marks())
                if (offline(m.player) && !game_over) {
                    const float r = std::max(6.f, m.radius * 0.5f);
                    offline_logo(bg, {m.center.x + m.radius * 0.7f, m.center.y - m.radius * 0.7f}, r, 1.f);
                }
            if (in_room && connection_lost) {
                auto* fg = ImGui::GetForegroundDrawList();
                const sf::Vector2f W(window.getSize());
                fg->AddRectFilled({0.f, 0.f}, {W.x, W.y}, ImGui::GetColorU32(ImVec4(0.f, 0.f, 0.f, 0.45f)));
                const float pulse = 0.75f + 0.25f * std::sin(pulse_clock.getElapsedTime().asSeconds() * 3.f);
                offline_logo(fg, {W.x / 2.f, W.y / 2.f - 30.f}, 54.f, pulse);
                const char* text = "Connexion perdue : reconnexion en cours…";
                const ImVec2 ts = ImGui::CalcTextSize(text);
                const ImVec2 tp{W.x / 2.f - ts.x / 2.f, W.y / 2.f + 36.f};
                fg->AddRectFilled({tp.x - 14.f, tp.y - 8.f}, {tp.x + ts.x + 14.f, tp.y + ts.y + 8.f},
                                  ImGui::GetColorU32(ImVec4(0.06f, 0.05f, 0.05f, 0.9f)), 6.f);  // bandeau lisible
                fg->AddText(tp, ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, 1.f)), text);
            }
        }
        // Titre de la fenêtre (et de l'onglet du navigateur) : « À toi » pendant notre tour.
        {
            const bool my_turn_now = view && ((view->phase == "offerings" && view->bidder() == seat) ||
                                              (view->phase == "actions" && view->actor() == seat));
            const std::string want = my_turn_now ? "À toi — Iraklia" : "Iraklia";
            if (want != window_title) {
                window_title = want;
                window.setTitle(sf::String::fromUtf8(want.begin(), want.end()));
            }
        }
        // Assombrissement « c'est ton tour » : monte en 0,25 s, tient, puis s'efface vers 1,6 s. Délogé : une
        // seconde de plus (tenu jusqu'à 1,9 s, effacé vers 2,6 s) et plus sombre.
        if (turn_dim.active && !combat.kind.empty()) {  // la scène d'un combat d'abord : le voile tombe après elle
            turn_dim.clock.restart();
            turn_dim.delay = 0.f;
        } else if (turn_dim.active && view) {
            const bool outbid_dim = turn_dim.focus == TurnDim::Focus::outbid;
            const float kIn = 0.25f, kHold = outbid_dim ? 1.9f : 0.9f, kOut = outbid_dim ? 2.6f : 1.6f, kMax = outbid_dim ? 0.74f : 0.62f;
            const float t = turn_dim.clock.getElapsedTime().asSeconds() - turn_dim.delay;
            if (t >= kOut) turn_dim.active = false;
            else if (t >= 0.f) {
                const float k = t < kIn ? t / kIn : t < kHold ? 1.f : 1.f - (t - kHold) / (kOut - kHold);
                const float alpha = kMax * k * k * (3.f - 2.f * k);  // en douceur aux deux bouts
                auto* dl = ImGui::GetForegroundDrawList();
                // Voile sur `outer`, sauf le rectangle `hole` (rogné à `outer`).
                const auto shade_around = [&](sf::FloatRect outer, sf::FloatRect hole, float a) {
                    const ImU32 c = ImGui::GetColorU32(ImVec4(0.f, 0.f, 0.f, a));
                    const float ox0 = outer.position.x, oy0 = outer.position.y, ox1 = ox0 + outer.size.x, oy1 = oy0 + outer.size.y;
                    if (hole.size.x <= 0.f || hole.size.y <= 0.f) { dl->AddRectFilled({ox0, oy0}, {ox1, oy1}, c); return; }
                    const float hx0 = std::clamp(hole.position.x, ox0, ox1), hy0 = std::clamp(hole.position.y, oy0, oy1);
                    const float hx1 = std::clamp(hole.position.x + hole.size.x, ox0, ox1), hy1 = std::clamp(hole.position.y + hole.size.y, oy0, oy1);
                    dl->AddRectFilled({ox0, oy0}, {ox1, hy0}, c);  // dessus
                    dl->AddRectFilled({ox0, hy1}, {ox1, oy1}, c);  // dessous
                    dl->AddRectFilled({ox0, hy0}, {hx0, hy1}, c);  // gauche
                    dl->AddRectFilled({hx1, hy0}, {ox1, hy1}, c);  // droite
                };
                const sf::FloatRect screen({0.f, 0.f}, sf::Vector2f(window.getSize()));
                const sf::FloatRect track = track_area();
                switch (turn_dim.focus) {
                    case TurnDim::Focus::god: shade_around(screen, iraklia::god_row(*view, track, turn_dim.god), alpha); break;
                    case TurnDim::Focus::track: shade_around(screen, track, alpha); break;
                    case TurnDim::Focus::outbid:  // le dieu perdu ; le reste de la piste moins sombre que le plateau
                        shade_around(screen, track, alpha);
                        shade_around(track, iraklia::god_row(*view, track, turn_dim.god), alpha * 0.55f);
                        break;
                }
            }
        }
        {  // sons des boutons : survol d'un nouvel élément (pas trop souvent), clic
            const ImGuiID hovered = GImGui->HoveredId;
            if (hovered && hovered != last_hovered && hover_cooldown <= 0.f) { audio.play("ui_hover"); hover_cooldown = 0.08f; }
            if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) audio.play("ui_click");
            last_hovered = hovered;
        }
        ImGui::SFML::Render(window);
        if (ui_shot_arg && ui_shot_phase == "attente" && !view && showcase.t > 2.5f) {  // capture : l'écran d'attente
            sf::Texture shot(window.getSize());
            shot.update(window);
            (void)shot.copyToImage().saveToFile(*ui_shot_arg);
            window.close();
        }
        if (ui_shot_arg && view) {
            const bool mine = ui_shot_phase == "calm" ? view->phase == "actions" && view->actor() == seat && !turn_dim.active :
                              ui_shot_phase == "offline" ? in_room && connection_lost :
                              ui_shot_phase == "badges" ? in_room && !connection_lost && std::ranges::any_of(online, [](bool o) { return !o; }) :
                              ui_shot_phase == "dim" ? turn_dim.active && turn_dim.clock.getElapsedTime().asSeconds() > 0.2f :
                              ui_shot_phase == "toasts" ? toasts.items().size() >= 4 : ui_shot_phase == "quotes" ? toasts.items().size() >= 2 && toasts.items().back().age > 1.f : (ui_shot_phase == "menu" || ui_shot_phase == "reglages" || ui_shot_phase == "kraken") ? !turn_dim.active : (ui_shot_phase == "card" || ui_shot_phase == "chimera") ? !card_shows.empty() && !turn_dim.active : ui_shot_phase == "history" ? show_history && toasts.history().size() >= 4 : ui_shot_phase == "victory" ? victory_open : (ui_shot_phase == "sphinx" || ui_shot_phase == "sylph") ? pending.active : ui_shot_phase == "hover" ? hovered.has_value() : (ui_shot_phase == "combat" || ui_shot_phase == "metro") ? (ui_shot_phase == "combat" ? view->battle.has_value() : metro.active) : view->phase == ui_shot_phase &&
                              ((view->phase == "offerings" && view->bidder() == seat) ||
                               (view->phase == "actions" && view->actor() == seat));
            frames_since_my_turn = mine ? frames_since_my_turn + 1 : 0;
            if (frames_since_my_turn > 30) {
                sf::Texture shot(window.getSize());
                shot.update(window);
                (void)shot.copyToImage().saveToFile(*ui_shot_arg);
                window.close();
            }
        }
        window.display();
    }
    ImGui::SFML::Shutdown();
}
