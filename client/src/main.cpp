#include "actions.hpp"
#include "audio.hpp"
#include "quotes.hpp"
#include "board_view.hpp"
#include "console.hpp"
#include <iraklia/prices.hpp>
#include "creature_info.hpp"
#include "game_view.hpp"
#include "hover_info.hpp"
#include "i18n.hpp"
#include "net.hpp"
#include "pathfinding.hpp"
#include "server_url.hpp"
#include "notify.hpp"
#include "toasts.hpp"
#include "track_view.hpp"
#include "user_dirs.hpp"
#ifndef __EMSCRIPTEN__
#include "session.hpp"  // updates (client/updater)
#include "swap.hpp"
#endif

#include <SFML/Graphics.hpp>
#include <SFML/OpenGL.hpp>
#include <imgui-SFML.h>
#include <imgui.h>
#include <imgui_internal.h>  // GImGui->HoveredId: button hover sound

#include <algorithm>
#include <array>
#include <cctype>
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

namespace i18n = iraklia::i18n;
using iraklia::i18n::tr;
using iraklia::i18n::trf;

namespace {

constexpr unsigned kWidth = 1700, kHeight = 900;
constexpr float kPanelW = 340.f;  // side panel width (px)
constexpr float kTrackMin = 480.f;  // minimum width of the offerings track (px); it grows with the window
constexpr float kLogH = 150.f;    // log height (px)
// Small building icon (port, fortress, temple, university, metropolis) in an ImGui window; returns false without an image.
bool building_icon(const std::string& kind, float size = 22.f, bool same_line = true) {
    const auto* tex = iraklia::art_texture("building_" + kind);
    if (!tex) return false;
    ImGui::Image(*tex, {size, size});
    if (same_line) ImGui::SameLine();
    return true;
}

constexpr float kEndBar = 52.f;  // strip below the board for `Fin de tour` (px)
constexpr float kTurnButtonW = 220.f, kTurnButtonH = 36.f;  // stacked turn buttons, and `Historique`

// Offline mode: loads a JSON map and saves it as PNG (visual check, CI).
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
            const bool have_font = font.openFromFile("client/assets/fonts/CourierPrime-Bold.ttf") ||  // the client's number font
                                   font.openFromFile("C:/Windows/Fonts/segoeui.ttf") ||
                                   font.openFromFile("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
            iraklia::draw_game(rt, board, view, layout, have_font ? &font : nullptr);
        } else {  // the map's starting setup, drawn as in a game
            iraklia::GameView view;
            for (const auto& [id, isl] : board.islands) if (isl.owner > 0) view.island_owner[id] = isl.owner;
            for (const auto& arm : board.armies) view.troops[arm.island] = {arm.player, 1};
            for (const auto& f : board.fleets) ++view.fleets[f.pos].second, view.fleets[f.pos].first = f.player;
            sf::Font font;
            const bool have_font = font.openFromFile("client/assets/fonts/CourierPrime-Bold.ttf") ||  // the client's number font
                                   font.openFromFile("C:/Windows/Fonts/segoeui.ttf") ||
                                   font.openFromFile("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
            iraklia::draw_game(rt, board, view, layout, have_font ? &font : nullptr);
        }
        rt.display();
        if (perspective > 0.f) {  // preview: the board image is warped in perspective (narrower, farther top)
            sf::RenderTexture out({kWidth, kHeight});
            out.clear(sf::Color(8, 20, 38));
            constexpr int kN = 48;
            const float W = static_cast<float>(kWidth), H = static_cast<float>(kHeight);
            const auto warp = [&](float x, float y) {  // x, y in [0,1] -> destination position in [0,1]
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

// In the user's folder (user_dirs.hpp), not next to the executable.
std::filesystem::path session_file() { static const auto p = iraklia::config_dir() / "iraklia-session.json"; return p; }
std::filesystem::path prefs_file() { static const auto p = iraklia::config_dir() / "iraklia-prefs.json"; return p; }

struct Saved { std::string url = "ws://127.0.0.1:39039", room = "salle", name, token; };

Saved load_saved() {
    Saved s;
    try {
        std::ifstream in(session_file());
        if (in) {
            const auto j = json::parse(in);
            s.url = j.value("url", s.url); s.room = j.value("room", s.room);
            s.name = j.value("name", s.name); s.token = j.value("token", s.token);
        }
    } catch (const std::exception&) {}
    return s;
}

void save(const Saved& s) {
    iraklia::write_file(session_file(), json{{"url", s.url}, {"room", s.room}, {"name", s.name}, {"token", s.token}}.dump(1));
}

// Player settings (separate from the session: an automatic join must not erase them).
struct Prefs {
    bool persistent_toasts = true;  // persistent toasts (Civilization 5 style), by default
    bool ingot_horns = false;       // cornucopias drawn as gold ingots (F1 menu)
    bool city_warning = false;      // Build menu: warn about a hex of the future Metropolis (Display)
    bool classic_theme = false;     // windows in the old grey theme (1.0.6) instead of the Iraklia theme
    bool fullscreen = false;        // fullscreen (F11 or F1 menu), restored at launch
    std::string monitor;            // fullscreen monitor (iraklia::Monitor::id); empty: the window's monitor
    float master_volume = 0.8f;     // sounds (1.0.6): master and per-category volume (F1 menu)
    bool gameboy_sounds = false;    // `Gameboy` sound set (the first, synthetic sounds) instead of the real ones
    std::map<std::string, float> sound_volumes;  // each sound's own volume, if it differs from the default (snd::default_sound_volume)
    std::map<std::string, bool> sound_enabled;   // sound on or muted, if it differs from the default (snd::on_by_default)
    bool quotes = true;             // quote in a toast when buying a priest or a philosopher (F1 menu)
    std::array<float, iraklia::snd::kCategories> volumes = iraklia::snd::kCategoryDefaults;
    std::string language;           // game language (1.1.1): "" automatic (system), "fr" or "en"
};

Prefs load_prefs() {
    Prefs p;
    try {
        std::ifstream in(prefs_file());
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
            p.language = j.value("language", p.language);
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
    json volumes = json::object(), sound_volumes = json::object();
    for (const auto& [id, v] : p.sound_volumes) if (v != iraklia::snd::default_sound_volume(id)) sound_volumes[id] = v;
    json sound_enabled = json::object();
    for (const auto& [id, on] : p.sound_enabled) if (on != iraklia::snd::on_by_default(id)) sound_enabled[id] = on;
    for (int c = 0; c < iraklia::snd::kCategories; ++c)
        volumes[iraklia::snd::kCategoryNames[static_cast<std::size_t>(c)]] = p.volumes[static_cast<std::size_t>(c)];
    iraklia::write_file(prefs_file(), json{{"persistent_toasts", p.persistent_toasts}, {"ingot_horns", p.ingot_horns}, {"city_warning", p.city_warning}, {"classic_theme", p.classic_theme}, {"fullscreen", p.fullscreen},
                {"monitor", p.monitor}, {"master_volume", p.master_volume}, {"volumes", volumes},
                {"gameboy_sounds", p.gameboy_sounds}, {"quotes", p.quotes}, {"sound_volumes", sound_volumes},
                {"sound_enabled", sound_enabled}, {"language", p.language}}.dump(1));
}

const char* god_label(const std::string& g) {
    if (g == "poseidon") return tr("Poséidon");
    if (g == "ares") return tr("Arès");
    if (g == "zeus") return tr("Zeus");
    if (g == "athena") return tr("Athéna");
    if (g == "apollo") return tr("Apollon");
    return g.c_str();
}

// Smoothed intermediate texture (multisampling, like the window). Some drivers (Mesa llvmpipe, virtual
// machines) create it but resolve it badly: it stays empty. So we check that a drawn square shows up in it,
// and otherwise recreate it without smoothing.
void smooth_render_texture(sf::RenderTexture& rt, unsigned px) {
#ifdef __EMSCRIPTEN__
    (void)rt.resize({px, px});  // browser: no texture multisampling (WebGL port)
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
    return tr(p >= 1 && p <= 5 ? names[p] : names[0]);
}

// Griffin: the engine describes the theft as `N PO volés au joueur J (fortune : F PO)` (core/src/json_io.cpp,
// effect_detail). Returns (stolen, robbed player, what they have left).
std::optional<std::array<int, 3>> griffin_theft(const std::string& detail) {
    int loot = 0, target = 0, fortune = 0;
    if (std::sscanf(detail.c_str(), "%d PO vol%*[^0-9]%d (fortune : %d", &loot, &target, &fortune) != 3) return std::nullopt;
    return std::array<int, 3>{loot, target, fortune - loot};
}

// Text of a server refusal: in English, the catalog entry of its `code` (i18n_en_server.inc) with the
// `{name}` placeholders filled from `args`; otherwise (French, unknown code) the server's `reason`.
std::string server_error_text(const iraklia::protocol::Error& err) {
    if (i18n::lang() == i18n::Lang::fr || err.code.empty()) return err.reason;
    const char* en = i18n::en_entry(err.code);
    if (!en) return err.reason;
    std::string out = en;
    if (err.args.is_object())
        for (const auto& [key, value] : err.args.items()) {
            const std::string text = value.is_string() ? value.get<std::string>() : value.dump();
            const std::string mark = "{" + key + "}";
            for (std::size_t at = out.find(mark); at != std::string::npos; at = out.find(mark, at + text.size()))
                out.replace(at, mark.size(), text);
        }
    return out;
}

ImVec4 imcolor(int p) {
    const auto c = iraklia::player_color(p);
    return {c.r / 255.f, c.g / 255.f, c.b / 255.f, 1.f};
}


}  // namespace

ImFont* g_big_font = nullptr;  // large size of the ImGui font (banners), if it could be loaded

// ImGui window font: Arial (Windows) with accents, typographic punctuation (… — ’ « ») and arrows; else the default font.
void load_imgui_font() {
    static const ImWchar ranges[] = {0x0020, 0x00FF, 0x0100, 0x017F, 0x2000, 0x206F, 0x20AC, 0x20AC, 0x2190, 0x2193, 0};
    for (const char* path : {"C:/Windows/Fonts/arial.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
                             "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"})
        if (std::filesystem::exists(path)) {
            ImGuiIO& io = ImGui::GetIO();
            io.Fonts->Clear();
            if (io.Fonts->AddFontFromFileTTF(path, 15.f, nullptr, ranges)) {
                g_big_font = io.Fonts->AddFontFromFileTTF(path, 28.f, nullptr, ranges);  // banner titles: sharp, no scaling
                (void)ImGui::SFML::UpdateFontTexture();
            } else io.Fonts->AddFontDefault();
            return;
        }
}

// Iraklia theme (1.0.7): Aegean night, purple and gold, colours taken from the illustrations (illustrations
// session, theme_imgui/theme_iraklia.cpp); same margins as the old theme, so everything fits.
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

// ImGui window theme: Iraklia, or the old plain dark theme (`classic`, Display setting): neutral
// greys, a single accent (muted gold, like the gods track).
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
    // Development options: --auto-join <url> <lobby> <name> joins on its own;
    // --ui-shot <file> saves the window when it is our turn to play, then quits.
    std::optional<std::array<std::string, 3>> auto_join;
    for (int i = 1; i + 3 < argc; ++i)
        if (!std::strcmp(argv[i], "--auto-join")) auto_join = {argv[i + 1], argv[i + 2], argv[i + 3]};
    // --remember: the session of an --auto-join is saved (invitation link of the browser
    // client); without it, test launches do not touch the session.
    bool remember = false;
    for (int i = 1; i < argc; ++i)
        if (!std::strcmp(argv[i], "--remember")) remember = true;
    for (int i = 1; i < argc; ++i)
        if (!std::strcmp(argv[i], "--panels")) show_panels = true;  // F1 panel and log open (screenshots)
    for (int i = 1; i + 1 < argc; ++i) {
        if (!std::strcmp(argv[i], "--ui-shot")) ui_shot_arg = argv[i + 1];
        if (!std::strcmp(argv[i], "--url")) url_arg = argv[i + 1];
        if (!std::strcmp(argv[i], "--hide-panels")) hide_panels = true;  // (already collapsed by default)
        if (!std::strcmp(argv[i], "--size")) std::sscanf(argv[i + 1], "%ux%u", &win_w, &win_h);  // window size (tests)
        if (!std::strcmp(argv[i], "--ui-shot-phase")) ui_shot_phase = argv[i + 1];
        if (!std::strcmp(argv[i], "--board")) board_arg = argv[i + 1];
        if (!std::strcmp(argv[i], "--screenshot")) shot_arg = argv[i + 1];
        if (!std::strcmp(argv[i], "--state")) state_arg = argv[i + 1];
        if (!std::strcmp(argv[i], "--perspective")) perspective_arg = std::strtof(argv[i + 1], nullptr);  // preview (offline screenshots)
    }
    for (int i = 1; i < argc; ++i)
        if (!std::strcmp(argv[i], "--version")) {  // also checked by the release CI (the version comes from the tag)
            std::printf("%s\n", sizeof(IRAKLIA_VERSION) > 1 ? IRAKLIA_VERSION : "dev");
            return 0;
        }
    if (board_arg && shot_arg) return screenshot(*board_arg, *shot_arg, state_arg, perspective_arg);

#ifndef __EMSCRIPTEN__
    // Started from another folder (shortcut, terminal, PATH): the game files are next to the executable.
    const auto install_dir = iraklia::update::own_executable().parent_path();
    if (std::error_code ec; !std::filesystem::exists("client/assets", ec) && !std::filesystem::exists("assets", ec) &&
                            std::filesystem::exists(install_dir / "assets", ec)) {
        if (ui_shot_arg) ui_shot_arg = std::filesystem::absolute(*ui_shot_arg, ec).string();
        std::filesystem::current_path(install_dir, ec);
    }
#endif
    sf::ContextSettings ctx;
    ctx.antiAliasingLevel = 8;  // smoothing of circles and outlines
    sf::RenderWindow window(sf::VideoMode({win_w, win_h}), "Iraklia", sf::Style::Default, sf::State::Windowed, ctx);
    window.setFramerateLimit(60);
    (void)window.setActive(true);
    std::printf("OpenGL : %s | %s | contexte %u.%u\n", reinterpret_cast<const char*>(glGetString(GL_VENDOR)),
                reinterpret_cast<const char*>(glGetString(GL_RENDERER)), window.getSettings().majorVersion, window.getSettings().minorVersion);
    if (!ImGui::SFML::Init(window)) return 1;
#ifndef __EMSCRIPTEN__
    // Window layout: in the user's folder. UTF-8, and kept alive as long as ImGui.
    static const std::u8string imgui_ini = (iraklia::config_dir() / "imgui.ini").u8string();
    ImGui::GetIO().IniFilename = reinterpret_cast<const char*>(imgui_ini.c_str());
#endif
    apply_theme();
    load_imgui_font();
    // Game fonts (OFL licence, see client/assets/fonts): Marcellus for text, Cinzel for
    // titles. Falls back to a system font if the files cannot be found.
    auto find_asset = [](const std::string& file) -> std::optional<std::string> {
        for (const char* dir : {"client/assets/fonts/", "assets/fonts/", "../client/assets/fonts/", "../../client/assets/fonts/", "../../../client/assets/fonts/"})
            if (std::filesystem::exists(std::string(dir) + file)) return std::string(dir) + file;
        return std::nullopt;
    };
    std::string art_dir;
    for (const char* dir : {"client/assets/art", "assets/art", "../client/assets/art", "../../client/assets/art", "../../../client/assets/art"})
        if (std::filesystem::exists(dir)) { iraklia::set_art_dir(dir); iraklia::set_terrain_dir(dir); art_dir = dir; break; }
    // Waiting screen (before a game starts): the gods and creatures full screen, large
    // (art/full/*.jpg, tools/prepare_art.py), crossfading, in a random order.
    struct Showcase {
        std::vector<std::filesystem::path> files;
        std::size_t index = 0;
        float t = 0.f;
        std::optional<sf::Texture> current, next;
        bool scanned = false;
    } showcase;
    constexpr float kShowcaseSlide = 6.f, kShowcaseFade = 1.2f;
    constexpr sf::Color kShowcaseBg(16, 12, 10);  // the images' background (FULL_BG in prepare_art.py)
    const auto load_slide = [&](std::size_t i) -> std::optional<sf::Texture> {
        if (showcase.files.empty()) return std::nullopt;
        sf::Texture tex;
        if (!tex.loadFromFile(showcase.files[i % showcase.files.size()])) return std::nullopt;
        tex.setSmooth(true);
        return tex;
    };
    // Window icon (client/assets/icon); the Windows executable has its own (iraklia.rc), the browser
    // its favicon (shell.html). Set again on every new window (fullscreen).
    sf::Image window_icon;
#ifndef __EMSCRIPTEN__
    for (const char* dir : {"client/assets/icon/", "assets/icon/", "../client/assets/icon/", "../../client/assets/icon/", "../../../client/assets/icon/"})
        if (std::filesystem::exists(std::string(dir) + "iraklia_64.png") && window_icon.loadFromFile(std::string(dir) + "iraklia_64.png")) break;
#endif
    auto apply_icon = [&] {
        if (window_icon.getSize().x > 0) window.setIcon(window_icon);
    };
    apply_icon();
    sf::Font font, text_font, title_font;  // font: system font (readable digits); Marcellus: words
    const bool have_font = font.openFromFile("C:/Windows/Fonts/segoeui.ttf") ||
                           font.openFromFile("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
    if (const auto t = find_asset("Marcellus-Regular.ttf"); t && text_font.openFromFile(*t)) iraklia::set_text_font(&text_font);
    if (const auto t = find_asset("Cinzel.ttf"); t && title_font.openFromFile(*t)) iraklia::set_title_font(&title_font);
    // Track and board numbers: Courier Prime Bold, embedded (same rendering natively and in the browser;
    // client/assets/fonts/README.md). Without it, the system font.
    sf::Font digit_font;
    const sf::Font* digits = have_font ? &font : nullptr;
    if (const auto t = find_asset("CourierPrime-Bold.ttf"); t && digit_font.openFromFile(*t)) digits = &digit_font;

    iraklia::Net net;
    Saved saved = load_saved();
    char url[128], room[64], name[64];
    std::snprintf(url, sizeof url, "%s", iraklia::server_address(url_arg ? *url_arg : saved.url).c_str());  // --url overrides the session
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
    // Variants chosen for a new lobby (ignored if the lobby already exists; docs/rules.md §8).
    int pick_bid_cap = 0;  // 0: no cap, 1: 20, 2: 25, 3: 10
    bool pick_old_material = false, pick_zephyr_jump = false, pick_no_reshuffle = false;
    bool pick_no_pickup = false, pick_polyphemus_passage = false, pick_figurines_coexist = false;
    const auto chosen_rules = [&] {
        nlohmann::json r = nlohmann::json::object();
        static constexpr int kCaps[] = {0, 20, 25, 10};
        if (pick_bid_cap != 0) r["bid_cap"] = kCaps[pick_bid_cap];
        if (pick_old_material) { r["priests"] = 18; r["philosophers"] = 17; }  // limited material (author's edition)
        if (pick_zephyr_jump) r["zephyr_jump"] = true;
        if (pick_no_reshuffle) r["chimera_reshuffle"] = false;
        if (pick_no_pickup) r["fleet_pickup"] = false;
        if (pick_polyphemus_passage) r["polyphemus_blocks_passage"] = false;
        if (pick_figurines_coexist) r["figurines_coexist"] = true;
        return r;
    };
    iraklia::RoomRules room_rules;  // rules of the joined lobby (joined / lobby)

    int seat = 0;
    iraklia::protocol::Seats seats;
    std::vector<bool> online;      // who is connected, per seat (1.0.5 server lobby; empty: unknown)
    bool connection_lost = false;  // our connection dropped during the game: reconnecting
    sf::Clock reconnect_clock;     // browser client: it retries by itself (native reconnects on its own)
    auto offline = [&](int player) {
        return player >= 1 && static_cast<std::size_t>(player) <= online.size() && !online[static_cast<std::size_t>(player) - 1];
    };
    bool spot_last_frame = false;
    // A player's nickname (empty seat: its number and colour).
    auto pseudo = [&](int pl) -> std::string {
        const auto i = static_cast<std::size_t>(pl);
        if (pl >= 1 && i <= seats.size() && seats[i - 1]) return *seats[i - 1];
        return trf("joueur {} ({})", {i18n::num(pl), player_name(pl)});
    };  // a zone tooltip (badge, icon) was shown on the previous frame
    // The same, at the start of a sentence (`Joueur 2 (jaune)` for an empty seat; a nickname stays as is).
    auto Pseudo = [&](int pl) {
        const auto i = static_cast<std::size_t>(pl);
        std::string s = pseudo(pl);
        if (!(pl >= 1 && i <= seats.size() && seats[i - 1]) && !s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
        return s;
    };
    // Core text (creature effect detail): `au joueur N` becomes `à <pseudo>`.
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
    // Creature effect text: in French the core's `detail` (players named), in English built from `args`
    // (docs/protocol.md, CreatureEffect); without `args`, the detail as is.
    auto effect_text = [&](const json& ev) -> std::string {
        const std::string creature = ev.value("creature", ""), detail = ev.value("detail", "");
        if (i18n::lang() == i18n::Lang::fr || !ev.contains("args") || !ev["args"].is_object()) return name_players(detail);
        const json& a = ev["args"];
        const auto arg = [&](const char* k) -> std::string {
            if (!a.contains(k)) return "?";
            const auto& v = a[k];
            if (v.is_number_integer()) return std::to_string(v.get<long long>());
            if (v.is_string()) return v.get<std::string>();
            return v.dump();
        };
        const auto num_arg = [&](const char* k) { return a.contains(k) && a[k].is_number_integer() ? a[k].get<int>() : 0; };
        const auto hex_arg = [&] {
            if (a.contains("hex") && a["hex"].is_array() && a["hex"].size() == 2)
                return "(" + a["hex"][0].dump() + ", " + a["hex"][1].dump() + ")";
            return std::string("?");
        };
        const auto someone = [&](const char* k) { const int n = num_arg(k); return pseudo(n) + (n == seat ? " (you)" : ""); };
        if (creature == "fates") return i18n::format("income: {} gold", {arg("gold")});
        if (creature == "siren") return i18n::format("fleet taken at hex {}", {hex_arg()});
        if (creature == "giant") return i18n::format("building destroyed on island {}", {arg("island")});
        if (creature == "sphinx") return i18n::format("{} piece(s) sold back", {arg("count")});
        if (creature == "harpy") return i18n::format("troop removed from island {}", {arg("island")});
        if (creature == "griffin") return i18n::format("{} gold stolen from {} (fortune: {} gold)", {arg("gold"), someone("player"), arg("fortune")});
        if (creature == "satyr") return i18n::format("Philosopher stolen from {}", {someone("player")});
        if (creature == "dryad") return i18n::format("Priest stolen from {}", {someone("player")});
        if (creature == "minotaur" || creature == "medusa" || creature == "chiron") return i18n::format("figurine placed on island {}", {arg("island")});
        if (creature == "polyphemus") {
            if (a.value("cancelled", false)) return "cancelled by another figurine";
            return i18n::format("fleets pushed back from island {}, {} destroyed", {arg("island"), arg("destroyed")});
        }
        if (creature == "kraken") return i18n::format("Kraken at hex {}, {} fleet(s) destroyed", {hex_arg(), arg("destroyed")});
        return name_players(detail);
    };
    bool in_room = false, started = false, connexion_closed = false;
    // Choosing one's colour (1.0.9): window opened by clicking one's colour (player list, turn order).
    struct ColorPick { bool open = false; float rgb[3] = {1.f, 1.f, 1.f}; bool light = false; } color_pick;
    std::vector<std::optional<proto::SeatColor>> seat_colors;  // chosen colours, per seat (lobby message)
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

    // Selection and input of actions.
    std::optional<iraklia::Hex> ctx_hex;  // hex targeted by the right click
    bool open_ctx = false;
    std::optional<iraklia::Hex> hovered, sel_hex;
    int sel_island = 0;
    int apollo_island = 0;
    std::optional<iraklia::Hex> fleet_origin;
    std::optional<int> troop_origin;
    std::map<iraklia::Hex, iraklia::Path> fleet_reach;  // possible destinations of the chosen fleet
    std::set<int> troop_reach;                           // islands reachable by the chosen army
    bool awaiting_reply = false;
    // Recruiting several units at once (window with a counter) and clicks on creatures.
    enum class Spawn { None, Fleets };
    Spawn spawn_kind = Spawn::None;
    iraklia::Hex spawn_hex{};
    int spawn_n = 1;
    // Summoning a creature: the player is guided step by step (clicks on the board, choosing a player...).
    struct Pending {
        bool active = false;
        int slot = 0, step = 0, island_a = 0, island_b = 0, count = 1, target = 0;
        std::string id;
        std::string chimera_pick;  // Chimera: copied creature (the effect is then wrapped in ChimeraEffect)
        std::string building;      // Cyclops: replacement building
        // Sphinx: units sold back
        std::map<iraklia::Hex, int> sph_fleets;
        std::map<int, int> sph_troops;
        int sph_priests = 0, sph_philos = 0;
        // Polyphemus: (simulated) fleets after the pushes already chosen, forbidden shores, shore
        // fleets still to push back, chosen pushes (in order) and selected fleet
        std::map<iraklia::Hex, std::pair<int, int>> poly_fleets;
        std::set<iraklia::Hex> poly_shore, poly_todo;
        std::vector<std::pair<iraklia::Hex, std::optional<iraklia::Hex>>> poly_pushes;
        std::optional<iraklia::Hex> poly_sel;
        // Zephyr: one-hex steps already planned, chosen hex and number of ships taken along
        std::vector<act::SylphHop> zep_hops;
        std::optional<iraklia::Hex> zep_sel;
        int zep_count = 1;
        // Kraken and Siren: starting hex and path
        bool syl_has_origin = false;
        iraklia::Hex syl_origin{}, syl_pos{};
        std::vector<act::Step> syl_steps;
    } pending;
    // Hex-by-hex fleet movement (up to 3 hexes for 1 gold) with `lâcher` / `ramasser` (drop / pick up).
    struct MoveSession {
        bool active = false;
        iraklia::Hex origin{}, pos{};
        int count = 0;    // boats at the start
        int carried = 0;  // boats still in the group
        std::vector<act::Step> steps;
    } session;
    // Battle: assault details, possible retreats (fed by server events).
    struct CombatLine {
        int attacker = 0, defender = 0, a_roll = 0, d_roll = 0, bonus = 0, a_before = 0, d_before = 0, a_left = 0, d_left = 0;
        float reveal = 0.f;  // result shown from this instant (anim_now): after the dice and the clash
        float roll_at = 0.f;  // the dice roll from this instant (negative: not scheduled yet)
        int cue = -1;         // dice sound in the current batch (the clash follows), until it is scheduled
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
        float result_at = 0.f;  // the result shows after the assault's sounds
        float appear_at = 0.f;  // the scene appears at this instant, fading in (snd::kCombatAppear), before the first dice
        int appear_cue = -1;    // silent sound of its appearance in the current batch, until it is scheduled
        int retreat_player = 0;  // who retreated, and where to (sea hex [x, y] or island)
        json retreat_to;
        bool pending(float now) const { return std::ranges::any_of(lines, [&](const CombatLine& l) { return l.reveal > now; }) || result_at > now; }
    } combat;
    int hover_option = -1;
    bool retreat_pick = false;  // `Fuir`: the destination is picked on the board (the rest of the battle fades out)
    // Red zone that appears then fades at each battle round (duration in seconds since the last round).
    struct Flash { std::string kind; json where; float t = 99.f; } flash;
    constexpr float kFlashSeconds = 1.6f;
    // Bad click on the board: the hex glows red for a moment, with a message above it.
    struct BadClick { iraklia::Hex where{}; std::string text; float t = 99.f; } bad_click;
    constexpr float kBadClickSeconds = 1.4f;
    // Metropolis: after the 4th building (or the 4th philosopher), the player must choose the island to build it on.
    struct MetroPick {
        bool active = false;
        bool philosopher = false;      // otherwise: 4th building (island/slot/type already chosen)
        int island = 0, slot = 0, target = 0;
        std::string kind;
        bool cyclops = false;          // the 4th type comes from a replacement (Cyclops): the old building disappears
        bool conquest = false;         // the 4 types gathered by a conquest: FoundMetropolis, mandatory
        int old_slot_card = 0;         // slot of the Cyclops card on the track
        std::string chimera;           // Chimera copying the Cyclops
        std::map<std::string, int> pick;  // type -> candidate to remove when several copies exist
    } metro;
    bool undo_key_held = false;  // Ctrl+Z held down: no auto-repeat
    int auto_recruit_key = -1;  // (cycle, action rank) of the last free recruitment already sent
    bool open_part = false;
    bool open_tpart = false;  // same window for troops: how many to take, the others stay
    int tpart_origin = 0, tpart_dest = 0, tpart_total = 0, tpart_n = 1;
    iraklia::Hex part_origin{};
    int part_total = 0, part_n = 1;
    std::vector<act::Step> part_steps;
    bool open_confirm_end = false, open_end_from_menu = false;
    iraklia::Toasts toasts;  // announcements, server refusals, `à vous`: persistent or fading on their own
    Prefs prefs = load_prefs();
    i18n::set_lang(i18n::resolve(prefs.language));  // before any UI
    toasts.set_persistent(prefs.persistent_toasts);
    iraklia::set_prosperity_ingots(prefs.ingot_horns);
    apply_theme(prefs.classic_theme);
    bool theme_changed = false;  // applied before the next frame (not in the middle of an ImGui frame)
    // Sounds (1.0.6, docs/sons.md): muted during automatic screenshots.
    // Real sounds in client/assets/sounds, `Gameboy` (synthetic) sounds in its gameboy subfolder: as a
    // fallback for any sound that has no real file yet, or for the whole game (F1 menu checkbox).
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
    // Quotes when buying a priest or a philosopher (client/assets/quotes.json), drawn without repetition.
    iraklia::QuoteDeck quotes;
    for (const char* file : {"client/assets/quotes.json", "assets/quotes.json", "../client/assets/quotes.json", "../../client/assets/quotes.json", "../../../client/assets/quotes.json"})
        if (std::ifstream in(file); in) {
            try { quotes.load(json::parse(in)); } catch (const std::exception& ex) { std::printf("quotes.json illisible : %s\n", ex.what()); }
            break;
        }
    float anim_now = 0.f;  // clock of scheduled sounds and flying coins (seconds)
    // End of bidding: the coins of each offering jump off the pawn, rise while slowing down, grow and
    // fade, each with its chime; the pawn stays shown as long as its coins.
    struct FlyingCoin { sf::Vector2f from; float start = 0.f; };
    struct FadingPawn { sf::Vector2f at; int player = 0; float until = 0.f; };
    std::vector<FlyingCoin> flying_coins;
    // Coins gained (income, Apollo, Griffin, Graeae, Sphinx): the reverse of offerings, they appear above
    // our reserve coin, shrink as they come down and enter it; the counter goes up by one on each arrival.
    struct IncomingCoin { float start = 0.f; };
    std::vector<IncomingCoin> incoming_coins;
    // Coins taken from us (Griffin): they fly off the reserve while fading away.
    // Our spending too (recruitment, building, creature): the coin rises from the reserve and fades; the
    // offerings draw nothing here (the coin already leaves from the bid's pawn), only the counter follows.
    enum class Loss { stolen, spent, offering };
    struct LostCoin { float start = 0.f; Loss kind = Loss::stolen; };
    std::vector<LostCoin> lost_coins;
    constexpr float kCoinVanish = 0.8f;
    // Recruitment: the price coins leave from the god's aid on the track (one per chime); the aid no longer
    // draws them (iraklia::RecapCoins) while the recruit is greyed out there.
    // `stale`: the recruit was released (end of turn); the coin still flies but no longer hides anything in the aid.
    struct RecapCoin { std::string god; int cell = 0; sf::Vector2f from; float size = 0.f; float start = 0.f; bool stale = false; };
    std::vector<RecapCoin> recap_coins;
    constexpr float kRecapKeep = 3.f;
    // Recruits bought this turn in the aid of the god who plays: greyed with a fade; at the end of the turn the grey goes
    // and the price coins come back one by one (kCoinReturnGap apart), fading in and growing.
    struct RecruitMark { std::string god; int cell = 0; float bought_at = 0.f; float released_at = -1.f; float coins_at = 0.f; };
    std::vector<RecruitMark> recruit_marks;
    constexpr float kGreyFade = 0.3f, kCoinReturnGap = 0.15f, kCoinReturn = 0.5f;
    // Cyclops: the replaced building (the engine sends no event, we compare states); the old one
    // fades while spinning, the new one springs up, on a gold ring.
    struct BuildingSwap { int island = 0; std::size_t slot = 0; std::string from, to; float start = 0.f; };
    std::vector<BuildingSwap> building_swaps;
    constexpr float kSwapTime = 1.4f;
    constexpr float kCoinFall = 0.55f;
    // Summoned creature: its card in the middle of the board, for everyone; the Chimera tears over the replayed creature.
    struct CardShow { std::string creature, under; float start = 0.f; };
    std::vector<CardShow> card_shows;
    // Movements: fleets and troops glide along their path (hex by hex for a fleet, arcing from island
    // to island for a troop), then stay at the destination until the result (battle). Points in hexes and islands,
    // converted to the screen on every frame (the window can be resized).
    struct Mover {
        bool fleet = true;
        int player = 0, count = 1;
        std::vector<iraklia::Hex> path;  // fleet: start then each hex
        int from_island = 0, to_island = 0;  // troop
        float start = 0.f, duration = 0.f, until = 0.f;
        // Chained steps (Zephyr, fleet chains: one event per step): the same fleet moves from one to the next
        // without stopping or leaving a ghost; only the first start and the last arrival are eased.
        bool ease_in = true, ease_out = true;
        int successor = -1;  // index, in the batch, of the step that takes this fleet over
        // Removed from its hex in the held board: drawn still at its start from this instant (its step is
        // shown) until `start` (Pegasus card, earlier sounds), so it does not vanish before leaving.
        float waits_from = -1.f;
    };
    std::vector<Mover> movers;
    // Kraken: it glides from its hex to the new one (or rises from the sea), then, if it devours fleets, the hex
    // shakes and ripples spread out of it; the board keeps the previous state until then.
    struct KrakenAnim {
        std::optional<iraklia::Hex> from;
        iraklia::Hex to{};
        bool eats = false;
        float start = 0.f, until = 0.f;
        // Dive then path (1.0.7, if the server provides them): it sinks at its old hex, resurfaces at the
        // first hex of `route` and follows it hex by hex; otherwise it glides from `from` to `to`.
        std::vector<iraklia::Hex> route;
        float glide = iraklia::snd::kKrakenGlide;
    };
    std::vector<KrakenAnim> kraken_anims;
    constexpr float kFleetStep = 0.3f, kTroopMove = 0.8f;
    std::vector<FadingPawn> fading_pawns;
    constexpr float kCoinFlight = 0.75f;
    // Order of the round's gods for sound signatures: (player, god) and the current turn.
    std::vector<std::pair<int, std::string>> sound_order;
    int sound_cursor = -1;
    // The board and the track follow the sounds: during an action's sounds, they keep the previous state, until the
    // sound that shows its result (the unit appearing, the broken hulls after the dice). The server only sends
    // the final state. Several moves in a row (a bot chaining them): one step per update, each
    // shown until the result of the next move; the board advances move by move with the animations.
    struct HeldStep { float until = 0.f; std::optional<iraklia::GameView> view; };
    std::deque<HeldStep> held_steps;
    sf::Clock idle_clock;          // reminder after 20 s of idling during one's turn
    bool reminded = false;
    ImGuiID last_hovered = 0;      // button hover: one sound per newly hovered item
    float hover_cooldown = 0.f;
    std::uint64_t last_toast_id = 0;
    // Spoken quote (1.0.7): the toast showing it and the file, started when the toast appears.
    struct PendingNarration { std::uint64_t toast = 0; std::string path; };
    std::optional<PendingNarration> pending_narration;
    iraklia::KonamiCode konami;
    bool was_my_turn = false;  // to announce the start of our turn only once
    bool open_spawn = false, show_discard = false, open_creature_ctx = false;
    std::optional<iraklia::Toast> spotlight;  // toast (or history entry) hovered on the previous frame: illustrated
    bool show_history = false;                // toast history window
    bool settings_open = false;               // settings window (Display, Sound), from the home screen or the Escape menu
    bool pause_open = false;                  // Escape menu in game: resume, settings, history, leave the game
    bool open_leave_confirm = false;
    sf::Clock pulse_clock;                    // pulse of the islands highlighted by toasts
    float shuffle_at = 0.f;    // reshuffling the discard pile into the draw pile: animation start (anim_now), with its sound
    bool shuffling = false;
    constexpr float kShuffleSeconds = 1.1f;
    // `C'est ton tour` (your turn): the screen darkens for 1 to 2 s with a gradient, except what is to be played.
    struct TurnDim {
        enum class Focus { god, track, outbid } focus = Focus::god;  // god played, whole track, god lost
        bool active = false;
        std::string god;
        sf::Clock clock;
        float delay = 0.f;  // seconds before the veil starts (after the end-of-bidding sounds)
    } turn_dim;
    std::string window_title = "Iraklia";  // `À toi — Iraklia` during our turn (browser tab too)
    int creature_ctx_slot = 0;
    std::optional<iraklia::CreatureHit> creature_hover;
    char raw[512] = "{\"_\": \"EndTurn\", \"player\": 1}";

    std::error_code log_error;  // no log rather than no game
    const auto log_dir = iraklia::state_dir() / "logs";
    std::filesystem::create_directories(log_dir, log_error);
    std::ofstream logfile(log_dir / "client.log", std::ios::app);
    auto say = [&](const std::string& s) {
        log.push_back(s);
        if (log.size() > 200) log.erase(log.begin());
        if (logfile) { logfile << s << '\n'; logfile.flush(); }
    };
    auto trace = [&](const std::string& s) { if (logfile) { logfile << "# " << s << '\n'; logfile.flush(); } };  // diagnostics, log file only
#ifndef __EMSCRIPTEN__
    // Updates (docs/updates.md): offered on the home screen only. Nothing in a development build (no version).
    namespace up = iraklia::update;
    up::Session updates(auto_join ? "" : IRAKLIA_VERSION, install_dir, iraklia::state_dir());
    updates.check();
    if (updates.previous() == up::Session::Previous::updated)
        toasts.push(iraklia::Toast::Kind::info, trf("Iraklia est à jour : version {}.", {IRAKLIA_VERSION}), 8.f);
    if (updates.previous() == up::Session::Previous::failed)
        toasts.push(iraklia::Toast::Kind::error, tr("La mise à jour n'a pas abouti : le jeu est resté comme avant."), 12.f);
    const auto update_error = [](up::Code c) {
        switch (c) {
            case up::Code::network: return tr("Téléchargement impossible : vérifiez votre connexion.");
            case up::Code::release: return tr("Cette version n'est pas disponible pour votre système.");
            case up::Code::checksum:
            case up::Code::archive: return tr("Le fichier reçu est abîmé : il n'a pas été installé.");
            case up::Code::write: return tr("Le dossier du jeu n'a pas pu être modifié.");
            case up::Code::cancelled: return tr("Mise à jour annulée.");
            case up::Code::refused: return tr("Windows n'a pas donné l'autorisation : rien n'a changé.");
            case up::Code::busy: return tr("Iraklia est ouvert dans une autre fenêtre : fermez-la d'abord.");
            case up::Code::updater:
            case up::Code::none: break;
        }
        return tr("Le programme de mise à jour ne répond pas.");
    };
#endif
    // Net event texts compared as tokens ("connecté"...): also accepted translated (net.cpp may translate them).
    const auto net_is = [](const std::string& text, const char* fr) { return text == fr || text == i18n::tr(std::string(fr)); };
    // Refusal of a click on the board: visible on the hex (no longer only in the log).
    auto refuse = [&](iraklia::Hex h, const std::string& s) {
        bad_click = {h, s, 0.f};
        audio.play("ui_refuse");
        say(s);
    };
    // Readable log: server events in French; the raw JSON stays in client.log.
    auto describe_event = [&](const json& ev) -> std::string {
        const std::string t = ev.value("_", "");
        const auto who = [&](int p) { return pseudo(p) + (p == seat ? tr(" (vous)") : ""); };
        const int pl = ev.value("player", 0);
        const auto unit = [](const std::string& u, int n) {
            if (u == "fleet") return tr(n > 1 ? "flottes" : "flotte");
            if (u == "troop") return tr(n > 1 ? "troupes" : "troupe");
            if (u == "priest") return tr(n > 1 ? "prêtres" : "prêtre");
            return tr(n > 1 ? "philosophes" : "philosophe");
        };
        const auto n_of = [&](const char* k) { return i18n::num(ev.value(k, 0)); };
        if (t == "CycleStarted") return trf("=== Cycle {} ===", {n_of("cycle")});
        if (t == "BidPlaced") return trf("{} mise {} sur {}", {who(pl), n_of("amount"), god_label(ev.value("god", ""))});
        if (t == "BidDisplaced") return trf("  la mise sur {0} de {1} est dépassée", {god_label(ev.value("god", "")), who(pl)});
        if (t == "OfferingsPaid") return tr("Offrandes payées.");
        if (t == "ActionsStarted") return tr("Les dieux agissent.");
        if (t == "IncomeReceived") return trf("{} touche {} PO", {who(pl), n_of("amount")});
        if (t == "ApolloIncome") return trf("{} reçoit {} PO d'Apollon", {who(pl), n_of("amount")});
        if (t == "Recruited") return trf("{} recrute {} {}", {who(pl), n_of("count"), unit(ev.value("unit", ""), ev.value("count", 0))});
        if (t == "Built") return trf("{} construit {} sur l'île {}", {who(pl), ev.value("building", ""), n_of("island")});
        if (t == "MetropolisCreated") return trf("{} fonde une Métropole sur l'île {} !", {who(pl), n_of("island")});
        if (t == "FleetsMoved") return trf("{} déplace ses flottes", {who(pl)});
        if (t == "TroopsMoved") return trf("{} envoie {} troupe(s) de l'île {} vers l'île {}", {who(pl), n_of("count"), n_of("origin"), n_of("destination")});
        if (t == "IslandCaptured") return trf("{} prend l'île {}", {who(pl), n_of("island")});
        if (t == "BattleStarted") return trf("COMBAT : {} attaque {}", {who(ev.value("attacker", 0)), who(ev.value("defender", 0))});
        if (t == "AssaultResolved") return trf("  assaut : dés {} contre {}, reste {} contre {}", {n_of("attacker_roll"), n_of("defender_roll"), n_of("attackers_left"), n_of("defenders_left")});
        if (t == "BattleEnded") {
            const auto w = ev.find("winner");
            return (w != ev.end() && w->is_number()) ? trf("Combat terminé : victoire de {}", {who(w->get<int>())}) : std::string(tr("Combat terminé : personne ne l'emporte"));
        }
        if (t == "RetreatOffered") return trf("  retraite possible pour {}", {who(pl)});
        if (t == "CreatureBought") return trf("{} achète {} ({} PO)", {who(pl), iraklia::creature_name(ev.value("creature", "")), n_of("cost")});
        if (t == "CreatureEffect") {
            const std::string creature = ev.value("creature", ""), detail = ev.value("detail", "");
            if (creature == "griffin" && i18n::lang() == i18n::Lang::fr)
                if (const auto g = griffin_theft(detail))
                    return who(pl) + " : le Griffon vole " + std::to_string((*g)[0]) + " PO à " + who((*g)[1]) + ", qui garde " + std::to_string((*g)[2]) + " PO";
            if (creature == "griffin" && i18n::lang() == i18n::Lang::en && ev.contains("args") && ev["args"].is_object()) {
                const json& a = ev["args"];
                const int gold = a.value("gold", 0), fortune = a.value("fortune", 0);
                return trf("{} : le Griffon vole {} PO à {}, qui garde {} PO", {who(pl), i18n::num(gold), who(a.value("player", 0)), i18n::num(fortune - gold)});
            }
            const std::string effect = effect_text(ev);
            return who(pl) + tr(" : ") + iraklia::creature_name(creature) + (effect.empty() ? "" : " — " + effect);
        }
        if (t == "TrackReplaced") return trf("{} remplace {} par {}", {who(pl), iraklia::creature_name(ev.value("discarded", "")), iraklia::creature_name(ev.value("drawn", ""))});
        if (t == "TurnEnded") return trf("{} termine son tour", {who(pl)});
        if (t == "TurnRewound") {
            const int n = ev.value("undone", 0);
            if (ev.value("all", false)) return trf(n > 1 ? "RETOUR EN ARRIÈRE : {} recommence son tour ({} coups)" : "RETOUR EN ARRIÈRE : {} recommence son tour ({} coup)", {who(pl), i18n::num(n)});
            return trf(n > 1 ? "RETOUR EN ARRIÈRE : {} annule ({} coups)" : "RETOUR EN ARRIÈRE : {} annule ({} coup)", {who(pl), i18n::num(n)});
        }
        if (t == "GameWon") return tr("VICTOIRE !");
        return t;
    };
    // Left panel and log (F1): closed at start (the home screen, settings and Escape menu replace them).
    bool panel_open = show_panels && !hide_panels, log_open = panel_open;
    // Outside a game (home screen), neither panel nor log: the home screen and the slideshow take the screen.
    auto panel_w = [&] { return panel_open && view ? kPanelW : 0.f; };
    auto log_h = [&] { return log_open && view ? kLogH : 0.f; };
    // +16 px since creature cards got bigger: the draw pile widens to keep the card-back format
    auto track_w = [&] { return std::clamp(static_cast<float>(window.getSize().x) * 0.30f + 16.f, kTrackMin, 696.f); };
    auto refit = [&] {
        if (!board) return;
        const auto size = sf::Vector2f(window.getSize());
        layout = iraklia::HexLayout::fit(*board, {size.x - panel_w() - track_w(), size.y - log_h() - kEndBar}, 64.f);
        layout.origin.x += panel_w() + track_w();  // the board takes the area right of the panel
    };
    auto track_area = [&] {
        return sf::FloatRect({panel_w(), 0.f}, {track_w(), static_cast<float>(window.getSize().y) - log_h()});
    };
    auto my_bid = [&] { return view && view->phase == "offerings" && view->bidder() == seat; };
    std::optional<iraklia::TrackHit> track_hover;
    std::optional<std::string> plus10_god;  // god whose `+10` box is armed
    int plus_tens = 1;                      // number of armed tens (one more click on `+10`: +10)
    auto send_now = [&](const json& a) {
        say("-> " + a.dump());
        awaiting_reply = true;
        net.send(proto::ActionMsg{a});
    };
    // Attacking an opponent's last island (Ares, Pegasus, Chimera as Pegasus): ask for confirmation
    // before sending (docs/derniere-ile.md: the game ends, actions may be forced, no more
    // battles until the end of the turn).
    std::optional<json> last_island_attack;
    bool open_last_island = false;
    auto last_island_target = [&](const json& a) -> int {
        if (!view || !view->rules.last_island_proof) return 0;  // rules before 1.0.4: no proof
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
    // True if the action was sent; false if it is waiting for the last-island confirmation.
    auto send_action = [&](const json& a) {
        if (last_island_target(a) != 0) {
            last_island_attack = a;
            open_last_island = true;
            return false;
        }
        send_now(a);
        return true;
    };
    // Islands where the Metropolis can go: ours without a Metropolis, otherwise any of ours.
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
    // Basic buildings of each type (island, slot), including the one just placed: candidates for removal.
    auto metro_candidates = [&]() {
        std::map<std::string, std::vector<std::pair<int, int>>> cand;
        if (!view || metro.philosopher) return cand;
        for (const auto& [i2, owner] : view->island_owner) {
            if (owner != seat) continue;
            const auto bs = view->buildings.find(i2);
            if (bs == view->buildings.end()) continue;
            for (std::size_t sl = 0; sl < bs->second.size(); ++sl) {
                if (metro.cyclops && i2 == metro.island && static_cast<int>(sl) == metro.slot) continue;  // replaced
                if (bs->second[sl] && *bs->second[sl] != "metropolis") cand[*bs->second[sl]].emplace_back(i2, static_cast<int>(sl));
            }
        }
        if (!metro.conquest) cand[metro.kind].emplace_back(metro.island, metro.slot);  // the building being placed
        return cand;
    };
    // Shared reserves (18 Priests, 17 Philosophers: the core's Material): nothing left to recruit once empty.
    auto priests_left = [&]() {
        int used = 0;
        if (view) for (const auto& pl : view->players) used += pl.priests;
        return 18 - used;
    };
    // Zeus / Athena: one more unit (4 gold). The 4th philosopher becomes a Metropolis: choose the island first.
    auto recruit_mind = [&](const std::string& god) {
        if (!view) return;
        if (god == "zeus") send_action(act::recruit_priests(seat, 1));
        else if (god == "athena") {
            const auto me = view->player(seat);
            if (me && me->philosophers + 1 >= 4) { metro = {}; metro.active = true; metro.philosopher = true; }
            else send_action(act::recruit_philosophers(seat, 1, {}));
        }
    };
    // Price of a track slot after Temple discounts (mirrors creatures.creature_cost).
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
    // Kraken: can we still pay for one more step (1 gold) on top of the card and the steps already drawn?
    constexpr std::size_t kKrakenMaxPath = 16;  // the core rejects a longer path (KrakenEffect::path, `chemin du Kraken trop long`)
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
        // waiting for confirmation (last island): keep the selection, in case the player cancels
        if (send_action(act::buy_creature(seat, pending.slot, std::move(effect_json)))) pending = {};
    };
    // Figurine placed on an island that already has one: both will cancel out (unless the variant is on). Warn
    // before sending the purchase.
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
        figurine_confirm_text = trf("{} et {} s'annuleront sur l'île {} :\nles deux cartes iront à la défausse, sans effet.",
                                    {iraklia::creature_name(mine), iraklia::creature_name(other), i18n::num(island)});
        open_figurine_confirm = true;
    };
    static constexpr int kNx[6] = {1, -1, 0, 0, 1, -1}, kNy[6] = {0, 0, 1, -1, 1, -1};
    // Two adjacent sea hexes.
    auto sea_adjacent = [&](iraklia::Hex a, iraklia::Hex b) {
        const auto* t = board ? board->tile_at(b) : nullptr;
        if (!t || t->land) return false;
        for (int i = 0; i < 6; ++i)
            if (iraklia::Hex{a.x + kNx[i], a.y + kNy[i]} == b) return true;
        return false;
    };
    // Zephyr: board fleets once the planned steps are played (a step into an opponent's hex starts a battle:
    // its ships leave their hex without arriving).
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
    // Hexes no fleet passes through: the Kraken and, unless the variant is on, a Polyphemus's shore.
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
    // Single-move Zephyr variant: hexes reachable from the chosen hex, at most 10 hexes
    // away (shortest path; an enemy fleet stops the movement, we attack it).
    auto zephyr_jump_reach = [&]() {
        std::map<iraklia::Hex, iraklia::Path> out;
        if (!view || !board || !pending.zep_sel) return out;
        std::set<iraklia::Hex> enemies;
        for (const auto& [pos, f] : view->fleets) if (f.first != seat && f.second > 0) enemies.insert(pos);
        return iraklia::reachable_in(*board, *pending.zep_sel, 10, enemies, fleet_walls(*view));
    };
    // No more steps possible: all 10 are planned (variant: the move is planned), or the last one starts a battle.
    auto zephyr_closed = [&]() {
        if (pending.zep_hops.size() >= (view && view->rules.zephyr_jump ? 1U : 10U)) return true;
        if (pending.zep_hops.empty() || !view) return false;
        const auto f = view->fleets.find(pending.zep_hops.back().to);
        return f != view->fleets.end() && f->second.first != seat && f->second.second > 0;
    };
    // Polyphemus: the player pushes back each shore fleet themselves, in the order they choose, to
    // an adjacent hex off the shores, without Kraken or a fleet of another colour; a fleet that has
    // nowhere to go is destroyed. The server checks again.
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
    // Choosing the island: prepares the fleets to push back; returns false if there is nothing to choose.
    auto polyphemus_start = [&](int island) {
        pending.poly_fleets.clear(); pending.poly_shore.clear(); pending.poly_todo.clear();
        pending.poly_pushes.clear(); pending.poly_sel.reset();
        if (!view || !board) return false;
        const auto clash = std::find_if(view->figurines.begin(), view->figurines.end(), [&](const auto& f) { return f.island == island; });
        if (clash != view->figurines.end() && !view->rules.figurines_coexist) return false;  // two figurines on one island cancel out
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
    // Pushes `origin` to `dest` (none: the fleet is destroyed).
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
    // A board click while summoning a creature.
    auto pending_click = [&](iraklia::Hex h) {
        if (!view || !board) return;
        const auto* t = board->tile_at(h);
        const int isl = t && t->land ? t->island : 0;
        const std::string& id = pending.id;
        if (id == "sphinx") {  // click on one of your fleets or armies: one more unit to sell back (back to 0 after the maximum)
            if (const auto f = view->fleets.find(h); f != view->fleets.end() && f->second.first == seat) {
                int& n = pending.sph_fleets[h];
                n = n >= f->second.second ? 0 : n + 1;
            } else if (const auto trp = view->troops.find(isl); isl && trp != view->troops.end() && trp->second.first == seat) {
                int& n = pending.sph_troops[isl];
                n = n >= trp->second.second ? 0 : n + 1;
            } else say(tr("Sphinx : cliquez une de vos flottes ou armées pour la revendre (ou saisissez les nombres)."));
        } else if (id == "harpy") {
            // One of your troops only if there is no targetable enemy troop (outside Chiron's island).
            const auto protected_island = [&](int i) {
                for (const auto& f : view->figurines) if (f.creature == "chiron" && f.island == i) return true;
                return false;
            };
            bool enemy = false;
            for (const auto& [i, stack] : view->troops) enemy = enemy || (stack.first != seat && stack.second > 0 && !protected_island(i));
            const auto trp = view->troops.find(isl);
            if (isl && trp != view->troops.end() && trp->second.second > 0 && (trp->second.first != seat || !enemy)) buy(act::harpy_effect(isl));
            else say(enemy ? tr("Harpie : cliquez une île où un adversaire a des troupes.")
                           : tr("Harpie : aucune troupe adverse, cliquez une de vos îles (l'effet est obligatoire)."));
        } else if (id == "giant") {
            if (isl) { pending.island_a = isl; pending.step = 1; } else say(tr("Géant : cliquez une île."));
        } else if (id == "minotaur" || id == "medusa" || id == "chiron") {
            if (isl) buy_figurine(isl, act::figurine_effect(id, isl)); else say(tr("Cliquez l'île où poser la figurine."));

        } else if (id == "pegasus") {
            const auto trp = view->troops.find(isl);
            if (pending.step == 0) {
                if (isl && trp != view->troops.end() && trp->second.first == seat) { pending.island_a = isl; pending.step = 1; }
                else say(tr("Pégase : cliquez d'abord une île où vous avez des troupes."));
            } else if (isl && isl != pending.island_a) {
                pending.island_b = isl;
                pending.step = 2;
                // by default the whole army goes (the number can still be changed before confirming)
                const auto from = view->troops.find(pending.island_a);
                pending.count = from != view->troops.end() ? std::max(1, from->second.second) : 1;
            }
            else say(tr("Pégase : cliquez l'île d'arrivée."));
        } else if (id == "siren") {
            const auto f = view->fleets.find(h);
            int mine = 0;
            for (const auto& [cell, fl] : view->fleets) if (fl.first == seat) mine += fl.second;
            if (pending.step == 1) {  // empty reserve: we must take back one of our ships elsewhere
                if (f != view->fleets.end() && f->second.first == seat) buy(act::siren_effect(pending.syl_origin, h));
                else say(tr("Sirène : cliquez une de vos flottes, dont un navire retournera en réserve."));
            } else if (f != view->fleets.end() && f->second.first != seat) {
                if (mine >= 8) { pending.syl_origin = h; pending.step = 1; }
                else buy(act::siren_effect(h));
            } else say(tr("Sirène : cliquez une flotte adverse isolée."));
        } else if (id == "kraken") {
            bool adjacent = false;
            if (pending.syl_has_origin)
                for (int i = 0; i < 6; ++i) adjacent = adjacent || iraklia::Hex{pending.syl_pos.x + kNx[i], pending.syl_pos.y + kNy[i]} == h;
            if (!t || t->land) refuse(h, tr("Le Kraken va en mer : cliquez une case de mer."));
            else if (!pending.syl_has_origin) { pending.syl_has_origin = true; pending.syl_origin = pending.syl_pos = h; }
            else if (adjacent && !kraken_can_step()) refuse(h, pending.syl_steps.size() >= kKrakenMaxPath ? tr("Le Kraken avance de 16 cases au plus : « Plonger ici » pour finir.")
                                                                                                : tr("Plus assez d'or pour avancer : « Plonger ici » pour finir."));
            else if (adjacent) { pending.syl_steps.push_back({h, 0, 0}); pending.syl_pos = h; }
            else refuse(h, tr("Cliquez une case voisine (en vert) pour avancer d'une case (1 PO)."));
        } else if (id == "cyclops") {
            if (isl && view->island_owner.count(isl) && view->island_owner.at(isl) == seat) { pending.island_a = isl; pending.step = 1; }
            else say(tr("Cyclope : cliquez une de vos îles."));
        } else if (id == "polyphemus") {
            if (pending.step == 0) {
                if (!isl) refuse(h, tr("Cliquez l'île où poser Polyphème."));
                else if (!polyphemus_start(isl)) buy_figurine(isl, act::polyphemus_effect(isl, {}));  // cancelled, or no fleet to push back
                else { pending.island_a = isl; pending.step = 1; }
            } else if (pending.poly_todo.count(h)) {  // a shore fleet: take hold of it
                if (poly_options(h).empty()) {
                    polyphemus_push(h, std::nullopt);
                    say(tr("Cette flotte n'a nulle part où aller : elle est détruite."));
                } else pending.poly_sel = h;
            } else if (pending.poly_sel) {
                const auto opts = poly_options(*pending.poly_sel);
                if (std::find(opts.begin(), opts.end(), h) != opts.end()) polyphemus_push(*pending.poly_sel, h);
                else refuse(h, tr("Cliquez une case proposée (en vert) pour cette flotte."));
            } else refuse(h, tr("Cliquez une flotte du rivage à repousser (en jaune)."));
            if (pending.step == 1 && pending.poly_todo.empty()) buy(act::polyphemus_effect(pending.island_a, pending.poly_pushes));
        } else if (id == "sylph") {
            // Zephyr: pick a hex where we have ships (after the steps already planned), then an adjacent
            // hex; each click adds a one-hex step and the selection follows the ships.
            const auto fleets = zephyr_fleets();
            const auto here = fleets.find(h);
            const bool mine = here != fleets.end() && here->second.first == seat && here->second.second > 0;
            if (view->rules.zephyr_jump) {  // variant: a single move, up to 10 hexes
                if (zephyr_closed()) say(tr("Zéphyr : le déplacement est prévu. Appelez le Zéphyr ou annulez le déplacement."));
                else if (pending.zep_sel && h == *pending.zep_sel) pending.zep_sel.reset();
                else if (pending.zep_sel && zephyr_jump_reach().count(h)) {
                    const auto from = fleets.find(*pending.zep_sel);
                    const int have = from == fleets.end() ? 0 : from->second.second;
                    pending.zep_hops.push_back({*pending.zep_sel, h, std::clamp(pending.zep_count, 1, std::max(1, have))});
                } else if (mine) { pending.zep_sel = h; pending.zep_count = here->second.second; }
                else say(pending.zep_sel ? tr("Zéphyr : cette case est hors de portée (10 cases, sans traverser d'adversaire, de Kraken ni de rivage interdit).")
                                         : tr("Zéphyr : cliquez une case où vous avez des navires."));
            } else if (zephyr_closed()) say(tr("Zéphyr : les 10 pas sont prévus, ou un combat clôt le déplacement. Appelez ou annulez le dernier pas."));
            else if (pending.zep_sel && h != *pending.zep_sel && sea_adjacent(*pending.zep_sel, h)) {
                if (fleet_walls(*view).count(h)) say(tr("Zéphyr : case interdite (Kraken, ou rivage d'un Polyphème)."));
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
            else say(pending.zep_sel ? tr("Zéphyr : cliquez une case voisine, ou une autre case où vous avez des navires.")
                                     : tr("Zéphyr : cliquez une case où vous avez des navires."));
        } else if (id == "satyr" && pending.step == 1) {
            if (isl && view->island_owner.count(isl) && view->island_owner.at(isl) == seat) buy(act::satyr_effect(pending.target, isl));
            else say(tr("Cliquez une de vos îles pour la Métropole."));
        }
    };
    auto reset_input = [&] { plus10_god.reset(); };
    auto clear_selection = [&] { sel_hex.reset(); sel_island = 0; fleet_origin.reset(); troop_origin.reset(); };
    // Turn undo (docs/annulation.md): only during one's god turn, if there is a move left to undo.
    auto can_undo = [&] {
        return view && view->phase == "actions" && view->actor() == seat && view->undo > 0 && !awaiting_reply;
    };
    auto request_undo = [&](bool all) {
        if (!can_undo()) return;
        say(all ? tr("-> recommencer le tour") : tr("-> annuler le dernier coup"));
        awaiting_reply = true;
        net.send(proto::Undo{all});
    };

    // Overlay gallery: the discard pile (click on its stack), or the Chimera's choice.
    // Empty discard pile: no gallery, the summon panel offers buying without effect.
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

    // Fullscreen: a borderless window the size of the chosen monitor (F1 menu; by default the one the
    // window is on), without changing the resolution. F11 or the menu checkbox request it; the window is
    // recreated at the top of the next loop, outside any ImGui frame. The ImGui context is kept (open
    // sections, windows): ImGui-SFML finds the window through the `window` object, the same one, and the SFML
    // textures (including the font atlas) survive the recreation, since the OpenGL contexts are shared.
    bool fullscreen = false;
    std::optional<bool> want_fullscreen;
#ifndef __EMSCRIPTEN__  // browser: the window is the page's canvas, its fullscreen is the browser's
    if (prefs.fullscreen && !ui_shot_arg) want_fullscreen = true;  // not during automatic screenshots
#endif
    sf::Vector2i windowed_pos = window.getPosition();
    sf::Vector2u windowed_size = window.getSize();
    // What ImGui-SFML believes: it ignores mouse and keyboard while it thinks the window is unfocused, and
    // only learns it from FocusGained / FocusLost events. A lost event left the interface
    // deaf until the next Alt+Tab; so we resync its state with hasFocus() on every frame.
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
        window_title = "Iraklia";  // new window: title to set again if it is our turn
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
            // Escape: closes the settings if open, otherwise (in game) opens or closes the game menu.
            if (const auto* key = event->getIf<sf::Event::KeyPressed>();
                key && key->code == sf::Keyboard::Key::Escape && !ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
                if (settings_open) settings_open = false;
                else if (view) pause_open = !pause_open;
            }
            if (event->is<sf::Event::FocusLost>()) imgui_focus = false;
            if (event->is<sf::Event::Closed>()) window.close();
            if (const auto* key = event->getIf<sf::Event::KeyPressed>();
                key && key->code == sf::Keyboard::Key::Z && key->control && !key->shift && !ImGui::GetIO().WantTextInput && !undo_key_held) {
                undo_key_held = true;  // a held key does not repeat the undo
                request_undo(false);  // Ctrl+Z: the last move (whole turn: `Recommencer le tour` button)
            }
            if (const auto* up = event->getIf<sf::Event::KeyReleased>(); up && up->code == sf::Keyboard::Key::Z) undo_key_held = false;
            if (const auto* key = event->getIf<sf::Event::KeyPressed>(); key && !ImGui::GetIO().WantTextInput) {
                using K = sf::Keyboard::Key;  // Konami code: a quote about cheating and virtue
                const char c = key->code == K::Up ? 'U' : key->code == K::Down ? 'D' : key->code == K::Left ? 'L'
                             : key->code == K::Right ? 'R' : key->code == K::B ? 'B' : key->code == K::A ? 'A' : '\0';
                if (konami.feed(c))
                    if (const auto* q = quotes.draw("virtue", sound_rng))
                        toasts.push(iraklia::Toast::Kind::info, iraklia::quote_text(tr("Code Konami : à Iraklia, on ne triche pas."), *q), 14.f);
            }
            if (const auto* key = event->getIf<sf::Event::KeyPressed>();
                key && key->code == sf::Keyboard::Key::H && !key->control && !key->alt && !key->system &&
                !ImGui::GetIO().WantTextInput && view) {
                show_history = !show_history;  // H: announcement history
            }
            if (const auto* key = event->getIf<sf::Event::KeyPressed>(); key && key->code == sf::Keyboard::Key::F1) {
                panel_open = log_open = !panel_open;  // F1: left panel and log, together
                refit();
            }
            if (const auto* key = event->getIf<sf::Event::KeyPressed>(); key && key->code == sf::Keyboard::Key::F11) {
                want_fullscreen = !fullscreen;  // fullscreen <-> window, at the start of the next frame
                break;
            }
            if (event->is<sf::Event::Resized>()) {
                window.setView(sf::View(sf::FloatRect({0.f, 0.f}, sf::Vector2f(window.getSize()))));
                refit();
            }
            const auto* click = event->getIf<sf::Event::MouseButtonPressed>();
            // Gallery open: a left click closes it; for the Chimera, it picks a card or cancels the purchase.
            if (click && click->button == sf::Mouse::Button::Left && gallery_open() && !ImGui::GetIO().WantCaptureMouse) {
                const auto cards = gallery_cards();
                const auto hit = iraklia::gallery_hit(sf::Vector2f(window.getSize()), cards.size(), sf::Vector2f(click->position));
                if (chimera_picking()) {
                    if (hit && cards[*hit].enabled) { pending.chimera_pick = cards[*hit].id; pending.id = cards[*hit].id; pending.step = 0; }
                    else if (!hit) { pending = {}; say(tr("Chimère annulée.")); }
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
                // Click on the offerings track: bid on this god at this level.
                if (const auto hit = iraklia::track_hit(*view, track_area(), sf::Vector2f(click->position))) {
                    if (!my_bid()) say(tr("Ce n'est pas à vous de miser."));
                    else if (hit->plus10) {
                        // each click adds ten while it is playable; otherwise disarm
                        const bool again = plus10_god == hit->god;
                        const int tens = again ? plus_tens + 1 : 1;
                        if (iraklia::plus10_available(*view, seat, hit->god, tens)) {
                            plus10_god = hit->god;
                            plus_tens = tens;
                        } else if (again) {
                            plus10_god.reset();
                        } else {
                            say(tr("La case +10 n'est pas utilisable ici (il faut pouvoir payer 11 ou plus)."));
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
                if (retreat_pick) {  // `Fuir`: a click on a destination, elsewhere nothing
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
                else if (!h && !pending.active) {  // click outside the game board (darkened sea): deselect
                    const auto ta = track_area();
                    if (!ta.contains(sf::Vector2f(click->position))) clear_selection();
                }
                else if (h) {
                    sel_hex = h;
                    const auto* t = board->tile_at(*h);
                    sel_island = t && t->land ? t->island : 0;
                    // Selection: one of our fleets, an island where we have troops, otherwise the hex/island.
                    fleet_origin.reset();
                    troop_origin.reset();
                    if (view) {
                        const auto f = view->fleets.find(*h);
                        if (f != view->fleets.end() && f->second.first == seat) fleet_origin = *h;
                        else if (sel_island) {
                            const auto trp = view->troops.find(sel_island);
                            if (trp != view->troops.end() && trp->second.first == seat) troop_origin = sel_island;
                        }
                    }
                }
            }
            // Right click: context menu on the targeted hex.
            if (click && click->button == sf::Mouse::Button::Right && board && view && !ImGui::GetIO().WantCaptureMouse) {
                if (const auto h = layout.from_screen(*board, sf::Vector2f(click->position))) {
                    ctx_hex = h;
                    open_ctx = true;
                }
            }
        }
        // The selection may have disappeared (units moved, destroyed or captured): forget it.
        if (view && fleet_origin) {
            const auto f = view->fleets.find(*fleet_origin);
            if (f == view->fleets.end() || f->second.first != seat) fleet_origin.reset();
        }
        if (view && troop_origin) {
            const auto t = view->troops.find(*troop_origin);
            if (t == view->troops.end() || t->second.first != seat) troop_origin.reset();
        }
        // Displayed reaches: recomputed every frame (cheap).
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
        if (const bool focus = window.hasFocus(); focus != imgui_focus) {  // see imgui_focus
            ImGui::SFML::ProcessEvent(window, focus ? sf::Event(sf::Event::FocusGained{}) : sf::Event(sf::Event::FocusLost{}));
            imgui_focus = focus;
        }
        const sf::Time frame_dt = clock.restart();
        anim_now += frame_dt.asSeconds();
        audio.update(frame_dt.asSeconds());
        hover_cooldown -= frame_dt.asSeconds();
        {  // reminder after 20 s of idling during one's turn (the second signal, never more)
            const bool my_turn = view && ((view->phase == "offerings" && view->bidder() == seat) || (view->phase == "actions" && view->actor() == seat));
            if (my_turn && !reminded && idle_clock.getElapsedTime().asSeconds() > iraklia::snd::kReminderSeconds) {
                audio.play(iraklia::snd::reminder_sound(std::uniform_int_distribution<int>(0, 99)(sound_rng)));
                reminded = true;
            }
        }
        for (const auto& t : toasts.items())  // a toast appearing
            if (t.id > last_toast_id) { last_toast_id = t.id; audio.play("toast_open"); }
        if (pending_narration) {  // the spoken quote starts with its toast (negative age: not shown yet)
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
        if (ui_shot_phase == "combat" && !combat.lines.empty()) flash = {combat.kind, combat.where, kFlashSeconds / 2.f};  // screenshot: zone at its peak

        for (auto& e : net.poll()) {
            if (!e.msg) {
                say(tr(e.text));  // net tokens ("connecté"...) are in the catalog; other texts come translated
                // During the game, a drop (the connection closed, and nothing else: an unreadable message or
                // an error on an open connection is not one) is announced once, then the reconnection
                // logo, and the return once: failed attempts in between make no toast.
                if (in_room && net_is(e.text, "déconnecté")) {
                    if (!connection_lost)
                        toasts.push(iraklia::Toast::Kind::announce, tr("Connexion perdue : reconnexion automatique en cours…"));
                    connection_lost = true;
                    reconnect_clock.restart();
                } else if (in_room && connection_lost && !net_is(e.text, "connecté")) {
                    // failed reconnection attempt: the logo is enough
                } else if (in_room && net_is(e.text, "connecté")) {
                    if (connection_lost) toasts.push(iraklia::Toast::Kind::info, tr("Reconnecté au serveur."));
                    connection_lost = false;
                    // Automatic reconnection: we take our seat back with our token (otherwise the server does not know
                    // which seat to attach the new connection to, and we receive nothing more).
                    if (!join_when_connected && !session_token.empty())
                        net.send(proto::Join{room, name, players, session_token, std::nullopt});
                } else if (!net_is(e.text, "message reçu"))
                    toasts.push(net_is(e.text, "connecté") ? iraklia::Toast::Kind::info : iraklia::Toast::Kind::error,
                                net_is(e.text, "connecté") ? tr("Connecté au serveur.") : net_is(e.text, "déconnecté") ? tr("Déconnecté du serveur.") : e.text);
                if (net_is(e.text, "connecté") && join_when_connected) {
                    join_when_connected = false;
                    // the token only goes to the server that issued it
                    if (join_token && net.url() != iraklia::server_address(saved.url)) {
                        join_token.reset();
                        say(trf("jeton de place non envoyé : ce n'est pas le serveur de votre place ({})", {saved.url}));

                        continue;
                    }
                    net.send(proto::Join{room, name, players, join_token, chosen_rules()});
                }
                continue;
            }
            if (const auto* j = std::get_if<proto::Joined>(&*e.msg)) {
                room_rules = iraklia::RoomRules::from_json(j->rules);
                quotes.reset();  // new (or resumed) game: all quotes come back
                in_room = true; seat = static_cast<int>(j->seat); std::snprintf(raw, sizeof raw, "{\"_\": \"EndTurn\", \"player\": %d}", seat); seats = j->seats; started = j->started;
                session_token = j->token;
                players = static_cast<int>(j->seats.size());
                // The session records the server that actually answered. An automatic join (invitation
                // link, test) does not erase the seat of a game on another server, and
                // only a link (--remember) saves it: test launches do not touch it.
                // --remember wins: this game's seat is recorded, even if another one was.
                const bool keep_other = auto_join && !remember && !saved.token.empty() && iraklia::server_address(saved.url) != net.url();
                if (!keep_other) saved = {net.url(), room, name, j->token};
                if (!auto_join || (remember && !keep_other)) save(saved);
                say(trf("place {} ({})", {i18n::num(seat), player_name(seat)}));
                net.send(proto::GetBoard{players});
            } else if (const auto* l = std::get_if<proto::Lobby>(&*e.msg)) {
                if (in_room && !started && l->started) audio.play("game_start");  // the game starts (not on resume)
                const auto filled = [](const auto& list) { return std::count_if(list.begin(), list.end(), [](const auto& x) { return static_cast<bool>(x); }); };
                if (in_room && !l->started && filled(l->seats) > filled(seats)) audio.play("player_join");  // arrival in the lobby
                seats = l->seats; started = l->started;
                apply_colors(l->colors);
                if (!l->online.empty()) {
                    const bool game_over = view && view->phase == "finished";
                    for (std::size_t i = 0; i < l->online.size() && i < online.size() && !game_over; ++i)
                        if (online[i] && !l->online[i] && static_cast<int>(i) + 1 != seat) {
                            toasts.push(iraklia::Toast::Kind::announce, trf("{} est déconnecté.", {Pseudo(static_cast<int>(i) + 1)}));
                            audio.play("player_leave");
                        } else if (!online[i] && l->online[i] && static_cast<int>(i) + 1 != seat) {
                            toasts.push(iraklia::Toast::Kind::info, trf("{} est de retour.", {Pseudo(static_cast<int>(i) + 1)}));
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
                    const std::optional<iraklia::GameView> prev_view = view;  // bids at the end of bidding (animation)
                    view = iraklia::game_view_from_json(u->state);
                    if (!prev_view) refit();  // the panel and the log come back with the game: the board repositions
                    // Sounds of this update: in sequence, each event after the end of the previous one.
                    std::vector<iraklia::snd::Cue> lot;
                    std::vector<std::pair<std::size_t, sf::Vector2f>> lot_coins;  // animation coin: sound index, start
                    std::vector<std::size_t> lot_gains;  // coins we gain: index of their sound
                    std::vector<std::pair<std::size_t, Loss>> lot_losses;  // coins leaving us: index of their sound
                    std::vector<std::pair<std::size_t, RecapCoin>> lot_recap;  // coins leaving a god's aid
                    std::map<std::string, int> lot_recruited;  // recruits of the turn per god, along the batch
                    bool lot_new_turn = false;                 // a turn ended in this batch: restart from 0
                    std::vector<std::pair<std::size_t, FadingPawn>> lot_pawns;    // pawn shown until the end of its coins
                    std::vector<std::pair<std::size_t, CardShow>> lot_cards;      // card shown: index of the sound where it appears
                    std::optional<std::size_t> chimera_card;                      // the Chimera whose copy we are waiting for (lot_cards)
                    std::optional<std::size_t> flash_cue;                         // dice of the last assault: the battle zone lights up with them
                    std::vector<std::pair<std::size_t, Mover>> lot_movers;        // movement: index of the sound where it starts
                    std::vector<std::pair<std::size_t, KrakenAnim>> lot_krakens;  // Kraken: index of the waves sound
                    std::optional<iraklia::Hex> lot_kraken_at = prev_view ? prev_view->kraken : std::nullopt;  // its hex, along the batch
                    std::uint64_t toast_mark = 0;                                 // the toasts of this batch have a larger id
                    std::vector<BuildingSwap> lot_swaps;  // a building turned into another: only the Cyclops does that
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
                    // Card of a summoned creature: it appears with `at` (its cry, or a silent marker for the Chimera);
                    // a silent pause that "reveals" at the end holds the board and the following sounds until then.
                    const auto show_card = [&](const std::string& creature) {
                        if (creature == "chimera") lot.push_back({"", 0.f, lot.empty() ? iraklia::snd::From::list : iraklia::snd::From::prev_end});
                        lot_cards.push_back({lot.size() - 1, CardShow{creature, "", 0.f}});
                        if (creature == "chimera") chimera_card = lot_cards.size() - 1;
                        lot.push_back({"", creature == "chimera" ? iraklia::snd::kChimeraShow : iraklia::snd::kCardShow,
                                       iraklia::snd::From::prev_start, 1.f, true});
                    };
                    // The Chimera replays `copied`: its cry when the card tears, and the card underneath.
                    const auto chimera_copied = [&](const std::string& copied) {
                        if (!chimera_card || copied.empty() || copied == "chimera") return;
                        auto& [anchor, card] = lot_cards[*chimera_card];
                        card.under = copied;
                        // the cry right after the marker; the following pause starts from it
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
                    const auto signature = [&] {  // god starting its turn
                        if (sound_cursor >= 0 && sound_cursor < static_cast<int>(sound_order.size()))
                            add_sounds({{iraklia::snd::god_signature(sound_order[static_cast<std::size_t>(sound_cursor)].second)}});
                    };
                    bool reshuffled = false;
                    if (was_draw >= 0 && view->creature_draw > was_draw && view->creature_discard.size() < was_discard) {
                        shuffling = true;  // the discard pile went back into the draw pile (Chimera); start set on its sound
                        shuffle_at = anim_now;
                        reshuffled = true;
                    }
                    const bool shuffled_now = reshuffled;  // (reshuffled is reset to false once announced)
                    // Story of a creature purchase: the purchase, then what it did (effects, moves, captures),
                    // in a single 10 s toast, illustrated on hover (card, islands and hexes on the board).
                    struct Story {
                        int player = 0, cost = 0;
                        std::string creature, copied;
                        std::vector<std::string> lines;
                        std::vector<int> islands;
                        std::vector<std::array<int, 2>> cells;
                        bool cancel_announced = false;  // FigurinesCancelled received (1.0.4 server)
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
                        std::string text = story->player == seat
                                               ? trf("Vous achetez {} ({} PO)", {iraklia::creature_name(story->creature), i18n::num(story->cost)})
                                               : trf("{} achète {} ({} PO)", {Pseudo(story->player), iraklia::creature_name(story->creature), i18n::num(story->cost)});
                        if (story->creature == "chimera")
                            text += story->copied.empty() ? std::string(".") : trf(" et copie {}.", {iraklia::creature_name(story->copied)});
                        else text += ".";
                        for (const auto& l : story->lines) text += "\n" + l;
                        if (story->creature == "chimera" && reshuffled) {
                            text += trf("\nLa défausse est remélangée dans la pioche ({} cartes).", {i18n::num(view->creature_draw)});
                            reshuffled = false;  // announced here, no separate toast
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
                    // The toasts of this update form a group: going back greys them out.
                    if (!u->events.empty()) toasts.begin_group();
                    for (const auto& ev : u->events) {
                        if (logfile) logfile << ev.dump() << '\n';
                        log.push_back(describe_event(ev));
                        if (log.size() > 200) log.erase(log.begin());
                        const std::string type = ev.value("_", "");
                        if (type == "TurnRewound") {  // the sounds of undone moves that have not played yet go silent
                            audio.cancel_pending();
                            lot.clear(); lot_coins.clear(); lot_gains.clear(); lot_losses.clear(); lot_pawns.clear(); lot_cards.clear(); chimera_card.reset(); lot_movers.clear(); lot_krakens.clear();
                            flying_coins.clear(); incoming_coins.clear(); lost_coins.clear(); recap_coins.clear(); recruit_marks.clear(); building_swaps.clear(); fading_pawns.clear(); card_shows.clear(); movers.clear(); kraken_anims.clear();
                            held_steps.clear();
                            lot_recap.clear(); lot_recruited.clear(); lot_new_turn = false; flash_cue.reset();
                            // battle markers in the erased batch: the scene and its dice show without waiting
                            combat.appear_cue = -1;
                            if (combat.appear_at > 1e8f) combat.appear_at = anim_now;
                            for (auto& l : combat.lines) l.cue = -1;
                        }
                        if (type == "BidPlaced") lot_bids[ev.value("god", "")] = {ev.value("player", 0), ev.value("amount", 0)};
                        if (type == "OfferingsPaid" && prev_view) {
                            // End-of-bidding animation: god by god (track order), the coins of each offering.
                            std::map<int, int> paid;
                            for (const auto& pay : ev.value("payments", json::array()))
                                if (pay.is_array() && pay.size() == 2) paid[pay[0].get<int>()] = pay[1].get<int>();
                            iraklia::GameView at_bids = *prev_view;
                            at_bids.bids = lot_bids;
                            // What each bid costs: the player's payment split among their gods (2-player games).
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
                        // The Chimera replays a creature: which one, judging from what it does (like the toast's story).
                        if (sound_ctx.creature == "chimera") {
                            std::string copied;
                            if (type == "CreatureEffect" && ev.value("creature", "") != "chimera") copied = ev.value("creature", "");
                            else if (type == "TroopsMoved") copied = "pegasus";
                            else if (type == "FleetsMoved") copied = "sylph";
                            else if (type == "Built" || type == "MetropolisCreated") copied = "cyclops";
                            if (!copied.empty()) {
                                chimera_copied(copied);
                                sound_ctx.creature = copied;  // Pegasus, Zephyr: their movement stays silent
                            }
                        }
                        const std::size_t before_sounds = lot.size();
                        add_sounds(iraklia::snd::event_sounds(ev, sound_ctx));
                        {   // our gains: each chime is a coin entering our reserve
                            const std::string cr = ev.value("creature", "");
                            const bool gain = ev.value("player", 0) == seat &&
                                              (type == "IncomeReceived" || type == "ApolloIncome" ||
                                               (type == "CreatureEffect" && (cr == "griffin" || cr == "fates" || cr == "sphinx")));
                            if (gain)
                                for (std::size_t k = before_sounds; k < lot.size(); ++k)
                                    if (lot[k].id == "coin") lot_gains.push_back(k);
                            // another player's Griffin robs us: each coin leaves our reserve on its chime
                            if (type == "CreatureEffect" && cr == "griffin" && ev.value("player", 0) != seat)
                                if (const auto g = griffin_theft(ev.value("detail", "")); g && (*g)[1] == seat)
                                    for (std::size_t k = before_sounds; k < lot.size(); ++k)
                                        if (lot[k].id == "coin") lot_losses.emplace_back(k, Loss::stolen);
                            // our purchases: a coin leaves the reserve on each chime (a recruitment: from the god's aid,
                            // drawn below; here only the counter)
                            if (ev.value("player", 0) == seat && (type == "Recruited" || type == "Built" || type == "CreatureBought"))
                                for (std::size_t k = before_sounds; k < lot.size(); ++k)
                                    if (lot[k].id == "coin") lot_losses.emplace_back(k, type == "Recruited" ? Loss::offering : Loss::spent);
                            if (type == "TurnEnded") { lot_recruited.clear(); lot_new_turn = true; }
                            if (type == "Recruited" && (prev_view || view)) {  // price coins, from the god's aid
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
                                    if (k.route.back() != k.to) k.route.clear();  // inconsistent path: the old glide
                                    else k.glide = iraklia::snd::kraken_glide(ev);
                                }
                                lot_krakens.push_back({before_sounds, k});
                                lot_kraken_at = k.to;
                            }
                        }
                        if ((type == "FleetsMoved" || type == "TroopsMoved") && board) {
                            // The movement starts with its sound (or a silent marker: Pegasus, Zephyr); the rest waits for the arrival.
                            Mover mv;
                            mv.player = ev.value("player", 0);
                            if (type == "FleetsMoved") {
                                const auto hex = [](const json& j) { return iraklia::Hex{j.at(0).get<int>(), j.at(1).get<int>()}; };
                                if (ev.contains("origin") && ev["origin"].is_array()) mv.path.push_back(hex(ev["origin"]));
                                for (const auto& c : ev.value("path", json::array())) if (c.is_array() && c.size() == 2) mv.path.push_back(hex(c));
                                // how many ships: what is missing at the start (the server does not say)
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
                                // Does this step take over the fleet the previous step just brought here? Then the same fleet
                                // (same number of ships), with no pause or ghost at the junction.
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
                                lot.push_back({"", mv.duration, iraklia::snd::From::prev_start, 1.f, true});  // arrival: the board follows
                            }
                        }
                        if (type == "Recruited" && prefs.quotes && ev.value("player", 0) == seat) {  // our purchases only
                            const std::string unit = ev.value("unit", "");
                            if (unit == "priest" || unit == "philosopher")
                                if (const auto* q = quotes.draw(unit, sound_rng)) {
                                    auto& t = toasts.push(iraklia::Toast::Kind::info, iraklia::quote_toast(unit, ev.value("count", 1), *q), 10.f);
                                    t.cycle = view->cycle;
                                    if (!q->voice.empty() && !sounds_dir.empty() && !audio.narrating())  // never two at once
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
                        if (type == "TurnEnded" && ev.value("player", 0) == seat) clear_selection();  // end of my turn: no more selection
                        if (type == "TurnRewound") {
                            // Turn undo: the received state is the one before the undone moves. We forget
                            // what depended on them (selection, input, animations, displayed battle) and say so.
                            flush_story();
                            const int pl = ev.value("player", 0), n = ev.value("undone", 0);
                            // Zeus's or Athena's free pawn, recruited automatically at the start of the turn: if it was just
                            // undone, it comes right back (it is part of the turn, it is not lost to one Ctrl+Z too many).
                            if (pl == seat) auto_recruit_key = -1;
                            toasts.mark_undone(static_cast<std::size_t>(std::max(n, 0)));
                            clear_selection();
                            reset_input();
                            pending = {};
                            figurine_confirm.reset();
                            shuffling = false;
                            combat = {};
                            const bool all = ev.value("all", false), many = n > 1;
                            const std::string nn = i18n::num(n);
                            const std::string text =
                                pl == seat ? (all ? trf(many ? "Retour en arrière : vous recommencez votre tour ({} coups annulés)." : "Retour en arrière : vous recommencez votre tour ({} coup annulé).", {nn})
                                                  : std::string(tr("Retour en arrière : votre dernier coup est annulé.")))
                                           : all ? trf(many ? "Retour en arrière : {} recommence son tour ({} coups)." : "Retour en arrière : {} recommence son tour ({} coup).", {Pseudo(pl), nn})
                                                 : trf(many ? "Retour en arrière : {} annule ({} coups)." : "Retour en arrière : {} annule ({} coup).", {Pseudo(pl), nn});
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
                            if (type == "FigurinesCancelled") {  // two figurines on one island: both cards to the discard pile
                                const int isl = ev.value("island", 0);
                                if (isl && std::ranges::find(story->islands, isl) == story->islands.end()) story->islands.push_back(isl);
                                story->lines.push_back(trf("{} et {} s'annulent sur l'île {} : les deux cartes vont à la défausse.",
                                                           {iraklia::creature_name(ev.value("placed", "")), iraklia::creature_name(ev.value("removed", "")), i18n::num(isl)}));
                                story->cancel_announced = true;
                            } else if (type == "CreatureEffect") {
                                if (story->creature == "chimera" && story->copied.empty() && creature != "chimera") story->copied = creature;
                                const std::string detail = ev.value("detail", "");
                                if (const auto isl = number_after(detail, "île ")) story->islands.push_back(*isl);
                                if (const auto x = number_after(detail, "Hex(x=")) if (const auto y = number_after(detail, ", y=")) story->cells.push_back({*x, *y});
                                const bool figurine = creature == "minotaur" || creature == "medusa" || creature == "chiron" || creature == "polyphemus";
                                // Two figurines on the same island cancel out: the one placed does not stay, the one already there disappears.
                                std::optional<int> isl = number_after(detail, "île ");
                                const bool stays = isl && std::ranges::any_of(view->figurines, [&](const iraklia::Figurine& f) { return f.creature == creature && f.island == *isl; });
                                if (figurine && story->cancel_announced) {
                                    // already announced by FigurinesCancelled
                                } else if (figurine && !stays) {  // server before 1.0.4: deduce it from the state
                                    std::string other;
                                    for (const auto& f : was_figurines) {
                                        const bool gone = std::ranges::none_of(view->figurines, [&](const iraklia::Figurine& g) { return g.creature == f.creature && g.island == f.island; });
                                        if (gone && (!isl || f.island == *isl)) { other = f.creature; isl = f.island; break; }
                                    }
                                    if (isl && std::ranges::find(story->islands, *isl) == story->islands.end()) story->islands.push_back(*isl);
                                    const std::string name_a = iraklia::creature_name(creature), name_b = other.empty() ? std::string() : iraklia::creature_name(other);
                                    if (isl) story->lines.push_back(other.empty() ? trf("{} s'annulent sur l'île {} : les deux cartes vont à la défausse.", {name_a, i18n::num(*isl)})
                                                                                  : trf("{} et {} s'annulent sur l'île {} : les deux cartes vont à la défausse.", {name_a, name_b, i18n::num(*isl)}));
                                    else story->lines.push_back(other.empty() ? trf("{} s'annulent : les deux cartes vont à la défausse.", {name_a})
                                                                              : trf("{} et {} s'annulent : les deux cartes vont à la défausse.", {name_a, name_b}));
                                } else if (creature == "griffin") {
                                    story->lines.push_back(log.back());
                                } else {
                                    const std::string effect = effect_text(ev);
                                    story->lines.push_back(iraklia::creature_name(creature) + (effect.empty() ? "" : tr(" : ") + effect));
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
                        // Income: start-of-round income (prosperity) and Apollo's, with the gold we then have.
                        if ((type == "IncomeReceived" || type == "ApolloIncome") && ev.value("player", 0) == seat) {
                            const int amount = ev.value("amount", 0);
                            const auto me = view->player(seat);
                            std::string msg = type == "ApolloIncome" ? trf("Apollon vous rapporte {} PO", {i18n::num(amount)})
                                                                     : trf("Revenus du cycle {} : +{} PO", {i18n::num(view->cycle), i18n::num(amount)});
                            if (type == "ApolloIncome" && ev.contains("island") && ev["island"].is_number() && ev["island"].get<int>() > 0)
                                msg += trf(", et la corne d'abondance sur l'île {}", {i18n::num(ev["island"].get<int>())});
                            if (me && me->gold) msg += trf(". Vous avez {} PO.", {i18n::num(*me->gold)});
                            else msg += ".";
                            toasts.push(iraklia::Toast::Kind::info, msg);
                        }
                        if (type == "BattleStarted" && ev.value("defender", 0) == seat)
                            toasts.push(iraklia::Toast::Kind::announce, trf("Vous êtes attaqué par {} !", {pseudo(ev.value("attacker", 0))}));
                        if (type == "BattleStarted") {
                            combat = {};
                            combat.show = true;
                            combat.kind = ev.value("kind", "");
                            combat.where = ev.at("where");
                            combat.attacker = ev.value("attacker", 0);
                            combat.defender = ev.value("defender", 0);
                            combat.attackers0 = ev.value("attackers", 0);
                            if (lot.size() >= 2) {  // BattleStarted's two silent markers: appearance, then the dice
                                combat.appear_cue = static_cast<int>(lot.size() - 2);
                                combat.appear_at = 1e9f;  // hidden until its marker
                            }
                            flash = {combat.kind, combat.where, 0.f};
                        } else if (type == "AssaultResolved") {
                            combat.show = true;
                            if (!combat.where.is_null()) flash = {combat.kind, combat.where, 0.f};
                            if (lot.size() >= 2) flash_cue = lot.size() - 2;  // the zone lights up with the dice (then the clash)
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
                            combat.result = ev.value("player", 0) == seat ? std::string(tr("Vous battez en retraite.")) : trf("{} bat en retraite.", {Pseudo(ev.value("player", 0))});
                            combat.result_at = -1.f;
                        } else if (type == "BattleEnded") {
                            combat.options.clear();
                            const bool annihilated = ev.at("winner").is_null();
                            const bool by_retreat = ev.value("how", "") == "retreat";
                            combat.result = annihilated ? std::string(tr("Les deux camps sont anéantis : la case reste vide."))
                                            : ev.at("winner").get<int>() == seat
                                                ? std::string(tr(by_retreat ? "Victoire (l'adversaire s'est retiré)." : "Victoire (adversaire éliminé)."))
                                                : trf(by_retreat ? "Victoire de {} (l'adversaire s'est retiré)." : "Victoire de {} (adversaire éliminé).", {pseudo(ev.at("winner").get<int>())});
                            combat.result_at = -1.f;
                            // Battle summary in a toast: where, who against whom, the winner, the losses, the retreat;
                            // on hover, the place and, if there was a retreat, where the pieces went.
                            const bool sea = combat.kind == "sea";
                            std::string where_txt;
                            std::vector<int> t_islands;
                            std::vector<std::array<int, 2>> t_cells;
                            if (sea && combat.where.is_array() && combat.where.size() == 2) {
                                t_cells.push_back({combat.where[0].get<int>(), combat.where[1].get<int>()});
                                where_txt = tr("Combat naval");
                            } else if (combat.where.is_number()) {
                                t_islands.push_back(combat.where.get<int>());
                                where_txt = trf("Combat sur l'île {}", {i18n::num(combat.where.get<int>())});
                            }
                            std::string text = trf("{} : {} attaque {}.", {where_txt, Pseudo(combat.attacker), Pseudo(combat.defender)});
                            if (!combat.lines.empty()) {
                                const auto& first = combat.lines.front();
                                const auto& last = combat.lines.back();
                                const int a_lost = std::max(0, first.a_before - last.a_left), d_lost = std::max(0, first.d_before - last.d_left);
                                const auto losses = [&](int n) {
                                    return sea ? trf(n > 1 ? "{} flottes" : "{} flotte", {i18n::num(n)}) : trf(n > 1 ? "{} troupes" : "{} troupe", {i18n::num(n)});
                                };
                                text += "\n" + trf(combat.lines.size() > 1 ? "{} assauts ; pertes : {} {}, {} {}." : "{} assaut ; pertes : {} {}, {} {}.",
                                                   {i18n::num(static_cast<long long>(combat.lines.size())), Pseudo(combat.attacker), losses(a_lost), Pseudo(combat.defender), losses(d_lost)});
                            }
                            if (combat.retreat_player) {
                                const std::string who_fled = Pseudo(combat.retreat_player);
                                if (combat.retreat_to.is_array() && combat.retreat_to.size() == 2) {
                                    t_cells.push_back({combat.retreat_to[0].get<int>(), combat.retreat_to[1].get<int>()});
                                    text += "\n" + trf("{} bat en retraite vers une case voisine.", {who_fled});
                                } else if (combat.retreat_to.is_number()) {
                                    t_islands.push_back(combat.retreat_to.get<int>());
                                    text += "\n" + trf("{} bat en retraite vers l'île {}.", {who_fled, i18n::num(combat.retreat_to.get<int>())});
                                } else text += "\n" + trf("{} bat en retraite.", {who_fled});
                            }
                            text += "\n" + (annihilated ? std::string(tr("Les deux camps sont anéantis."))
                                                         : trf("Victoire de {}.", {Pseudo(ev.at("winner").get<int>())}));
                            // Island taken by the battle: the server sends no capture event (only for an empty
                            // island); we say it here, with what is on it and the winner's Metropolises.
                            if (!sea && !annihilated && combat.where.is_number() && ev.at("winner").get<int>() == combat.attacker) {
                                const int isl = combat.where.get<int>(), w = combat.attacker;
                                int metros = 0;
                                bool takes_metro = false;
                                std::vector<std::string> on_island;
                                for (const auto& [i2, slots] : view->buildings) {
                                    const auto o = view->island_owner.find(i2);
                                    for (const auto& bld : slots) {
                                        if (!bld) continue;
                                        if (o != view->island_owner.end() && o->second == w && *bld == "metropolis") ++metros;
                                        if (i2 == isl) {
                                            const std::string& n = *bld;
                                            takes_metro = takes_metro || n == "metropolis";
                                            on_island.push_back(n == "metropolis" ? tr("sa Métropole") : n == "temple" ? tr("un Temple") : n == "port" ? tr("un Port")
                                                                : n == "fortress" ? tr("une Forteresse") : n == "university" ? tr("une Université") : n);
                                        }
                                    }
                                }
                                text += "\n" + trf("{} prend l'île {}", {Pseudo(w), i18n::num(isl)});
                                for (std::size_t b2 = 0; b2 < on_island.size(); ++b2)
                                    text += std::string(b2 == 0 ? tr(" avec ") : b2 + 1 == on_island.size() ? tr(" et ") : ", ") + on_island[b2];
                                text += ".";
                                if (takes_metro)
                                    text += "\n" + (w == seat ? trf(metros > 1 ? "Vous tenez maintenant {} Métropoles." : "Vous tenez maintenant {} Métropole.", {i18n::num(metros)})
                                                              : trf(metros > 1 ? "{} tient maintenant {} Métropoles." : "{} tient maintenant {} Métropole.", {Pseudo(w), i18n::num(metros)}));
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
                    // Cards: reshuffling the discard pile into the draw pile (one per card), or creatures bought the
                    // previous turn going to the discard pile (one per card).
                    std::optional<std::size_t> shuffle_cue;  // first reshuffle sound: the animation starts with it
                    if (shuffled_now) {
                        std::vector<iraklia::snd::Cue> cards;
                        iraklia::snd::append_shuffle(cards, view->creature_draw);
                        if (!cards.empty()) {
                            cards[0].reveal = true;  // the track keeps the old draw pile until then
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
                    if (reshuffled)  // reshuffle without a Chimera purchase in this batch
                        toasts.push(iraklia::Toast::Kind::info, trf("La défausse est mélangée dans la pioche ({} cartes).", {i18n::num(view->creature_draw)}));
                    toasts.end_group();
                    const bool mine = (view->phase == "offerings" && view->bidder() == seat) ||
                                      (view->phase == "actions" && view->actor() == seat);
                    if (mine && !was_my_turn) {
                        const auto god = view->acting_god();
                        const bool outbid = view->displaced && view->displaced->first == seat;
                        // Outbid: by whom and for how much (the bid that now holds the lost god).
                        std::string outbid_text = tr("Mise dépassée : misez sur un autre dieu (piste ou Apollon).");
                        if (outbid) {
                            const std::string& lost = view->displaced->second;
                            if (const auto b = view->bids.find(lost); b != view->bids.end() && b->second.player != seat)
                                outbid_text = trf("Mise dépassée : {} vous déloge de {} avec {} PO. Misez sur un autre dieu (piste ou Apollon).",
                                                  {Pseudo(b->second.player), god_label(lost), i18n::num(b->second.amount)});
                        }
                        // Out-of-game notification (taskbar) and darkening around what is to be played.
                        if (!window.hasFocus()) iraklia::flash_taskbar(window.getNativeHandle());
                        idle_clock.restart();
                        reminded = false;
                        add_sounds({{"turn_start"}});
                        if (!(view->battle && view->battle->deciding == seat)) {
                            turn_dim = {};
                            turn_dim.active = true;
                            // after the preceding sounds (end of bidding): the veil falls with `c'est à vous`
                            turn_dim.delay = lot.size() > 1 ? -1.f : 0.f;
                            if (view->phase == "actions") turn_dim.god = god.value_or("");
                            else if (outbid) { turn_dim.focus = TurnDim::Focus::outbid; turn_dim.god = view->displaced->second; }
                            else turn_dim.focus = TurnDim::Focus::track;
                        }
                        toasts.push(iraklia::Toast::Kind::turn,
                                    view->phase == "offerings"
                                        ? (outbid ? outbid_text
                                                  : std::string(tr("À vous de parier : cliquez une case de la piste d'un dieu, ou Apollon.")))
                                    : view->battle && view->battle->deciding == seat ? std::string(tr("Combat : à vous de décider (retraite ou tenir bon)."))
                                    : god ? trf("À vous de jouer ({}) : clic droit sur le plateau pour agir, « Fin de tour » quand vous avez fini.", {god_label(*god)})
                                          : std::string(tr("À vous de jouer : clic droit sur le plateau pour agir, « Fin de tour » quand vous avez fini.")));
                    }
                    if (!lot_swaps.empty()) chimera_copied("cyclops");  // the Chimera replayed the Cyclops (no other clue)
                    if (!lot.empty()) {
                        const auto times = audio.play(lot, true);
                        float reveal = -1.f;  // start of the last sound that shows a result (+ 0.2 s: the impact)
                        for (std::size_t k = 0; k < lot.size(); ++k) if (lot[k].reveal) reveal = std::max(reveal, times[k] + 0.2f);
                        float lot_until = 0.f;  // end of this batch's step: the board shows its result
                        if (reveal > 0.05f && prev_view) {
                            // the state before this move, until its result (after the steps already waiting)
                            lot_until = std::max(anim_now + reveal, held_steps.empty() ? 0.f : held_steps.back().until);
                            const float step_shown = held_steps.empty() ? anim_now : held_steps.back().until;  // this step on screen
                            for (auto& [k, mv] : lot_movers) if (mv.ease_in) mv.waits_from = step_shown;
                            auto& held_view = held_steps.emplace_back(HeldStep{lot_until, prev_view}).view;
                            if (!lot_krakens.empty()) held_view->kraken.reset();  // the animated Kraken replaces it
                            // departing units leave their starting hex during the trip
                            for (const auto& [k, mv] : lot_movers) {
                                if (!mv.ease_in) continue;  // chained step: its fleet already left on the previous step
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
                            if (mv.successor >= 0)  // the fleet moves on to the next step: this one fades at its start
                                mv.until = anim_now + times[lot_movers[static_cast<std::size_t>(mv.successor)].first];
                            movers.push_back(mv);
                        }
                        const float at = reveal > 0.f ? anim_now + reveal : 0.f;
                        if (combat.appear_cue >= 0 && static_cast<std::size_t>(combat.appear_cue) < times.size()) {
                            combat.appear_at = anim_now + times[static_cast<std::size_t>(combat.appear_cue)];
                            combat.appear_cue = -1;
                        }
                        for (auto& l : combat.lines)  // each assault in turn: its dice, then its clash
                            if (l.cue >= 0 && static_cast<std::size_t>(l.cue) + 1 < times.size()) {
                                l.roll_at = anim_now + times[static_cast<std::size_t>(l.cue)];
                                l.reveal = anim_now + times[static_cast<std::size_t>(l.cue) + 1] + 0.2f;
                                l.cue = -1;
                            }
                        for (auto& l : combat.lines) if (l.reveal < 0.f) { l.reveal = at; l.cue = -1; if (l.roll_at < 0.f) l.roll_at = std::max(0.f, at - 0.6f); }
                        if (combat.result_at < 0.f) combat.result_at = at;
                        for (const auto& [k, from] : lot_coins) flying_coins.push_back({from, anim_now + times[k]});
                        for (const auto k : lot_gains)  // the coin enters the reserve with its chime
                            incoming_coins.push_back({anim_now + std::max(0.f, times[k] - kCoinFall)});
                        for (const auto& [k, kind] : lot_losses) lost_coins.push_back({anim_now + times[k], kind});
                        if (logfile && !lot_losses.empty())  // diagnostics: does the gold counter follow the chimes?
                            logfile << "[anim] " << lot_losses.size() << " PO perdues, de +" << times[lot_losses.front().first] << " s à +"
                                    << times[lot_losses.back().first] << " s ; plateau retenu jusqu'à +" << (lot_until > 0.f ? lot_until - anim_now : 0.f)
                                    << " s" << '\n';
                        for (auto [k, rc] : lot_recap) { rc.start = anim_now + times[k]; recap_coins.push_back(std::move(rc)); }
                        for (auto sw : lot_swaps) {  // with the result (the cry), when the board changes
                            sw.start = std::max(anim_now, lot_until > 0.f ? lot_until - 0.2f : anim_now);
                            building_swaps.push_back(std::move(sw));
                        }
                        for (auto [k, pawn] : lot_pawns) { pawn.until = anim_now + times[k] + 0.3f; fading_pawns.push_back(pawn); }
                        for (auto [k, card] : lot_cards) { card.start = anim_now + times[k]; card_shows.push_back(card); }
                        if (shuffle_cue && *shuffle_cue < times.size()) shuffle_at = anim_now + times[*shuffle_cue];
                        if (flash_cue && *flash_cue < times.size()) flash.t = -times[*flash_cue];  // negative: not yet
                        // The batch's toasts (purchase story, income...) arrive with the result, not before: a negative
                        // age keeps them off screen (the Chimera does not tell whom it replays before tearing).
                        if (reveal > 0.05f)
                            for (auto& t : toasts.items())
                                if (t.id > toast_mark) t.age = std::min(t.age, -reveal);
                        if (turn_dim.active && turn_dim.delay < 0.f) {
                            turn_dim.delay = times.back();  // `turn_start`, the last sound of the batch
                            turn_dim.clock.restart();
                        }
                    }
                    // Battle markers left without a time (batch without sound, or marker outside the batch): right away, otherwise the
                    // scene would stay hidden (no Flee or Fight) or never go away.
                    if (combat.appear_cue >= 0 || combat.appear_at > 1e8f) { combat.appear_cue = -1; combat.appear_at = anim_now; }
                    for (auto& l : combat.lines)
                        if (l.reveal < 0.f) { l.cue = -1; l.reveal = anim_now; if (l.roll_at < 0.f) l.roll_at = std::max(0.f, anim_now - 0.6f); }
                    if (!combat.result.empty() && combat.result_at < 0.f) combat.result_at = anim_now;
                    was_my_turn = mine;
                    // An update from another player must not erase the input in progress.
                    if (awaiting_reply || !mine) reset_input();
                    awaiting_reply = false;
                } catch (const std::exception& ex) { toasts.end_group(); say(trf("état invalide : {}", {ex.what()})); }
            } else if (const auto* err = std::get_if<proto::Error>(&*e.msg)) {
                const std::string reason = server_error_text(*err);
                say(trf("ERREUR : {}", {reason}));
                audio.play("ui_refuse");
                awaiting_reply = false;
                toasts.push(iraklia::Toast::Kind::error, reason.empty() ? std::string(tr("Le serveur a refusé la demande (sans précision).")) : reason);

            }
        }

        // Content shared by the F1 menu (to be removed eventually), the home screen and the settings window.
        // Connection: server, lobby, name, seats, variants, Join / Resume my seat, and the joined lobby.
        const auto draw_connection_form = [&] {
            ImGui::BeginDisabled(in_room);
            ImGui::InputText(tr("Serveur"), url, sizeof url);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("L'adresse seule (127.0.0.1:8765, iraklia.tchkll.fr/ws). Sans port : connexion chiffrée seulement ;\navec un port : chiffrée puis en clair (en clair d'abord sur une adresse locale)."));
            ImGui::InputText(tr("Salon"), room, sizeof room);
            ImGui::InputText(tr("Nom"), name, sizeof name);
            ImGui::SetNextItemWidth(80);
            ImGui::InputInt(tr("Places"), &players);
            players = std::clamp(players, 2, 5);
            if (ImGui::TreeNode(tr("Variantes###variants"))) {
                ImGui::TextDisabled("%s", tr("Pour un nouveau salon : un salon existant garde les siennes."));
                ImGui::SetNextItemWidth(170);
                const std::string caps = std::string(tr("aucun (officiel)")) + '\0' + "20" + '\0' + "25 (Legendary)" + '\0' + tr("10 (2 joueurs)") + '\0';
                ImGui::Combo(tr("Plafond d'offrande"), &pick_bid_cap, caps.c_str());
                ImGui::Checkbox(tr("Matériel limité : 18 Prêtres, 17 Philosophes"), &pick_old_material);
                ImGui::Checkbox(tr("Zéphyr : un seul déplacement (10 cases)"), &pick_zephyr_jump);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", tr("Tout ou partie d'une flotte, en un seul déplacement jusqu'à 10 cases,\nau lieu de 10 pas d'une case partagés entre les flottes."));
                ImGui::Checkbox(tr("Chimère sans remélange"), &pick_no_reshuffle);
                ImGui::Checkbox(tr("Pas de ramassage de navires"), &pick_no_pickup);
                ImGui::Checkbox(tr("Rivage d'un Polyphème traversable"), &pick_polyphemus_passage);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("On le traverse sans s'y arrêter (lecture littérale du livret de base)."));
                ImGui::Checkbox(tr("Figurines cumulables sur une île"), &pick_figurines_coexist);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Deux figurines posées sur la même île restent toutes les deux\n(règle officielle : elles s'annulent et partent à la défausse)."));
                ImGui::TreePop();
            }
            if (ImGui::Button(tr("Rejoindre"))) {
                join_token.reset();
                // address without protocol: the client tries wss:// then ws:// (net.cpp)
                std::snprintf(url, sizeof url, "%s", iraklia::server_address(url).c_str());
                if (net.connected() && net.url() == url) net.send(proto::Join{room, name, players, std::nullopt, chosen_rules()});
                else { join_when_connected = true; net.connect(url); }
            }
            // Resume always targets the session's server (whatever the `Serveur` field, which a
            // ?url= link of the browser client may have filled): the token never goes elsewhere.
            if (!saved.token.empty()) {
                ImGui::SameLine();
                if (ImGui::Button(tr("Reprendre ma place"))) {
                    join_token = saved.token;
                    std::snprintf(url, sizeof url, "%s", iraklia::server_address(saved.url).c_str());
                    std::snprintf(room, sizeof room, "%s", saved.room.c_str());
                    if (net.connected() && net.url() == iraklia::server_address(saved.url)) net.send(proto::Join{room, name, players, join_token, chosen_rules()});
                    else { join_when_connected = true; net.connect(saved.url); }
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Salon « %s » sur %s"), saved.room.c_str(), iraklia::server_address(saved.url).c_str());
            }
            ImGui::EndDisabled();
            if (in_room) {
                ImGui::Text(tr("Salon « %s » - vous êtes %s (%s)"), room, pseudo(seat).c_str(), player_name(seat));
                for (std::size_t i = 0; i < seats.size(); ++i)
                    ImGui::TextColored(imcolor(static_cast<int>(i) + 1), "%zu. %s", i + 1,
                                       seats[i] ? seats[i]->c_str() : tr("(libre)"));
                if (!started) ImGui::TextUnformatted(tr("En attente des autres joueurs…"));
                const auto variants = room_rules.variants();
                if (variants.empty()) ImGui::TextDisabled("%s", tr("Règles officielles"));
                else {
                    ImGui::TextUnformatted(tr("Variantes :"));
                    for (const auto& v : variants) ImGui::BulletText("%s", v.c_str());
                }
            }
        };
        // Display settings.
        const auto draw_display_settings = [&] {
            {   // Game language (1.1.1): the label is bilingual and the language names untranslated, so a player
                // lost in the other language finds it.
                int choice = prefs.language == "fr" ? 1 : prefs.language == "en" ? 2 : 0;
                const char* items[] = {tr("Automatique (langue du système)"), "Français", "English"};
                ImGui::SetNextItemWidth(220.f);
                if (ImGui::Combo("Langue / Language###language", &choice, items, 3)) {
                    prefs.language = choice == 1 ? "fr" : choice == 2 ? "en" : "";
                    i18n::set_lang(i18n::resolve(prefs.language));
                    save_prefs(prefs);
                }
            }
            bool persistent = toasts.persistent();
            if (ImGui::Checkbox(tr("Annonces persistantes (clic droit pour fermer)"), &persistent)) {
                toasts.set_persistent(persistent);
                prefs.persistent_toasts = persistent;
                save_prefs(prefs);
            }
            bool ingots = prefs.ingot_horns;
            if (ImGui::Checkbox(tr("Cornes d'abondance en lingots d'or"), &ingots)) {
                prefs.ingot_horns = ingots;
                iraklia::set_prosperity_ingots(ingots);
                save_prefs(prefs);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Sur le plateau et la case d'Apollon : des lingots d'or au lieu de la corne."));
            if (ImGui::Checkbox(tr("Prévenir quand on construit sur la future Métropole"), &prefs.city_warning)) save_prefs(prefs);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", tr("Menu Construire : une ligne quand la case sera recouverte par la Métropole,\net une entrée pour construire ailleurs sur l'île."));
            if (ImGui::Checkbox(tr("Ancien thème des fenêtres (gris)"), &prefs.classic_theme)) {
                theme_changed = true;
                save_prefs(prefs);
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Les fenêtres et les menus en gris sobre, comme avant la 1.0.7, au lieu de la nuit, du pourpre et de l'or."));
            if (ImGui::Checkbox(tr("Citations (prêtres et philosophes)"), &prefs.quotes)) save_prefs(prefs);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("À l'achat d'un prêtre : un passage d'Homère ou d'Hésiode ; d'un philosophe : une citation.\nTraductions du domaine public (Wikisource), source dans le toast."));
#ifndef __EMSCRIPTEN__
            // Settings (until there is a separate menu): fullscreen and its monitor.
            bool fs = fullscreen;
            if (ImGui::Checkbox(tr("Plein écran (F11)"), &fs)) want_fullscreen = fs;
            const auto screens = iraklia::monitors();
            const std::string shown = prefs.monitor.empty() ? std::string(tr("Celui de la fenêtre")) : iraklia::pick_monitor(screens, prefs.monitor).label;
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::BeginCombo("##ecran", shown.c_str())) {
                const auto choose = [&](const std::string& id) {
                    prefs.monitor = id;
                    save_prefs(prefs);
                    if (fullscreen) want_fullscreen = true;  // already fullscreen: switch monitor right away
                };
                if (ImGui::Selectable(tr("Celui de la fenêtre"), prefs.monitor.empty())) choose("");
                for (const auto& m : screens)
                    if (ImGui::Selectable(m.label.c_str(), m.id == prefs.monitor)) choose(m.id);
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Écran du plein écran."));
#endif
        };
        // Sound settings.
        const auto draw_sound_settings = [&] {
            // Volumes (1.0.6): master, then per category; toast sounds are muted by default.
            const auto slider = [&](const char* label, float& value, const char* help) {
                int pct = static_cast<int>(value * 100.f + 0.5f);
                ImGui::SetNextItemWidth(-90.f);
                if (ImGui::SliderInt(label, &pct, 0, 100, "%d %%")) { value = static_cast<float>(pct) / 100.f; apply_volumes(); }
                if (ImGui::IsItemDeactivatedAfterEdit()) save_prefs(prefs);
                if (help && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr(help));
            };
            slider(tr("Général"), prefs.master_volume, nullptr);
            static constexpr std::array<const char*, iraklia::snd::kCategories> kHelp = {
                "Survol et clic des boutons, refus.",
                "« C'est à vous », rappel après 20 s, arrivées et départs des joueurs, début et fin de partie.",
                "Pièces, pions, cartes, dieux, troupes, flottes, combats, bâtiments, créatures.",
                "Apparition et fermeture des toasts (coupés par défaut : chaque toast suit un événement qui a déjà son son).",
                "Citations lues à l'achat de vos prêtres et philosophes (une à la fois)."};
            // Each category: its slider, then its subcategories, and in each one a slider per sound (with
            // a button to listen to it).
            for (int c = 0; c < iraklia::snd::kCategories; ++c) {
                const auto cat = static_cast<iraklia::snd::Category>(c);
                ImGui::PushID(c);
                // The arrow alone (at slider height, FramePadding), not the whole row: otherwise its highlight
                // covered the top half of the slider placed over it.
                const bool open = ImGui::TreeNodeEx("##cat", ImGuiTreeNodeFlags_FramePadding, "%s", "");
                ImGui::SameLine();
                slider(iraklia::snd::category_label(cat), prefs.volumes[static_cast<std::size_t>(c)], kHelp[static_cast<std::size_t>(c)]);
                if (open) {
                    std::vector<std::string_view> groups;
                    for (const auto& d : iraklia::snd::kSounds)
                        if (d.category == cat && std::ranges::find(groups, d.group) == groups.end()) groups.push_back(d.group);
                    for (const auto group : groups) {
                        const bool single = groups.size() == 1;  // a single subcategory: the sounds directly
                        if (!single && !ImGui::TreeNode(std::string(group).c_str(), "%s", tr(std::string(group)).c_str())) continue;
                        for (const auto& d : iraklia::snd::kSounds) {
                            if (d.category != cat || d.group != group) continue;
                            const std::string id(d.id);
                            ImGui::PushID(id.c_str());
                            bool on = audio.sound_enabled(id);
                            if (ImGui::Checkbox("##on", &on)) { prefs.sound_enabled[id] = on; audio.set_sound_enabled(id, on); save_prefs(prefs); }
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", on ? tr("Actif (décocher pour le couper)") : tr("Coupé (cocher pour l'entendre)"));
                            ImGui::SameLine();
                            ImGui::BeginDisabled(!on);
                            if (ImGui::SmallButton(">")) audio.play(id);
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Écouter"));
                            ImGui::SameLine();
                            float v = audio.sound_volume(id);
                            int pct = static_cast<int>(v * 100.f + 0.5f);
                            ImGui::SetNextItemWidth(-140.f);
                            if (ImGui::SliderInt(iraklia::snd::sound_label(d), &pct, 0, 100, "%d %%")) {
                                prefs.sound_volumes[id] = static_cast<float>(pct) / 100.f;
                                audio.set_sound_volume(id, prefs.sound_volumes[id]);
                            }
                            if (ImGui::IsItemDeactivatedAfterEdit()) save_prefs(prefs);
                            if (!audio.has(id) && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Muet dans ce jeu de sons."));
                            ImGui::EndDisabled();
                            ImGui::PopID();
                        }
                        if (!single) ImGui::TreePop();
                    }
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
            if (ImGui::Checkbox(tr("Sons Gameboy"), &prefs.gameboy_sounds)) { load_sounds(); save_prefs(prefs); }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", tr("Les premiers sons du jeu, synthétiques, à la place des vrais.\nSans la case, ils remplacent seulement les vrais sons qui manquent encore."));
            if (!audio.has("coin")) ImGui::TextDisabled("%s", tr("Aucun son trouvé (client/assets/sounds)."));
            if (ImGui::Button(tr("Rétablir les réglages par défaut"))) {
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
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Volumes, sons actifs ou coupés et sons Gameboy : comme au premier lancement."));
        };
        // --- Side panel (fixed) ------------------------------------------------------------
        const auto ws = window.getSize();
        ImGui::SetNextWindowPos({panel_w() > 0.f ? 0.f : -kPanelW - 20.f, 0.f});  // collapsed (or outside a game): off screen
        ImGui::SetNextWindowSize({kPanelW, static_cast<float>(ws.y)});
        ImGui::Begin("Iraklia", nullptr,
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                         ImGuiWindowFlags_NoTitleBar);
        if (in_room && !connexion_closed) {  // once in the lobby, free the seat
            ImGui::SetNextItemOpen(false);
            connexion_closed = true;
        }
        if (ImGui::CollapsingHeader(tr("Connexion###connection"), ImGuiTreeNodeFlags_DefaultOpen)) {
            draw_connection_form();
        }
        if (view) {
            const auto& v = *view;
            if (ImGui::CollapsingHeader(tr("Actions###actions"), ImGuiTreeNodeFlags_DefaultOpen)) {
                const bool bid_turn = v.phase == "offerings" && v.bidder() == seat;
                const bool my_turn = v.phase == "actions" && v.actor() == seat && !v.pending_metropolis;
                if (sel_hex) {
                    ImGui::Text(tr("Sélection : (%d, %d)%s"), sel_hex->x, sel_hex->y, sel_island ? trf(", île {}", {i18n::num(sel_island)}).c_str() : tr(" - mer"));
                    if (const auto f = v.fleets.find(*sel_hex); f != v.fleets.end())
                        ImGui::TextColored(imcolor(f->second.first), tr("  %d flotte(s) de %s%s"), f->second.second, pseudo(f->second.first).c_str(),
                                           f->second.first == seat ? tr(" (vous)") : "");
                    if (sel_island) {
                        if (const auto o = v.island_owner.find(sel_island); o != v.island_owner.end() && o->second)
                            ImGui::TextColored(imcolor(o->second), tr("  Île de %s"), pseudo(o->second).c_str());
                        else ImGui::TextUnformatted(tr("  Île libre"));
                        if (const auto trp = v.troops.find(sel_island); trp != v.troops.end())
                            ImGui::TextColored(imcolor(trp->second.first), tr("  %d troupe(s) de %s"), trp->second.second, pseudo(trp->second.first).c_str());
                        if (const auto bs = v.buildings.find(sel_island); bs != v.buildings.end()) {
                            ImGui::TextUnformatted(tr("  Bâtiments :"));
                            for (const auto& b : bs->second) {
                                ImGui::SameLine();
                                if (!b || !building_icon(*b, 24.f, false)) ImGui::TextDisabled("[%s]", b ? b->c_str() : tr("libre"));
                            }
                        }
                    }
                }
                if (bid_turn) ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, "%s", tr("À vous de miser : cliquez une case de la piste d'un dieu."));
                if (v.battle) {
                    ImGui::TextColored({1.f, 0.4f, 0.4f, 1.f}, "%s", tr("Combat en cours : voir la fenêtre « Combat »."));
                } else if (my_turn) {
                    const std::string god = v.acting_god().value_or("");
                    const auto me = v.player(seat);
                    const int gold = me && me->gold ? *me->gold : 0;
                    // A single button per unit: its price follows the number already recruited this turn.
                    auto unit_button = [&](const char* first, const char* next, const auto& prices) {
                        const auto cost = iraklia::prices::recruit_cost(prices, v.turn_recruited, 1);
                        if (!cost) { ImGui::BeginDisabled(); ImGui::Button(tr("Maximum recruté ce tour")); ImGui::EndDisabled(); return false; }
                        const char* what = tr(v.turn_recruited == 0 ? first : next);
                        const std::string label = *cost ? trf("{} ({} PO)", {what, i18n::num(*cost)}) : trf("{} (gratuit)", {what});
                        ImGui::BeginDisabled(*cost > gold);
                        const bool clicked = ImGui::Button(label.c_str());
                        ImGui::EndDisabled();
                        return clicked;
                    };
                    if (god == "poseidon") ImGui::TextDisabled("%s", tr("Flottes : clic droit sur une mer voisine de vos îles. Déplacer : clic sur la flotte, puis clic droit sur la destination."));
                    else if (god == "ares") ImGui::TextDisabled("%s", tr("Troupes : clic droit sur vos îles. Déplacer : clic sur l'île, puis clic droit sur l'île d'arrivée."));
                    else if (god == "zeus") {
                        if (unit_button("Recruter un prêtre", "Recruter un 2e prêtre", iraklia::prices::kPriest)) recruit_mind("zeus");
                        ImGui::TextDisabled("%s", tr("Remplacer une créature : clic droit sur sa carte."));
                    } else if (god == "athena") {
                        if (unit_button("Recruter un philosophe", "Recruter un 2e philosophe", iraklia::prices::kPhilosopher)) recruit_mind("athena");
                    }
                    if (god != "apollo" && !god.empty()) ImGui::TextDisabled("%s", tr("Construire : clic droit sur une de vos îles."));
                    ImGui::Separator();
                    if (god == "apollo") { ImGui::SetNextItemWidth(60); ImGui::InputInt(tr("Île (1er Apollon)"), &apollo_island); }
                    ImGui::TextDisabled("%s", tr("Fin de tour : bouton en bas à droite, ou clic droit."));
                    ImGui::TextDisabled(tr(v.undo > 1 ? "Ctrl+Z : annuler votre dernier coup (%d possibles)." : "Ctrl+Z : annuler votre dernier coup (%d possible)."), v.undo);
                }
                if (view) {
                    ImGui::SeparatorText(tr("Action JSON (créatures, cas particuliers)"));
                    ImGui::InputText("##raw", raw, sizeof raw);
                    if (ImGui::Button(tr("Envoyer"))) {
                        try { send_action(json::parse(raw)); } catch (const std::exception& ex) { say(trf("JSON invalide : {}", {ex.what()})); }
                    }
                }
            }
            if (ImGui::CollapsingHeader(tr("Affichage###display"))) {
                draw_display_settings();
            }
            if (ImGui::CollapsingHeader(tr("Son###sound"))) {
                draw_sound_settings();
            }
            if (ImGui::CollapsingHeader(tr("Partie###game"), ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::Text(tr("Cycle %d - %s"), v.cycle, v.phase == "offerings" ? tr("offrandes") : v.phase == "actions" ? tr("actions") : tr("terminée"));
                for (const int w : v.winners) ImGui::TextColored(imcolor(w), tr("VICTOIRE de %s !"), pseudo(w).c_str());
                if (ImGui::BeginTable("joueurs", 4)) {
                    ImGui::TableSetupColumn(tr("Joueur")); ImGui::TableSetupColumn(tr("PO"));
                    ImGui::TableSetupColumn(tr("Prêtres")); ImGui::TableSetupColumn(tr("Philo."));
                    ImGui::TableHeadersRow();
                    for (const auto& p : v.players) {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        if (offline(p.id)) {  // disconnected: greyed name and red badge (tooltip)
                            ImGui::TextDisabled("%s", pseudo(p.id).c_str());
                            ImGui::SameLine(0.f, 4.f);
                            const ImVec2 at = ImGui::GetCursorScreenPos();
                            const float h = ImGui::GetTextLineHeight();
                            ImGui::GetWindowDrawList()->AddCircleFilled({at.x + h * 0.3f, at.y + h * 0.5f}, h * 0.28f,
                                                                        ImGui::GetColorU32(ImVec4(0.95f, 0.32f, 0.28f, 1.f)));
                            ImGui::Dummy({h * 0.6f, h});
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("%s est déconnecté."), Pseudo(p.id).c_str());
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
                    const std::string god_part = v.phase == "actions" && v.acting_god() ? std::string(" (") + god_label(*v.acting_god()) + ")" : std::string();
                    if (*to_play == seat) ImGui::TextColored(imcolor(*to_play), tr("À VOUS de jouer%s"), god_part.c_str());
                    else ImGui::TextColored(imcolor(*to_play), tr("À %s de jouer%s"), pseudo(*to_play).c_str(), god_part.c_str());
                }
                // Play order: who bids (then who acts), in order, with progress.
                auto who = [&](int pl) {
                    std::string t = pseudo(pl);
                    if (pl == seat) t += tr(" [vous]");
                    return t;
                };
                if (v.phase == "offerings") {
                    ImGui::SeparatorText(tr("Ordre des offrandes"));
                    const auto now = v.bidder();
                    for (std::size_t i = 0; i < v.turn_order.size(); ++i) {
                        const int pl = v.turn_order[i];
                        std::string line = std::to_string(i + 1) + ". " + who(pl);
                        for (const auto& [god, bid] : v.bids)
                            if (bid.player == pl) line += tr(" : ") + std::string(god_label(god)) + " (" + std::to_string(bid.amount) + ")";
                        if (std::find(v.apollo_order.begin(), v.apollo_order.end(), pl) != v.apollo_order.end())
                            line += tr(" : Apollon");
                        const bool current = now && *now == pl;
                        const bool done = static_cast<int>(i) < v.bid_cursor && !current;
                        ImGui::TextColored(current ? ImVec4{0.4f, 1.f, 0.4f, 1.f} : done ? ImVec4{0.6f, 0.6f, 0.6f, 1.f} : imcolor(pl),
                                           "%s%s", current ? "> " : "  ", line.c_str());
                    }
                    ImGui::TextDisabled("%s", tr("Un joueur déplacé par une surenchère doit miser à nouveau."));
                } else if (v.phase == "actions") {
                    ImGui::SeparatorText(tr("Ordre des actions"));
                    for (std::size_t i = 0; i < v.action_order.size(); ++i) {
                        const auto& [pl, god] = v.action_order[i];
                        const bool current = static_cast<int>(i) == v.action_cursor;
                        const bool done = static_cast<int>(i) < v.action_cursor;
                        const std::string line = std::to_string(i + 1) + ". " + god_label(god) + tr(" : ") + who(pl) + (done ? tr("  (fait)") : "");
                        ImGui::TextColored(current ? ImVec4{0.4f, 1.f, 0.4f, 1.f} : done ? ImVec4{0.6f, 0.6f, 0.6f, 1.f} : imcolor(pl),
                                           "%s%s", current ? "> " : "  ", line.c_str());
                    }
                }
                if (v.battle) ImGui::TextColored({1.f, 0.4f, 0.4f, 1.f}, tr("COMBAT %s : %d contre %d (%d attaquant(s))"),
                                                 v.battle->kind == "sea" ? tr("naval") : tr("terrestre"), v.battle->attacker, v.battle->defender, v.battle->attackers);
            }
        }
        ImGui::End();

        // --- Log (bottom of the screen, right of the panel) ---------------------------------------
        ImGui::SetNextWindowPos({panel_w(), log_h() > 0.f ? static_cast<float>(ws.y) - kLogH : static_cast<float>(ws.y) + 20.f});
        ImGui::SetNextWindowSize({static_cast<float>(ws.x) - panel_w(), kLogH});
        ImGui::Begin(tr("Journal###journal"), nullptr,
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
        for (const auto& l : log) ImGui::TextWrapped("%s", l.c_str());
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) ImGui::SetScrollHereY(1.f);
        ImGui::End();

        // --- Hex-by-hex movement: drop / pick up -----------------------------------------
        if (session.active && !(view && view->phase == "actions" && view->actor() == seat && view->acting_god() == std::optional<std::string>("poseidon")))
            session = {};
        if (session.active && view) {
            ImGui::SetNextWindowPos({panel_w() + track_w() + 20.f, 12.f}, ImGuiCond_Appearing);
            ImGui::Begin("##session", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse);
            ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, tr("Déplacement : %d navire(s) emmené(s), case %zu/3"), session.carried, session.steps.size());
            if (session.steps.empty()) {
                ImGui::TextUnformatted(tr("Clic droit sur une mer voisine (cases éclairées) : « Avancer ici »."));
            } else {
                auto& last = session.steps.back();
                ImGui::BeginDisabled(session.carried <= 1);
                if (ImGui::Button(tr("Laisser une unité"))) {
                    ++last.drop;
                    --session.carried;  // the last ship taken along continues: `Finir ici` or `Avancer ici` (3 hexes at most)
                }
                ImGui::EndDisabled();
                int available = 0;  // friendly ships that can be picked up here: those on the hex, minus those we take, plus those left earlier
                if (const auto f = view->fleets.find(last.to); f != view->fleets.end() && f->second.first == seat) available = f->second.second;
                if (last.to == session.origin) available -= session.count;
                for (std::size_t k = 0; k + 1 < session.steps.size(); ++k)
                    if (session.steps[k].to == last.to) available += session.steps[k].drop - session.steps[k].pickup;
                available -= last.pickup;
                ImGui::SameLine();
                ImGui::BeginDisabled(available <= 0);
                if (ImGui::Button(tr("Ramasser une unité"))) { ++last.pickup; ++session.carried; }
                ImGui::EndDisabled();
                if (last.pickup > 0) { ImGui::SameLine(); ImGui::Text(tr("(%d ramassée(s))"), last.pickup); }
                if (session.active) {
                    if (last.drop > 0) { ImGui::SameLine(); ImGui::Text(tr("(%d laissée(s) ici)"), last.drop); }
                    ImGui::TextUnformatted(session.steps.size() >= 3 ? tr("Dernière case atteinte.") : tr("Continuer : clic droit sur une mer voisine, « Avancer ici »."));
                    if (ImGui::Button(tr("Finir ici (1 PO)"))) {
                        send_action(act::move_fleets(seat, session.origin, session.count, session.steps));
                        session = {};
                    }
                    ImGui::SameLine();
                }
            }
            if (session.active && ImGui::Button(tr("Annuler##session"))) session = {};
            ImGui::End();
        }

        // --- Advanced movement (fleet): how many ships, and drop / pick up on the way? -------------------------
        if (open_part) { ImGui::OpenPopup(tr("Déplacement avancé###flotte")); open_part = false; }
        if (ImGui::BeginPopupModal(tr("Déplacement avancé###flotte"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            if (part_total > 1) {
                ImGui::Text(tr("La flotte compte %d navires. Combien en emmener ? (tous, ou une partie : les autres restent)"), part_total);
                ImGui::SetNextItemWidth(120);
                if (ImGui::BeginCombo(tr("Navires"), std::to_string(part_n).c_str())) {
                    for (int k = 1; k <= part_total; ++k)
                        if (ImGui::Selectable(std::to_string(k).c_str(), k == part_n)) part_n = k;
                    ImGui::EndCombo();
                }
            } else {
                ImGui::TextUnformatted(tr("Un seul navire : case par case, il peut ramasser d'autres navires en chemin."));
            }
            if (ImGui::Button(tr("Déplacer jusqu'à la case choisie (1 PO)"))) {
                send_action(act::move_fleets(seat, part_origin, part_n, part_steps));
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::Button(tr("Déplacer case par case (laisser ou ramasser des navires en chemin, 1 PO)…"))) {
                session = {};
                session.active = true;
                session.origin = part_origin;
                session.pos = part_origin;
                session.count = session.carried = part_n;
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::Button(tr("Annuler"))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        // --- Zeus / Athena: the first (free) unit arrives on its own at the start of the turn ------------
        if (view && view->phase == "actions" && view->actor() == seat && !view->battle && !metro.active) {
            const std::string g = view->acting_god().value_or("");
            const int key = view->cycle * 1000 + view->action_cursor;
            if ((g == "zeus" || g == "athena") && view->turn_recruited == 0 && key != auto_recruit_key && !awaiting_reply &&
                (g != "zeus" || priests_left() > 0)) {
                auto_recruit_key = key;
                recruit_mind(g);
            }
        }

        // --- Metropolis: (mandatory) choice of the island, after the 4th building or the 4th philosopher -----------
        // Conquest gathering the 4 types: the server expects our FoundMetropolis, nothing else is accepted.
        const bool must_found = view && view->pending_metropolis == seat && view->phase == "actions";
        if (metro.active && metro.conquest && !must_found) metro = {};
        // (not while waiting for the reply: the window reopens if the server rejects the choice)
        if (must_found && !metro.active && !awaiting_reply) { metro = {}; metro.active = true; metro.conquest = true; }
        if (metro.active && !metro.conquest && ui_shot_phase != "metro" && !(view && view->phase == "actions" && view->actor() == seat && !view->battle)) metro = {};
        if (metro.active && view) {
            const auto islands = metro_islands();
            if (metro.target != 0 && std::find(islands.begin(), islands.end(), metro.target) == islands.end()) metro.target = 0;
            if (metro.target == 0 && islands.size() == 1) metro.target = islands.front();
            static const std::pair<const char*, const char*> kKinds[] = {{"port", "Port"}, {"fortress", "Forteresse"}, {"temple", "Temple"}, {"university", "Université"}};
            auto cand = metro_candidates();  // buildings of one type, including the one just placed
            ImGui::SetNextWindowPos({panel_w() + track_w() + 20.f, 12.f}, ImGuiCond_Appearing);
            ImGui::Begin("##metropole", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse);
            ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, "%s", metro.philosopher ? tr("4e philosophe : une Métropole apparaît") : metro.conquest ? tr("Conquête : les 4 bâtiments sont réunis, fondez une Métropole") : metro.cyclops ? tr("Cyclope : les 4 bâtiments sont réunis, une Métropole apparaît") : tr("Les 4 bâtiments sont réunis : une Métropole apparaît"));
            ImGui::TextUnformatted(tr("Choisissez son île (clic sur une île éclairée, ou ici) :"));
            for (const int i2 : islands)
                if (ImGui::RadioButton(trf("Île {}", {i18n::num(i2)}).c_str(), metro.target == i2)) metro.target = i2;
            bool need_remove = false;
            for (const auto& [k, label] : kKinds) if (cand[k].size() > 1) need_remove = true;
            if (!metro.philosopher) {  // summary: what will be removed (highlighted in white on the board)
                ImGui::Separator();
                ImGui::TextUnformatted(tr("Bâtiments retirés (en blanc sur le plateau) :"));
                for (const auto& [k, label] : kKinds)
                    if (cand[k].size() == 1) { building_icon(k); ImGui::Text(tr("%s : île %d, empl. %d"), tr(label), cand[k][0].first, cand[k][0].second); }
            }
            if (need_remove) {
                ImGui::Separator();
                ImGui::TextUnformatted(tr("Plusieurs bâtiments d'un même type : lequel retirer ?"));
                for (const auto& [k, label] : kKinds) {
                    auto& list = cand[k];
                    if (list.size() < 2) continue;
                    int& chosen = metro.pick[k];
                    chosen = std::clamp(chosen, 0, static_cast<int>(list.size()) - 1);
                    for (std::size_t c = 0; c < list.size(); ++c) {
                        building_icon(k);
                        if (ImGui::RadioButton((trf("{} : île {}, empl. {}", {tr(label), i18n::num(list[c].first), i18n::num(list[c].second)}) + "##" + k + std::to_string(c)).c_str(), chosen == static_cast<int>(c)))
                            chosen = static_cast<int>(c);
                    }
                }
            }
            ImGui::Separator();
            ImGui::BeginDisabled(metro.target == 0);
            if (ImGui::Button(tr("Bâtir la Métropole"))) {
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
            if (!metro.conquest) {  // after a conquest, the Metropolis is mandatory: no cancelling
                ImGui::SameLine();
                if (ImGui::Button(tr("Annuler##metro"))) metro = {};
            }
            ImGui::End();
        }

        // --- Advanced movement (army): how many troops? -----------------------------------
        if (open_tpart) { ImGui::OpenPopup(tr("Déplacement avancé###armée")); open_tpart = false; }
        if (ImGui::BeginPopupModal(tr("Déplacement avancé###armée"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::Text(tr("L'armée compte %d troupes. Combien en emmener ? (toutes, ou une partie : les autres restent)"), tpart_total);
            ImGui::SetNextItemWidth(120);
            if (ImGui::BeginCombo(tr("Troupes"), std::to_string(tpart_n).c_str())) {
                for (int k = 1; k <= tpart_total; ++k)
                    if (ImGui::Selectable(std::to_string(k).c_str(), k == tpart_n)) tpart_n = k;
                ImGui::EndCombo();
            }
            if (ImGui::Button(tr("Déplacer (1 PO)"))) {
                send_action(act::move_troops(seat, tpart_origin, tpart_dest, tpart_n));
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button(tr("Annuler##tpart"))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        if (ui_shot_phase == "sphinx" && view && board && !pending.active) {  // demo for screenshots: Sphinx with a selection
            pending = {}; pending.active = true; pending.id = "sphinx";
            int k = 0;
            for (const auto& [cell, f] : view->fleets) if (f.first == seat && k++ == 0) pending.sph_fleets[cell] = 1;
            for (const auto& [i2, trp] : view->troops) if (trp.first == seat) { pending.sph_troops[i2] = 1; break; }
        }
        if (ui_shot_phase == "sylph" && view && board && !pending.active) {  // demo for screenshots: Zephyr, one step planned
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
        if (ui_shot_phase == "metro" && view && board && !metro.active) {  // demo for screenshots: Metropolis window
            for (const auto& [i2, owner] : view->island_owner)
                if (owner == seat) { metro = {}; metro.active = true; metro.island = i2; metro.slot = 0; metro.kind = "port"; break; }
        }
        if (ui_shot_phase == "combat" && view && board && !view->battle) {  // demo for screenshots (the battle is reinjected on every update)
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
        // --- Leave the game: close the connection and go back to the home screen; the seat stays recorded
        //     (`Reprendre ma place`), the other players see us disconnected.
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
            was_my_turn = false; reminded = false;  // when resuming one's seat, our turn is announced again
            toasts = {}; toasts.set_persistent(prefs.persistent_toasts); last_toast_id = 0;  // ids restart from 1
            window_title = "Iraklia";
            window.setTitle(window_title);
        };
        const ImVec2 screen_mid{static_cast<float>(window.getSize().x) / 2.f, static_cast<float>(window.getSize().y) / 2.f};
        // Home screen: as long as no game is in progress, the left third of the screen (the rest for the
        // illustrations slideshow): title, `Jouer` (connection, lobby) and `Réglages` tabs, `Quitter le jeu` at the bottom.
        if (!view && (!ui_shot_arg || ui_shot_phase == "attente" || ui_shot_phase == "reglages")) {
            const sf::Vector2f full(window.getSize());
            ImGui::SetNextWindowPos({0.f, 0.f});
            ImGui::SetNextWindowSize({std::round(full.x / 3.f), full.y});
            ImGui::SetNextWindowBgAlpha(0.96f);
            ImGui::Begin("##accueil", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                                                  ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings);
            if (g_big_font) ImGui::PushFont(g_big_font);
            ImGui::TextColored({0.86f, 0.72f, 0.42f, 1.f}, "Iraklia");
            if (g_big_font) ImGui::PopFont();
            if constexpr (sizeof(IRAKLIA_VERSION) > 1) ImGui::TextDisabled(tr("Version %s"), IRAKLIA_VERSION);
            else ImGui::TextDisabled("%s", tr("Version de développement"));
            ImGui::Spacing();
            if (ImGui::BeginTabBar("##accueil_onglets")) {
                if (ImGui::BeginTabItem(tr("Jouer###play"))) {
                    ImGui::Spacing();
                    if (in_room && started) ImGui::TextUnformatted(tr("La partie commence…"));
                    draw_connection_form();
                    if (in_room) {
                        ImGui::Spacing();
                        if (ImGui::Button(tr("Quitter le salon"))) leave_game();
                    }
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem(tr("Réglages###settings"))) {
                    ImGui::Spacing();
                    if (ImGui::CollapsingHeader(tr("Affichage###display"), ImGuiTreeNodeFlags_DefaultOpen)) draw_display_settings();
                    if (ImGui::CollapsingHeader(tr("Son###sound"))) draw_sound_settings();
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
#ifndef __EMSCRIPTEN__
            const float bottom = full.y - ImGui::GetFrameHeightWithSpacing() - ImGui::GetStyle().WindowPadding.y;
            if (ImGui::GetCursorPosY() < bottom) ImGui::SetCursorPosY(bottom);
            if (ImGui::Button(tr("Quitter le jeu"), {-FLT_MIN, 0.f})) window.close();
#endif
            ImGui::End();
        }
#ifndef __EMSCRIPTEN__
        // New version: a toast with its button, on the home screen only (never during a game or in a lobby).
        updates.poll();
        if (updates.step() == up::Session::Step::close) window.close();  // the updater waits for it
        if (ui_shot_arg && ui_shot_phase == "update" && updates.step() == up::Session::Step::available) updates.begin();  // development: as a click
        const bool offer = updates.step() == up::Session::Step::available || updates.step() == up::Session::Step::failed;
        if (offer && !view && !in_room) {
            ImGui::SetNextWindowPos({static_cast<float>(window.getSize().x) - 16.f, 16.f}, ImGuiCond_Always, {1.f, 0.f});
            ImGui::SetNextWindowBgAlpha(0.95f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.f, 12.f});
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.85f, 0.70f, 0.38f, 0.9f));
            ImGui::Begin("##update", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                                  ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoMove);
            const bool failed = updates.step() == up::Session::Step::failed;
            ImGui::TextColored({1.f, 0.82f, 0.35f, 1.f}, "%s", tr("Nouvelle version disponible"));
            ImGui::TextUnformatted(trf("Version {} (vous avez la {})", {updates.new_version(), IRAKLIA_VERSION}).c_str());
            if (failed) ImGui::TextColored({1.f, 0.42f, 0.38f, 1.f}, "%s", update_error(updates.error()));
            ImGui::Spacing();
            if (ImGui::Button(failed ? tr("Réessayer###update") : tr("Mettre à jour###update"), {150.f, 0.f})) updates.begin();
            ImGui::SameLine();
            if (ImGui::Button(tr("Plus tard"), {110.f, 0.f})) updates.dismiss();
            ImGui::End();
            ImGui::PopStyleColor();
            ImGui::PopStyleVar(2);
        }
        if (updates.step() == up::Session::Step::working) {
            using A = up::Session::Activity;
            ImGui::OpenPopup(tr("Mise à jour###updating"));
            ImGui::SetNextWindowPos(screen_mid, ImGuiCond_Always, {0.5f, 0.5f});
            if (ImGui::BeginPopupModal(tr("Mise à jour###updating"), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove)) {
                const char* what = tr("Préparation…");
                if (updates.activity() == A::repairing) what = tr("Réparation du programme de mise à jour…");
                if (updates.activity() == A::elevating) what = tr("Windows demande votre autorisation…");
                if (updates.activity() == A::downloading) what = tr("Téléchargement…");
                if (updates.activity() == A::unpacking) what = tr("Vérification…");
                ImGui::TextUnformatted(what);
                const bool measured = updates.activity() == A::downloading || updates.activity() == A::repairing;
                ImGui::ProgressBar(measured ? static_cast<float>(updates.percent()) / 100.f : updates.activity() == A::unpacking ? 1.f : 0.f, {360.f, 0.f});
                ImGui::TextDisabled("%s", tr("Le jeu se fermera puis se relancera tout seul."));
                if (ImGui::Button(tr("Annuler"), {120.f, 0.f})) updates.cancel();
                ImGui::EndPopup();
            }
        }
#endif
        // Escape menu, in game.
        if (view && pause_open) {
            ImGui::SetNextWindowPos(screen_mid, ImGuiCond_Always, {0.5f, 0.5f});
            ImGui::SetNextWindowBgAlpha(0.97f);
            ImGui::Begin(tr("Partie###menu"), &pause_open, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize |
                                                          ImGuiWindowFlags_NoSavedSettings);
            const ImVec2 wide{240.f, 34.f};
            if (ImGui::Button(tr("Reprendre"), wide)) pause_open = false;
            if (ImGui::Button(tr("Réglages"), wide)) { settings_open = true; pause_open = false; }
            if (ImGui::Button(tr("Historique (H)"), wide)) { show_history = true; pause_open = false; }
            if (ImGui::Button(tr("Quitter la partie"), wide)) open_leave_confirm = true;
            if (open_leave_confirm) { ImGui::OpenPopup(tr("Quitter la partie ?###leave")); open_leave_confirm = false; }
            if (ImGui::BeginPopupModal(tr("Quitter la partie ?###leave"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                ImGui::TextUnformatted(tr("Vous revenez à l'accueil. Votre place reste à vous :\n« Reprendre ma place » vous y ramène."));
                if (ImGui::Button(tr("Quitter"), {120.f, 0.f})) { ImGui::CloseCurrentPopup(); leave_game(); }
                ImGui::SameLine();
                if (ImGui::Button(tr("Rester"), {120.f, 0.f})) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            ImGui::End();
        }
        // Settings (Display, Sound), from the home screen or the Escape menu.
        if (settings_open) {
            ImGui::SetNextWindowPos(screen_mid, ImGuiCond_Appearing, {0.5f, 0.5f});
            ImGui::SetNextWindowSize({560.f, 600.f}, ImGuiCond_Appearing);
            ImGui::SetNextWindowBgAlpha(0.97f);
            ImGui::Begin(tr("Réglages###settings"), &settings_open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
            if (ImGui::BeginTabBar("##reglages")) {
                if (ImGui::BeginTabItem(tr("Affichage###display"))) { draw_display_settings(); ImGui::EndTabItem(); }
                if (ImGui::BeginTabItem(tr("Son###sound"))) { draw_sound_settings(); ImGui::EndTabItem(); }
                ImGui::EndTabBar();
            }
            ImGui::End();
        }

        // --- `Combat` window: assault details and retreat choice -----------------------------
        constexpr float kCombatLinger = 3.f;  // the battle scene stays long enough to read the result, then fades
        if (view && !view->battle && !combat.pending(anim_now) &&
            (combat.result.empty() || (combat.result_at >= 0.f && anim_now > combat.result_at + kCombatLinger)))
            combat = {};
        if (view && view->battle && combat.kind.empty()) {  // reconnecting mid-battle: rebuild the essentials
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
        if (retreat_pick && hovered && board)  // the hovered destination lights up in white
            for (std::size_t i = 0; i < combat.options.size(); ++i) {
                const auto& o = combat.options[i];
                const auto* t = board->tile_at(*hovered);
                if (o.is_array() ? iraklia::Hex{o.at(0).get<int>(), o.at(1).get<int>()} == *hovered : (t && t->land && t->island == o.get<int>()))
                    hover_option = static_cast<int>(i);
            }
        if (retreat_pick) {  // retreat choice banner, alone on screen with the board
            ImGui::SetNextWindowPos({static_cast<float>(window.getSize().x) / 2.f, 70.f}, ImGuiCond_Always, {0.5f, 0.f});
            ImGui::Begin("##fuir", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
            ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, "%s", tr("Fuir : cliquez la destination, éclairée en jaune."));
            ImGui::SameLine();
            if (ImGui::Button(tr("Annuler"))) retreat_pick = false;
            ImGui::End();
        }

        // --- Last island taken: buy the remaining creatures (docs/derniere-ile.md §6) ------------
        if (view && view->pending_clear_track && view->phase == "actions" && !pending.active) {
            ImGui::SetNextWindowPos({panel_w() + track_w() + 20.f, 12.f}, ImGuiCond_Appearing);
            ImGui::Begin("##vider_piste", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse);
            if (view->pending_clear_track == seat) {
                ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, "%s", tr("Dernière île prise : achetez toutes les créatures restantes de la piste."));
                ImGui::TextUnformatted(tr("Sinon un adversaire pourrait reprendre une Métropole et la partie continuerait."));
                ImGui::TextDisabled("%s", tr("Cliquez une créature de la piste ; son effet est obligatoire s'il est possible."));
            } else {
                ImGui::Text(tr("%s a pris une dernière île : il achète les créatures restantes de la piste."),
                            Pseudo(view->pending_clear_track).c_str());
            }
            ImGui::End();
        }

        // --- Creature summoning guide ---------------------------------------------------------------
        if (pending.active && view && !chimera_picking()) {  // Chimera: the choice is made in the gallery, without a panel
            ImGui::SetNextWindowPos({panel_w() + track_w() + 20.f, 12.f}, ImGuiCond_Appearing);
            ImGui::Begin("##appel", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse);
            const std::string& id = pending.id;
            ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, tr("Appel : %s (%d PO)"), iraklia::creature_name(id).c_str(), creature_price(pending.slot));
            auto players_buttons = [&](auto&& on_pick) {
                for (const auto& pl : view->players)
                    if (pl.id != seat && ImGui::Button((pseudo(pl.id) + "##cible" + std::to_string(pl.id)).c_str())) on_pick(pl.id);
            };
            if (id == "fates") {
                const int gain = board ? iraklia::income(*board, *view, seat) : 0;
                ImGui::TextUnformatted(tr("Vous touchez de nouveau vos revenus du début de cycle."));
                ImGui::TextColored({0.6f, 0.9f, 0.5f, 1.f}, tr("Gain : +%d PO (de %d à %d)"), gain, view->player(seat) && view->player(seat)->gold ? *view->player(seat)->gold : 0,
                                   (view->player(seat) && view->player(seat)->gold ? *view->player(seat)->gold : 0) + gain);
                if (ImGui::Button(trf("Appeler et toucher {} PO", {i18n::num(gain)}).c_str())) buy(act::fates_effect());
            } else if (id == "griffin") {
                ImGui::TextUnformatted(tr("Voler la moitié des PO de qui ?"));
                players_buttons([&](int pl) { buy(act::griffin_effect(pl)); });
            } else if (id == "dryad") {
                ImGui::TextUnformatted(tr("Voler un prêtre à qui ?"));
                players_buttons([&](int pl) { buy(act::dryad_effect(pl)); });
            } else if (id == "satyr") {
                if (pending.step == 0) {
                    ImGui::TextUnformatted(tr("Voler un philosophe à qui ?"));
                    players_buttons([&](int pl) {
                        const auto me = view->player(seat);
                        if (me && (me->philosophers + 1) / 4 > 0) { pending.target = pl; pending.step = 1; }
                        else buy(act::satyr_effect(pl));
                    });
                } else ImGui::TextUnformatted(tr("Ce philosophe devient une Métropole : cliquez l'île où la bâtir."));
            } else if (id == "harpy") ImGui::TextUnformatted(tr("Cliquez une île où un adversaire a des troupes (une des vôtres s'il n'y en a aucune)."));
            else if (id == "giant") {
                if (pending.step == 0) ImGui::TextUnformatted(tr("Cliquez l'île du bâtiment à détruire."));
                else {
                    ImGui::Text(tr("Île %d : quel bâtiment détruire ?"), pending.island_a);
                    const auto bs = view->buildings.find(pending.island_a);
                    if (bs != view->buildings.end())
                        for (std::size_t i = 0; i < bs->second.size(); ++i)
                            if (bs->second[i] && *bs->second[i] != "metropolis" && ImGui::Button((*bs->second[i] + "##" + std::to_string(i)).c_str()))
                                buy(act::giant_effect(pending.island_a, static_cast<int>(i)));
                }
            } else if (id == "minotaur" || id == "medusa" || id == "chiron") ImGui::TextUnformatted(tr("Cliquez l'île où poser la figurine."));
            else if (id == "pegasus") {
                if (pending.step == 0) ImGui::TextUnformatted(tr("Cliquez l'île de départ (vos troupes)."));
                else if (pending.step == 1) ImGui::Text(tr("Départ : île %d. Cliquez l'île d'arrivée."), pending.island_a);
                else {
                    const auto trp = view->troops.find(pending.island_a);
                    const int have = trp != view->troops.end() ? trp->second.second : 1;
                    ImGui::Text(tr("Île %d -> île %d"), pending.island_a, pending.island_b);
                    ImGui::SetNextItemWidth(120);
                    ImGui::InputInt(tr("Troupes"), &pending.count);
                    pending.count = std::clamp(pending.count, 1, std::max(1, have));
                    if (ImGui::Button(tr("Valider"))) buy(act::pegasus_effect(pending.island_a, pending.island_b, pending.count));
                }
            } else if (id == "siren")
                ImGui::TextUnformatted(pending.step == 0 ? tr("Cliquez une flotte adverse isolée.") : tr("Réserve vide : cliquez une de vos flottes (un navire y est repris)."));
            else if (id == "kraken") {
                if (!pending.syl_has_origin) ImGui::TextUnformatted(tr("Cliquez la case de mer où plonger le Kraken."));
                else {
                    ImGui::Text(tr("Kraken en (%d,%d), avance de %d case(s) (+%d PO)."), pending.syl_pos.x, pending.syl_pos.y,
                                static_cast<int>(pending.syl_steps.size()), static_cast<int>(pending.syl_steps.size()));
                    if (kraken_can_step())
                        ImGui::TextDisabled("%s", tr("Cliquez une case voisine pour avancer ; les flottes de toutes les cases traversées sont détruites."));
                    else
                        ImGui::TextColored({1.f, 0.6f, 0.5f, 1.f}, "%s", pending.syl_steps.size() >= kKrakenMaxPath ? tr("16 cases au plus : plongez ici.")
                                                                                                                   : tr("Plus assez d'or pour avancer : plongez ici."));
                    std::vector<iraklia::Hex> path;
                    for (const auto& st : pending.syl_steps) path.push_back(st.to);
                    if (ImGui::Button(tr("Plonger ici"))) buy(act::kraken_effect(pending.syl_origin, path));
                }
            }
            else if (id == "polyphemus") {
                if (pending.step == 0) ImGui::TextUnformatted(tr("Cliquez l'île où poser Polyphème : vous repousserez ensuite les flottes du rivage."));
                else {
                    ImGui::Text(tr("Polyphème sur l'île %d : %zu flotte(s) à repousser, dans l'ordre de votre choix."), pending.island_a, pending.poly_todo.size());
                    ImGui::TextDisabled("%s", tr("Pas de combat : une flotte va sur une mer voisine hors des rivages, sans autre couleur."));
                    ImGui::TextDisabled("%s", tr("Une flotte qui n'a nulle part où aller est détruite."));
                    if (pending.poly_sel) {
                        std::string where;
                        for (const auto& o : poly_options(*pending.poly_sel))
                            where += (where.empty() ? "" : ", ") + std::string("(") + std::to_string(o.x) + ", " + std::to_string(o.y) + ")";
                        ImGui::Text(tr("Flotte (%d, %d) : cliquez sa case d'arrivée parmi %s."), pending.poly_sel->x, pending.poly_sel->y, where.c_str());
                    } else ImGui::TextUnformatted(tr("Cliquez une flotte du rivage."));
                    for (const auto& [from, to] : pending.poly_pushes)
                        if (to) ImGui::BulletText("(%d, %d) -> (%d, %d)", from.x, from.y, to->x, to->y);
                        else ImGui::BulletText(tr("(%d, %d) détruite"), from.x, from.y);
                }
            }
            else if (id == "cyclops") {
                static const std::pair<const char*, const char*> kBuildings[] = {{"port", "Port"}, {"fortress", "Forteresse"}, {"temple", "Temple"}, {"university", "Université"}};
                if (pending.step == 0) ImGui::TextUnformatted(tr("Cliquez l'île (à vous) du bâtiment à remplacer."));
                else {
                    ImGui::Text(tr("Île %d : quel bâtiment remplacer ?"), pending.island_a);
                    const auto bs = view->buildings.find(pending.island_a);
                    if (bs != view->buildings.end() && pending.step == 1) {
                        for (std::size_t i = 0; i < bs->second.size(); ++i)
                            if (bs->second[i] && *bs->second[i] != "metropolis") {
                                building_icon(*bs->second[i], 26.f);
                                if (ImGui::Button((*bs->second[i] + "##c" + std::to_string(i)).c_str())) { pending.island_b = static_cast<int>(i); pending.step = 2; }
                            }
                    } else if (pending.step == 2) {
                        ImGui::Text(tr("Emplacement %d : remplacer par…"), pending.island_b);
                        for (const auto& [key, label] : kBuildings) {
                            const auto cur = bs != view->buildings.end() ? bs->second[static_cast<std::size_t>(pending.island_b)] : std::nullopt;
                            if (cur && *cur == key) continue;
                            building_icon(key, 26.f);
                            if (!ImGui::Button(tr(label))) continue;
                            std::set<std::string> kinds{key};  // types present after the replacement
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
                        ImGui::TextDisabled("%s", tr("Si cela réunit les 4 types, vous choisirez ensuite l'île de la Métropole."));
                    }
                }
            } else if (id == "sphinx") {
                ImGui::TextUnformatted(tr("Revendre à 2 PO l'unité (clic sur le plateau : +1 ; en rouge = revendu) :"));
                const auto me = view->player(seat);
                for (const auto& [cell, f] : view->fleets)
                    if (f.first == seat) {
                        int& n = pending.sph_fleets[cell];
                        ImGui::SetNextItemWidth(110);
                        ImGui::InputInt(trf("Flottes en ({},{})", {i18n::num(cell.x), i18n::num(cell.y)}).c_str(), &n);
                        n = std::clamp(n, 0, f.second);
                    }
                for (const auto& [isl, t] : view->troops)
                    if (t.first == seat) {
                        int& n = pending.sph_troops[isl];
                        ImGui::SetNextItemWidth(110);
                        ImGui::InputInt(trf("Troupes île {}", {i18n::num(isl)}).c_str(), &n);
                        n = std::clamp(n, 0, t.second);
                    }
                ImGui::SetNextItemWidth(110);
                ImGui::InputInt(tr("Prêtres"), &pending.sph_priests);
                pending.sph_priests = std::clamp(pending.sph_priests, 0, me ? me->priests : 0);
                ImGui::SetNextItemWidth(110);
                ImGui::InputInt(tr("Philosophes"), &pending.sph_philos);
                pending.sph_philos = std::clamp(pending.sph_philos, 0, me ? me->philosophers : 0);
                std::vector<iraklia::Hex> fl;
                std::vector<int> trp;
                for (const auto& [c, n] : pending.sph_fleets) for (int i = 0; i < n; ++i) fl.push_back(c);
                for (const auto& [c, n] : pending.sph_troops) for (int i = 0; i < n; ++i) trp.push_back(c);
                const int sold = static_cast<int>(fl.size() + trp.size()) + pending.sph_priests + pending.sph_philos;
                ImGui::Text(tr("Total : %d unité(s) = %d PO"), sold, 2 * sold);
                if (sold > 0 && ImGui::Button(tr("Revendre"))) buy(act::sphinx_effect(fl, trp, pending.sph_priests, pending.sph_philos));
            } else if (id == "sylph" && view && view->rules.zephyr_jump) {  // variant: a single move
                ImGui::TextWrapped("%s", tr("Un seul déplacement : tout ou partie d'une flotte, jusqu'à 10 cases. Cliquez une case où vous avez des navires, puis la case d'arrivée (en jaune ; en rouge, un adversaire à attaquer)."));
                if (pending.zep_sel && pending.zep_hops.empty()) {
                    const auto fleets = zephyr_fleets();
                    const auto f = fleets.find(*pending.zep_sel);
                    const int have = f == fleets.end() ? 0 : f->second.second;
                    ImGui::Text(tr("Case (%d,%d) : %d navire(s)"), pending.zep_sel->x, pending.zep_sel->y, have);
                    ImGui::SetNextItemWidth(110);
                    ImGui::InputInt(tr("Navires emmenés"), &pending.zep_count);
                    pending.zep_count = std::clamp(pending.zep_count, 1, std::max(1, have));
                }
                if (!pending.zep_hops.empty()) {
                    const auto& hp = pending.zep_hops.front();
                    ImGui::BulletText(tr("%d navire(s) (%d,%d) -> (%d,%d)"), hp.count, hp.from.x, hp.from.y, hp.to.x, hp.to.y);
                    if (ImGui::Button(tr("Annuler le déplacement"))) {
                        pending.zep_count = hp.count;
                        pending.zep_hops.clear();
                    } else if (ImGui::Button(tr("Appeler le Zéphyr"))) buy(act::sylph_effect(pending.zep_hops));
                }
            } else if (id == "sylph") {
                const int left = 10 - static_cast<int>(pending.zep_hops.size());
                ImGui::Text(tr("Pas restants : %d / 10"), left);
                ImGui::TextWrapped("%s", tr("Un pas emmène des navires d'une case à sa voisine. Cliquez une case où vous avez des navires, puis les cases voisines une à une ; entrer chez un adversaire ouvre un combat et termine le Zéphyr."));
                if (pending.zep_sel) {
                    const auto fleets = zephyr_fleets();
                    const auto f = fleets.find(*pending.zep_sel);
                    const int have = f == fleets.end() ? 0 : f->second.second;
                    ImGui::Text(tr("Case (%d,%d) : %d navire(s)"), pending.zep_sel->x, pending.zep_sel->y, have);
                    ImGui::SetNextItemWidth(110);
                    ImGui::InputInt(tr("Navires emmenés"), &pending.zep_count);

                    pending.zep_count = std::clamp(pending.zep_count, 1, std::max(1, have));
                }
                for (std::size_t i = 0; i < pending.zep_hops.size(); ++i) {
                    const auto& hp = pending.zep_hops[i];
                    ImGui::BulletText(tr("%d : %d navire(s) (%d,%d) -> (%d,%d)"), static_cast<int>(i + 1), hp.count, hp.from.x, hp.from.y,
                                      hp.to.x, hp.to.y);
                }
                if (!pending.zep_hops.empty() && ImGui::Button(tr("Annuler le dernier pas"))) {
                    pending.zep_sel = pending.zep_hops.back().from;
                    pending.zep_count = pending.zep_hops.back().count;
                    pending.zep_hops.pop_back();
                }
                if (!pending.zep_hops.empty() && ImGui::Button(tr("Appeler le Zéphyr"))) buy(act::sylph_effect(pending.zep_hops));
            }
            if (id == "chimera" && view->creature_discard.empty())
                ImGui::TextUnformatted(tr("La défausse est vide : la Chimère n'a rien à copier."));
            ImGui::Separator();
            // Official rule (FAQ): a possible effect is mandatory; with no target, the card is bought without effect.
            if (ImGui::Button(tr("Acheter sans effet"))) buy(act::no_effect());
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", tr("Seulement si l'effet est impossible (aucune cible), ou pour le Sphinx et le Zéphyr :\nun effet possible est obligatoire, même contre vous."));
            if (ImGui::Button(tr("Annuler"))) pending = {};
            ImGui::End();
        }
        if (pending.active && ui_shot_phase != "sphinx" && ui_shot_phase != "sylph" && !(view && view->phase == "actions" && view->actor() == seat)) pending = {};

        // Creature discard pile: overlay gallery (gallery_open), drawn with the game.

        // --- Creature card menu (right click) ---------------------------------------------------
        if (open_creature_ctx) { ImGui::OpenPopup("ctx_creature"); open_creature_ctx = false; }
        if (ImGui::BeginPopup("ctx_creature")) {
            const bool zeus = view && view->phase == "actions" && view->actor() == seat && view->acting_god() == std::optional<std::string>("zeus") &&
                              !(view->battle && view->battle->deciding);
            const auto me = view ? view->player(seat) : nullptr;
            const bool can_pay = me && me->gold && *me->gold >= 1;
            const bool filled = view && static_cast<std::size_t>(creature_ctx_slot) < view->creature_track.size() && view->creature_track[static_cast<std::size_t>(creature_ctx_slot)];
            if (!filled) ImGui::TextDisabled("%s", tr("Emplacement vide."));
            else {
                const std::string id = *view->creature_track[static_cast<std::size_t>(creature_ctx_slot)];
                const auto god = view->acting_god().value_or("");
                const bool my_turn_now = view->phase == "actions" && view->actor() == seat && !view->pending_metropolis && !(view->battle && view->battle->deciding);
                const int price = creature_price(creature_ctx_slot);
                const bool can_call = my_turn_now && god != "apollo" && me && me->gold && *me->gold >= price && creature_supported(id);
                const std::string label = trf("Appeler {} ({} PO)", {iraklia::creature_name(id), i18n::num(price)}) + (creature_supported(id) ? "" : tr(" - pas encore dans l'interface"));
                if (ImGui::MenuItem(label.c_str(), nullptr, false, can_call)) {
                    pending = {};
                    pending.active = true;
                    pending.slot = creature_ctx_slot;
                    pending.id = id;
                    pending.count = 1;
                }
                if (zeus && ImGui::MenuItem(tr("Remplacer cette créature (1 PO)"), nullptr, false, can_pay)) send_action(act::replace_creature(seat, creature_ctx_slot));
                if (!zeus) ImGui::TextDisabled("%s", tr("Remplacer : seulement quand Zeus joue."));
            }
            ImGui::EndPopup();
        }

        // --- Recruiting several units on the same hex/island -----------------------------------
        if (open_spawn) { ImGui::OpenPopup(tr("Recruter plusieurs###spawn")); open_spawn = false; }
        if (ImGui::BeginPopupModal(tr("Recruter plusieurs###spawn"), nullptr, ImGuiWindowFlags_AlwaysAutoResize) ) {
            if (!view || spawn_kind == Spawn::None) ImGui::CloseCurrentPopup();
            else {  // fleets only: several arrive together to attack; troops are recruited one at a time
                const auto me = view->player(seat);
                const int gold = me && me->gold ? *me->gold : 0;
                const auto res = iraklia::reserve_of(*view, seat);
                const int total = static_cast<int>(iraklia::prices::kFleet.size());
                const int max_n = std::max(1, std::min(total - view->turn_recruited, res.fleets));
                ImGui::Text(tr("Flottes à recruter en (%d, %d)"), spawn_hex.x, spawn_hex.y);
                ImGui::SetNextItemWidth(140);
                ImGui::InputInt(tr("Nombre"), &spawn_n);
                spawn_n = std::clamp(spawn_n, 1, max_n);
                const auto cost = iraklia::prices::recruit_cost(iraklia::prices::kFleet, view->turn_recruited, spawn_n);
                ImGui::Text(tr("Coût total : %d PO (maximum %d d'un coup)"), cost.value_or(0), max_n);
                ImGui::BeginDisabled(!cost || *cost > gold);
                if (ImGui::Button(tr("Recruter"))) {
                    send_action(act::recruit_fleets(seat, std::vector<iraklia::Hex>(static_cast<std::size_t>(spawn_n), spawn_hex)));
                    spawn_kind = Spawn::None;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button(tr("Annuler"))) { spawn_kind = Spawn::None; ImGui::CloseCurrentPopup(); }
            }
            ImGui::EndPopup();
        }

        // --- Context menu (right click) ---------------------------------------------------------
        if (open_ctx) { ImGui::OpenPopup("ctx"); open_ctx = false; }
        if (ImGui::BeginPopup("ctx")) {
            if (!ctx_hex || !view || !board) ImGui::CloseCurrentPopup();
            else {
                const auto& v = *view;
                const auto* tile = board->tile_at(*ctx_hex);
                const int isl = tile && tile->land ? tile->island : 0;
                const bool my_turn = v.phase == "actions" && v.actor() == seat && !v.pending_metropolis && !(v.battle && v.battle->deciding);
                const std::string god = v.acting_god().value_or("");
                if (isl) ImGui::Text(tr("Île %d (%d, %d)"), isl, ctx_hex->x, ctx_hex->y);
                else ImGui::Text(tr("Mer (%d, %d)"), ctx_hex->x, ctx_hex->y);
                ImGui::Separator();
                int shown = 0;
                auto item = [&](const std::string& label, bool enabled = true) { ++shown; return ImGui::MenuItem(label.c_str(), nullptr, false, enabled); };
                // A movement (Poseidon, Ares) costs 1 gold: price shown, item greyed if we cannot pay.
                const std::string move_price = trf(" ({} PO)", {i18n::num(iraklia::prices::kMove)});
                const bool can_move = v.player(seat) && v.player(seat)->gold && *v.player(seat)->gold >= iraklia::prices::kMove;
                const bool deciding = v.battle && v.battle->deciding && *v.battle->deciding == seat;
                if (deciding) {  // right click during a battle: continue or retreat to the targeted hex/island
                    ++shown;
                    ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, "%s", tr("Combat : votre décision"));
                    if (ImGui::MenuItem(tr("Continuer le combat (tenir bon)"))) send_action(act::stand(seat));
                    bool found = false;
                    for (const auto& o : combat.options) {
                        const bool here = o.is_array() ? (iraklia::Hex{o.at(0).get<int>(), o.at(1).get<int>()} == *ctx_hex) : (isl != 0 && o.get<int>() == isl);
                        if (!here) continue;
                        found = true;
                        if (ImGui::MenuItem(tr("Battre en retraite ici"))) {
                            if (o.is_array()) send_action(act::retreat_sea(seat, {o.at(0).get<int>(), o.at(1).get<int>()}));
                            else send_action(act::retreat_land(seat, o.get<int>()));
                        }
                    }
                    if (!found) ImGui::TextDisabled("%s", combat.options.empty() ? tr("Aucune retraite possible.") : tr("Retraite : clic droit sur une case éclairée en jaune."));
                } else if (!my_turn) ImGui::TextDisabled("%s", tr("Pas votre tour."));
                else if (god == "poseidon" && session.active) {  // advanced movement in progress: only `Avancer ici`
                    bool offered = false;
                    if (!isl && session.steps.size() < 3) {
                        std::set<iraklia::Hex> enemies;
                        for (const auto& [pos, f] : v.fleets) if (f.first != seat) enemies.insert(pos);
                        const std::set<iraklia::Hex> blocked = fleet_walls(v);
                        offered = iraklia::reachable_in(*board, session.pos, 1, enemies, blocked).count(*ctx_hex) > 0;
                        if (offered && item(tr("Avancer ici"))) {
                            session.steps.push_back({*ctx_hex, 0, 0});
                            session.pos = *ctx_hex;
                            if (enemies.count(*ctx_hex)) {  // entering an enemy hex ends the trip: sea battle
                                send_action(act::move_fleets(seat, session.origin, session.count, session.steps));
                                session = {};
                            }
                        }
                    }
                    if (!offered) ImGui::TextDisabled("%s", tr("Déplacement en cours : cliquez une mer voisine éclairée (ou Finir / Annuler)."));
                } else {
                    if (god == "poseidon" && fleet_origin && !isl) {
                        const auto it = fleet_reach.find(*ctx_hex);
                        if (it != fleet_reach.end()) {
                            const auto fl = v.fleets.find(*fleet_origin);
                            const int n = fl == v.fleets.end() ? 0 : fl->second.second;
                            std::vector<act::Step> steps;
                            for (const auto& c : it->second) steps.push_back({c, 0, 0});
                            if (n > 0 && item(tr("Déplacer") + move_price, can_move))
                                send_action(act::move_fleets(seat, *fleet_origin, n, steps));
                            // a lone ship too: hex by hex, it can pick up other ships on the way
                            if (n > 0 && item(tr("Déplacement avancé…") + move_price, can_move)) {
                                part_origin = *fleet_origin; part_total = n; part_n = 1; part_steps = steps; open_part = true;
                            }
                        }
                    }
                    if (god == "ares" && troop_origin && isl && isl != *troop_origin && troop_reach.count(isl)) {
                        const auto tl = v.troops.find(*troop_origin);
                        const int n = tl == v.troops.end() ? 0 : tl->second.second;
                        if (n > 0 && item(tr("Déplacer") + move_price, can_move))
                            send_action(act::move_troops(seat, *troop_origin, isl, n));
                        if (n > 1 && item(tr("Déplacement avancé…") + move_price, can_move)) {  // the others stay put
                            tpart_origin = *troop_origin; tpart_dest = isl; tpart_total = n; tpart_n = 1; open_tpart = true;
                        }
                    }
                    const auto me = v.player(seat);
                    const int gold = me && me->gold ? *me->gold : 0;
                    const auto res = iraklia::reserve_of(v, seat);
                    const auto owner_of = [&](int island) { const auto o = v.island_owner.find(island); return o == v.island_owner.end() ? 0 : o->second; };
                    if (god == "poseidon" && !isl) {
                        // A fleet can only appear on a sea next to one of our islands, free of enemies and of the Kraken.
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
                            const std::string price = *one ? trf("{} PO", {i18n::num(*one)}) : std::string(tr("gratuit"));
                            const std::string verb = enemy_here ? tr("Attaquer en recrutant une flotte") : tr("Recruter une flotte ici");
                            ++shown;
                            if (ImGui::MenuItem((verb + " (" + price + ")").c_str(), nullptr, false, *one <= gold))
                                send_action(act::recruit_fleets(seat, {*ctx_hex}));
                            // Several fleets at once only make sense for an attack: they arrive together.
                            if (enemy_here && iraklia::prices::recruit_cost(iraklia::prices::kFleet, v.turn_recruited, 2) && res.fleets > 1) {
                                ++shown;
                                if (ImGui::MenuItem(tr("Attaquer en recrutant plusieurs flottes…"))) {
                                    spawn_kind = Spawn::Fleets; spawn_hex = *ctx_hex; spawn_n = 2; open_spawn = true;
                                }
                            }
                        }
                    }
                    if (god == "ares" && isl && owner_of(isl) == seat) {
                        const auto one = iraklia::prices::recruit_cost(iraklia::prices::kTroop, v.turn_recruited, 1);
                        const auto trp = v.troops.find(isl);
                        const bool foreign_troops = trp != v.troops.end() && trp->second.first != seat;
                        if (one && res.troops > 0 && !foreign_troops) {
                            const std::string price = *one ? trf("{} PO", {i18n::num(*one)}) : std::string(tr("gratuit"));
                            ++shown;
                            if (ImGui::MenuItem(trf("Recruter une troupe ici ({})", {price}).c_str(), nullptr, false, *one <= gold))
                                send_action(act::recruit_troops(seat, {isl}));
                        }
                    }
                    if (isl && god != "apollo" && !god.empty() && owner_of(isl) == seat) {
                        const auto bs = v.buildings.find(isl);
                        // Slot i = hex i of the island (same order as the map). We build on the clicked hex if it is
                        // free, otherwise on the free hex closest to it.
                        int free_slot = -1;
                        if (bs != v.buildings.end()) {
                            const auto island_it = board->islands.find(isl);
                            const sf::Vector2f clicked = layout.to_screen(*ctx_hex);
                            float best = 1e9f;
                            for (std::size_t i = 0; i < bs->second.size(); ++i) {
                                // Slot 1 is blocked by a Metropolis that also occupies slot 0 (mirrors slots.is_blocked).
                                if (bs->second[i] || (i == 1 && bs->second[0] && *bs->second[0] == "metropolis")) continue;
                                float d = static_cast<float>(i);  // without the hex: the first free one
                                if (island_it != board->islands.end() && i < island_it->second.tiles.size()) {
                                    const sf::Vector2f at = layout.to_screen(island_it->second.tiles[i]) - clicked;
                                    d = at.x * at.x + at.y * at.y;
                                }
                                if (d < best) { best = d; free_slot = static_cast<int>(i); }
                            }
                        }
                        const char* bname = tr(god == "poseidon" ? "un port" : god == "ares" ? "une forteresse" : god == "zeus" ? "un temple" : "une université");
                        if (free_slot >= 0) {
                            ++shown;
                            const std::string kind = god == "poseidon" ? "port" : god == "ares" ? "fortress" : god == "zeus" ? "temple" : "university";
                            const auto build_at = [&](int slot) {
                                // The 4 types gathered give a Metropolis: we place it on this island.
                                std::set<std::string> kinds{kind};
                                for (const auto& [i2, slots] : v.buildings)
                                    if (owner_of(i2) == seat) for (const auto& b : slots) if (b) kinds.insert(*b);
                                const bool complete = kinds.count("port") && kinds.count("fortress") && kinds.count("temple") && kinds.count("university");
                                if (complete) {  // the 4th building is placed, then we choose the Metropolis island (dedicated window)
                                    metro = {}; metro.active = true; metro.island = isl; metro.slot = slot; metro.kind = kind;
                                } else send_action(act::build(seat, isl, slot));
                            };
                            const bool can_pay = gold >= iraklia::prices::kBuild;
                            building_icon(kind, 20.f);
                            if (ImGui::MenuItem(trf("Construire {} ici ({} PO)", {bname, i18n::num(iraklia::prices::kBuild)}).c_str(), nullptr, false, can_pay))
                                build_at(free_slot);
                            // Slots 0 and 1: those of the future Metropolis, which will overwrite what is built there.
                            const bool island_has_metro = std::ranges::any_of(bs->second, [](const auto& b) { return b && *b == "metropolis"; });
                            if (prefs.city_warning && !island_has_metro && bs->second.size() >= 2 && free_slot <= 1) {  // optional
                                ImGui::TextDisabled("%s", tr("Cette case sera recouverte par la future Métropole."));
                                for (std::size_t k = 2; k < bs->second.size(); ++k)
                                    if (!bs->second[k]) {
                                        if (ImGui::MenuItem(tr("Construire hors de la future Métropole"), nullptr, false, can_pay)) build_at(static_cast<int>(k));
                                        break;
                                    }
                            }
                        } else if (bs != v.buildings.end()) {
                            ++shown;
                            ImGui::TextDisabled("%s", tr("Aucun emplacement libre sur cette île."));

                        }
                    }
                    // Apollo: the first player places the cornucopia on one of their islands.
                    if (god == "apollo" && !v.apollo_order.empty() && v.apollo_order.front() == seat && isl && owner_of(isl) == seat) {
                        ++shown;
                        if (ImGui::MenuItem(tr("Poser la corne d'abondance ici"))) { apollo_island = isl; open_end_from_menu = true; }
                    }
                    if (god == "zeus" || god == "athena") {  // extra priest / philosopher (the first arrives on its own)
                        const auto cost = god == "zeus" ? iraklia::prices::recruit_cost(iraklia::prices::kPriest, v.turn_recruited, 1)
                                                        : iraklia::prices::recruit_cost(iraklia::prices::kPhilosopher, v.turn_recruited, 1);
                        if (cost && (god != "zeus" || priests_left() > 0)) {
                            ++shown;
                            const std::string price = *cost ? trf("{} PO", {i18n::num(*cost)}) : std::string(tr("gratuit"));
                            if (ImGui::MenuItem((god == "zeus" ? trf("Recruter un prêtre ({})", {price}) : trf("Recruter un philosophe ({})", {price})).c_str(), nullptr, false, *cost <= gold))
                                recruit_mind(god);
                        }
                    }
                    if (shown == 0) ImGui::TextDisabled("%s", tr("Aucune action possible ici."));
                    ImGui::Separator();
                    if (ImGui::MenuItem(tr("Terminer mon tour…"))) open_end_from_menu = true;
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
                ImGui::TextColored(info->figurine ? ImVec4{0.85f, 0.67f, 1.f, 1.f} : ImVec4{0.8f, 0.8f, 0.7f, 1.f}, "%s", info->figurine ? tr("Figurine (effet durable)") : tr("Effet immédiat"));
                ImGui::PushTextWrapPos(320.f);
                ImGui::TextWrapped("%s", iraklia::creature_effect(*info));
                ImGui::PopTextWrapPos();
            }
            ImGui::TextDisabled("%s", tr("Clic droit : actions"));
            ImGui::EndTooltip();
        }
        hovered.reset();
        if (board && !ImGui::GetIO().WantCaptureMouse && !gallery_open())
            hovered = layout.from_screen(*board, sf::Vector2f(sf::Mouse::getPosition(window)));
        if (ui_shot_phase == "hover" && view && board && !hovered) {  // demo for screenshots: an island with buildings, the tooltip next to it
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
                // the island's cornucopias: those of the map and those placed by Apollo
                const auto isl = board->islands.find(t->island);
                int horns = isl == board->islands.end() ? 0 : isl->second.horns;
                if (view) if (const auto x = view->extra_prosperity.find(t->island); x != view->extra_prosperity.end()) horns += x->second;
                ImGui::Text(tr("Île %d - %s"), t->island,
                            horns == 0 ? tr("aucune corne d'abondance") : trf(horns > 1 ? "{} cornes d'abondance" : "{} corne d'abondance", {i18n::num(horns)}).c_str());
            } else ImGui::TextUnformatted(t && t->horn ? tr("Mer - une corne d'abondance (+1 PO de revenu au joueur dont la flotte y est)")
                                                       : tr("Mer - pas de corne d'abondance"));
            if (view) {
                if (const auto f = view->fleets.find(*hovered); f != view->fleets.end())
                    ImGui::TextColored(imcolor(f->second.first), tr("%d flotte(s) de %s"), f->second.second, pseudo(f->second.first).c_str());
                if (t && t->land) {
                    if (const auto o = view->island_owner.find(t->island); o != view->island_owner.end() && o->second)
                        ImGui::TextColored(imcolor(o->second), tr("Propriétaire : %s%s"), pseudo(o->second).c_str(), o->second == seat ? tr(" (vous)") : "");
                    if (const auto trp = view->troops.find(t->island); trp != view->troops.end())
                        ImGui::TextColored(imcolor(trp->second.first), tr("%d troupe(s) de %s"), trp->second.second, pseudo(trp->second.first).c_str());
                    // The island's buildings, one slot per hex; the hovered hex's one is marked with an arrow.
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
                            if (b && building_icon(*b, 22.f)) ImGui::TextUnformatted(kNames.count(*b) ? tr(kNames.at(*b)) : b->c_str());
                            else if (b) ImGui::TextUnformatted(b->c_str());
                            else ImGui::TextDisabled("%s", blocked ? tr("occupé par la Métropole") : tr("emplacement libre"));
                        }
                    }
                }
            }
            ImGui::EndTooltip();
        }

        // Board and track: the previous state as long as the result sound has not started (see held_view).
        while (!held_steps.empty() && anim_now >= held_steps.front().until) held_steps.pop_front();
        const bool holding = !held_steps.empty() && held_steps.front().view && view;
        std::optional<iraklia::GameView> no_view;
        auto& held_view = holding ? held_steps.front().view : no_view;  // the step shown (after the swap: the real state)
        if (holding) std::swap(view, held_view);
        // Our displayed gold: that of the real state (not of the held board) minus the gained coins still in flight
        // (arrivals are removed from incoming_coins), so the counter goes up by one on each arrival.
        // Stolen coins: counted as long as they have not left, the counter goes down by one on each departure.
        const auto gold_shown = [&]() -> std::optional<int> {
            // Held board (a move's animations): the counter follows the real gold, not the previous state's, even
            // once the coins have flown off (otherwise it went back up to the old amount, then down again at the end).
            if (incoming_coins.empty() && lost_coins.empty() && !holding) return std::nullopt;
            const auto& live = holding ? held_view : view;
            const auto* me = live ? live->player(seat) : nullptr;
            if (!me || !me->gold) return std::nullopt;
            const auto leaving = std::ranges::count_if(lost_coins, [&](const LostCoin& c) { return anim_now < c.start; });
            return std::max(0, *me->gold - static_cast<int>(incoming_coins.size()) + static_cast<int>(leaving));
        };
        window.clear(sf::Color(18, 52, 86));  // sea
        iraklia::hover_spots().clear();
        const bool waiting_screen = !view && !art_dir.empty();
        if (waiting_screen) {  // while waiting for the game: the illustrations slideshow, full screen
            if (!showcase.scanned) {
                showcase.scanned = true;
                std::error_code ec;
                for (const auto& e : std::filesystem::directory_iterator(std::filesystem::path(art_dir) / "full", ec))
                    if (e.path().extension() == ".jpg") showcase.files.push_back(e.path());
                std::shuffle(showcase.files.begin(), showcase.files.end(), sound_rng);
                showcase.current = load_slide(0);
            }
            // A background tab runs very few frames, a sleeping computer none: that time is not caught up, otherwise
            // the slides would rush by, one per frame, when the player comes back.
            showcase.t += std::min(frame_dt.asSeconds(), 0.1f);
            if (showcase.t > kShowcaseSlide - kShowcaseFade && !showcase.next && showcase.files.size() > 1) {
                showcase.next = load_slide(showcase.index + 1);
                if (!showcase.next) {  // unreadable: removed from the slideshow, rather than reloaded on every frame
                    showcase.index %= showcase.files.size();
                    const std::size_t bad = (showcase.index + 1) % showcase.files.size();
                    showcase.files.erase(showcase.files.begin() + static_cast<std::ptrdiff_t>(bad));
                    if (bad < showcase.index) --showcase.index;  // the image shown keeps its place
                }
            }
            if (showcase.t >= kShowcaseSlide && showcase.next) {  // the next one continues its zoom: its age = fade duration
                showcase.current = std::move(showcase.next);
                showcase.next.reset();
                ++showcase.index;
                showcase.t -= kShowcaseSlide - kShowcaseFade;
            }
            window.clear(kShowcaseBg);
            // the right two thirds of the screen (the left third: the home screen)
            const sf::Vector2f full(window.getSize());
            const float left = std::round(full.x / 3.f);  // the left third: the home screen
            const sf::FloatRect free_area({left, 0.f}, {full.x - left, full.y});
            const sf::Vector2f ws = free_area.size, origin = free_area.position;
            // `backing`: a rectangle of the images' brown background under this one, at the same fade (the incoming image hides
            // the old one; where the old one sticks out, it fades away smoothly).
            const auto draw_slide = [&](const sf::Texture& tex, float alpha, float age, bool backing) {
                sf::Sprite sprite(tex);
                const sf::Vector2f ts(tex.getSize());
                const float scale = std::min(ws.x / ts.x, ws.y / ts.y) * (1.f + 0.04f * age / kShowcaseSlide);  // slight zoom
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
            if (showcase.next) draw_slide(*showcase.next, fade, showcase.t - (kShowcaseSlide - kShowcaseFade), true);  // on top, fading
            // the name, at the bottom (god or creature)
            if (!showcase.files.empty()) {
                const auto name_of = [&](std::size_t i) {
                    const std::string id = showcase.files[i % showcase.files.size()].stem().string();
                    if (id == "zeus" || id == "poseidon" || id == "ares" || id == "athena" || id == "apollo") return std::string(god_label(id));
                    if (id == "hades") return std::string(tr("Hadès"));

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
            // Battle being animated: the hex shows the emblem of both sides, even if the received state already has
            // no battle (a battle started and finished in the same update: immediate flight, elimination).
            // as soon as the attacking unit arrives on the hex (without animated movement: with the battle scene)
            const auto combat_arrived = [&] {
                const Mover* last = nullptr;  // the most recent movement to the battle hex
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
            // before the game: the map's starting positions, unless they will be drawn at random (they would mislead every seat)
            else iraklia::draw_board(window, *board, layout, hovered, !(in_room && room_rules.shuffle_starts));
            {   // Future Metropolis site: dotted outline on the island where one can build, hovered or targeted by the menu
                static std::map<int, float> city_hint;  // outline opacity, per island (fade in and out)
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
                {   // gold ring that opens and fades
                    const float rr = layout.size * (0.45f + 0.55f * u);
                    sf::CircleShape ring(rr, 48);
                    ring.setOrigin({rr, rr});
                    ring.setPosition(layout.to_screen(tile) + sf::Vector2f{0.f, layout.size * 0.12f});
                    ring.setFillColor(sf::Color(255, 210, 90, static_cast<std::uint8_t>(60.f * (1.f - u))));
                    ring.setOutlineColor(sf::Color(255, 220, 120, static_cast<std::uint8_t>(230.f * (1.f - u))));
                    ring.setOutlineThickness(3.f);
                    window.draw(ring);
                }
                const float out = std::clamp(t / 0.5f, 0.f, 1.f);  // the old one: spins, shrinks, fades
                if (out < 1.f) iraklia::draw_building(window, layout, tile, sw.from, 1.f - 0.8f * out, 1.f - out, 180.f * out * out);
                const float in = std::clamp((t - 0.4f) / 0.6f, 0.f, 1.f);  // the new one: springs up, overshoots a little, settles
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
            if (metro.active && view)  // possible islands for the Metropolis (yellow), chosen island (white)
                for (const int i2 : metro_islands())
                    if (const auto it = board->islands.find(i2); it != board->islands.end())
                        for (const auto& t : it->second.tiles) glow(t, i2 == metro.target ? sf::Color(255, 255, 255, 150) : sf::Color(255, 230, 80, 120), 0.55f);
            if (pending.active && pending.id == "sphinx" && view) {  // Sphinx: units that can be sold back (light), chosen units (red, with the number)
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
                for (const auto& [isl2, trp] : view->troops) {
                    if (trp.first != seat) continue;
                    const auto it = pending.sph_troops.find(isl2);
                    const int n = it == pending.sph_troops.end() ? 0 : it->second;
                    if (const auto bi = board->islands.find(isl2); bi != board->islands.end() && !bi->second.tiles.empty()) {
                        for (const auto& tile : bi->second.tiles) glow(tile, n > 0 ? sf::Color(255, 70, 50, 130) : sf::Color(255, 255, 255, 50), 0.55f);
                        if (n > 0) badge(layout.to_screen(bi->second.tiles.front()), n);
                    }
                }
            }
            if (pending.active && pending.id == "sylph" && view) {  // Zephyr: planned steps, chosen hex and neighbours
                for (const auto& hp : pending.zep_hops) {
                    glow(hp.from, sf::Color(120, 255, 140, 90), 0.3f);
                    glow(hp.to, sf::Color(120, 255, 140, 170), 0.4f);
                }
                const auto fleets = zephyr_fleets();
                for (const auto& [cell, fl] : fleets) {  // fleets after the planned steps, where they differ
                    const auto now = view->fleets.find(cell);
                    if (now != view->fleets.end() && now->second == fl) continue;
                    if (fl.second > 0) glow(cell, sf::Color(120, 255, 140, 200), 0.25f);
                }
                if (pending.zep_sel && !zephyr_closed() && view->rules.zephyr_jump) {  // variant: the whole reach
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
            // Thick arrow from one hex to another (head at the destination).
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
                // Polyphemus: fleets to push back (yellow), fleet in hand (white) and its possible hexes (green),
                // pushes already decided (arrow), destroyed fleets (red).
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
                // Kraken: starting hex (white), path as arrows, hexes to advance one step into (green, 1 gold each).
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
                    for (int i = 0; i < 6 && kraken_can_step(); ++i) {  // no more gold: no more hexes offered
                        const iraklia::Hex n{pending.syl_pos.x + kNx[i], pending.syl_pos.y + kNy[i]};
                        const auto* t = board->tile_at(n);
                        if (!t || t->land) continue;
                        const bool hv = hovered && *hovered == n;
                        glow(n, sf::Color(90, 230, 110, hv ? 200 : 110), 0.5f);
                        if (hv) arrow(pending.syl_pos, n, sf::Color(170, 255, 180, 200));
                    }
                }
            }
            if (bad_click.t < kBadClickSeconds) {  // bad click: the hex glows red then fades
                const float k = 1.f - bad_click.t / kBadClickSeconds;
                glow(bad_click.where, sf::Color(235, 35, 25, static_cast<std::uint8_t>(190.f * k)), 0.6f);
            }
            if (sel_island && !fleet_origin)  // selected island: all its hexes
                if (const auto it = board->islands.find(sel_island); it != board->islands.end())
                    for (const auto& t : it->second.tiles) glow(t, sf::Color(255, 255, 255, 60), 0.55f);
            for (const auto& [cell, path] : fleet_reach) glow(cell, sf::Color(255, 230, 80, 140), 0.45f);
            if (flash.t >= 0.f && flash.t < kFlashSeconds && !flash.where.is_null()) {  // battle round: red zone that rises then falls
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
            if (view && view->battle) {  // battle location in red, possible retreats in yellow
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
                // Battle scene, above its hex: both sides (emblem and strength), each assault's dice
                // rolling until the clash, the losing army shakes, the one with nobody left fades.
                const bool sea = combat.kind == "sea";
                // The real state: the board may show a held state from before the battle (held_steps), with no battle.
                const auto& live_view = holding ? held_view : view;
                const iraklia::BattleInfo* live_battle = live_view && live_view->battle ? &*live_view->battle : nullptr;
                const bool over = !combat.result.empty() && combat.result_at >= 0.f;  // battle over (result scheduled)
                sf::Vector2f c{0.f, 0.f};
                if (sea && combat.where.is_array()) c = layout.to_screen({combat.where.at(0).get<int>(), combat.where.at(1).get<int>()});
                else if (const auto it = combat.where.is_number() ? board->islands.find(combat.where.get<int>()) : board->islands.end();
                         it != board->islands.end() && !it->second.tiles.empty()) {
                    for (const auto& t : it->second.tiles) c += layout.to_screen(t);
                    c /= static_cast<float>(it->second.tiles.size());
                }
                // assault in progress or last shown, and the strengths before the first one
                const CombatLine* cur = nullptr;
                for (const auto& l : combat.lines) if (l.cue < 0 && l.roll_at >= 0.f && l.roll_at <= anim_now) cur = &l;
                int a_count = combat.attackers0 > 0 ? combat.attackers0 : (live_battle ? live_battle->attackers : 0);
                int d_count = 0;
                if (!combat.lines.empty()) d_count = combat.lines.front().d_before;
                else if (sea && combat.where.is_array()) {
                    if (const auto f = view->fleets.find({combat.where.at(0).get<int>(), combat.where.at(1).get<int>()}); f != view->fleets.end()) d_count = f->second.second;
                } else if (combat.where.is_number())
                    if (const auto trp = view->troops.find(combat.where.get<int>()); trp != view->troops.end()) d_count = trp->second.second;
                if (!combat.lines.empty() && !cur) a_count = combat.lines.front().a_before;
                const bool rolling = cur && anim_now < cur->reveal;
                if (cur) { a_count = rolling ? cur->a_before : cur->a_left; d_count = rolling ? cur->d_before : cur->d_left; }
                // fade of the whole scene at the end, after the result
                float stage_alpha = std::clamp((anim_now - combat.appear_at) / iraklia::snd::kCombatAppear, 0.f, 1.f);  // fade in
                if (over)
                    stage_alpha *= std::clamp(1.f - (anim_now - (combat.result_at + kCombatLinger - 0.6f)) / 0.6f, 0.f, 1.f);
                const float R = std::max(18.f, layout.size * 0.95f);
                const float gap = R * 2.1f;
                float top_y = c.y - layout.size * 1.4f - R * 1.6f;
                if (top_y < R * 1.5f) top_y = c.y + layout.size * 1.4f + R;  // too high: below the hex
                const sf::Vector2f a_pos{c.x - gap, top_y}, d_pos{c.x + gap, top_y};
                {   // the whole board darkens, except the battle location (fading with the scene)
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
                        // softened edge: a ring from the hex edge (veil removed) outwards (full veil)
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
                // a side: emblem (faded through a texture), shaking if it just lost, erased if empty
                // die: square with rounded corners, origin at the centre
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
                static sf::RenderTexture med;  // a side's emblem, to fade it (smoothed like the window)
                const auto side = [&](sf::Vector2f at, int player, int count, int before, bool retreated) {
                    float alpha = stage_alpha, dx = 0.f;
                    if (cur && !rolling) {
                        const float t = anim_now - cur->reveal;
                        if (before > count && t < 0.5f) dx = std::sin(t * 70.f) * R * 0.14f * (1.f - t / 0.5f);  // it just lost
                        if (count <= 0) alpha *= std::clamp(1.f - (t - 0.35f) / 0.7f, 0.f, 1.f);                   // nobody left
                    }
                    if (retreated && combat.result_at >= 0.f && anim_now >= combat.result_at)
                        alpha *= std::clamp(1.f - (anim_now - combat.result_at) / 0.7f, 0.f, 1.f);
                    if (alpha <= 0.f) return;
                    auto px = static_cast<unsigned>(std::ceil(R * 3.f));
                    px += px % 2;  // centre on a whole pixel: nothing resampled
                    if (med.getSize().x != px) smooth_render_texture(med, px);
                    med.clear(sf::Color::Transparent);
                    const sf::Vector2f mid{static_cast<float>(px / 2), static_cast<float>(px / 2)};
                    const sf::Font* numbers = digits ? digits : &font;  // the font of the board's unit counts
                    if (sea) iraklia::draw_fleet(med, mid, R, player, std::max(count, 0), numbers);
                    else iraklia::draw_army(med, mid, R, player, std::max(count, 0), numbers);
                    med.display();
                    sf::Sprite sp(med.getTexture());
                    sp.setOrigin(mid);
                    sp.setPosition({std::round(at.x + dx), std::round(at.y)});
                    sp.setColor(sf::Color(255, 255, 255, static_cast<std::uint8_t>(255.f * alpha)));
                    window.draw(sp);
                    if (cur && !rolling && before > count) {  // red `−1` rising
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
                // the dice: reel (faces 0, 0, 1, 1, 2, 3) during their sound, then the real value and the total
                if (!cur)  // before the first assault: the dice, empty, appear with the scene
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
                        // Reel: the six faces scroll from top to bottom at constant speed, the first entering from
                        // the top; the start is random (fixed for this assault) and the reel stops on the
                        // real value at the moment of the clash.
                        const float roll_end = std::max(cur->roll_at + 0.3f, cur->reveal - 0.2f);
                        // constant speed: the duration sets the number of faces scrolled, the start follows from it
                        constexpr float kFacesPerSecond = 11.f;
                        const float dur = roll_end - cur->roll_at;
                        const auto last = static_cast<std::size_t>(std::max(6.f, std::round(kFacesPerSecond * dur) - 1.f));
                        std::vector<std::size_t> targets;  // faces bearing the value (two for 0 and 1)
                        for (std::size_t f = 0; f < kFaces.size(); ++f) if (kFaces[f] == value) targets.push_back(f);
                        if (targets.empty()) targets.push_back(0);
                        const std::size_t target = targets[(static_cast<unsigned>(cur->roll_at * 997.f) + static_cast<unsigned>(salt)) % targets.size()];
                        const std::size_t start = (target + kFaces.size() * 8 - last % kFaces.size()) % kFaces.size();
                        const float travel = static_cast<float>(last + 1);  // in faces: face `last` ends at the centre
                        const float prog = std::clamp((anim_now - cur->roll_at) / std::max(dur, 0.01f), 0.f, 1.f) * travel;
                        const sf::Vector2f p{at.x, at.y + R * 1.55f};
                        auto sq = rounded_die(s);
                        sq.setPosition(p);
                        sq.setFillColor(sf::Color(255, 255, 255, static_cast<std::uint8_t>(255.f * stage_alpha)));
                        const auto pc = iraklia::player_color(player);
                        sq.setOutlineColor(sf::Color(pc.r, pc.g, pc.b, static_cast<std::uint8_t>(255.f * stage_alpha)));
                        sq.setOutlineThickness(3.f);
                        window.draw(sq);
                        static sf::RenderTexture reel;  // the inside of the die: digits clipped at its edges
                        auto px = static_cast<unsigned>(std::ceil(s));
                        px += px % 2;
                        if (reel.getSize().x != px) smooth_render_texture(reel, px);
                        const float half_px = static_cast<float>(px / 2);
                        reel.clear(sf::Color::Transparent);
                        const unsigned glyph = static_cast<unsigned>(s * 0.7f);
                        for (int k = static_cast<int>(prog) - 2; k <= static_cast<int>(prog) + 1; ++k) {
                            if (k < 0 || k > static_cast<int>(last)) continue;
                            const float y = (prog - static_cast<float>(k) - 1.f) * s;  // 0: at the centre; negative: above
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
                        if (!rolling) {  // total: gold for the assault's winner, red for the loser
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
                    if (cur->bonus > 0) {  // island defence (fortress…): `+N` next to the defender's die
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
                // the result, below the scene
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
                    // someone else decides: `hésite…` below their army
                    const sf::Vector2f his = *live_battle->deciding == combat.attacker ? a_pos : d_pos;
                    const std::string kHesitates = tr("hésite…");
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
                // our decision: `Fuir` and `Combattre` below our army
                if (live_battle && live_battle->deciding == seat && !combat.pending(anim_now)) {
                    const sf::Vector2f mine = seat == combat.attacker ? a_pos : d_pos;
                    ImGui::SetNextWindowPos({mine.x, mine.y + R * (cur ? 3.f : 1.25f)}, ImGuiCond_Always, {0.5f, 0.f});
                    ImGui::Begin("##decision", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                                            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
                    ImGui::BeginDisabled(combat.options.empty());
                    if (ImGui::Button(tr("Fuir"))) retreat_pick = true;
                    ImGui::EndDisabled();
                    if (combat.options.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                        ImGui::SetTooltip("%s", tr("Aucune retraite possible."));
                    ImGui::SameLine();
                    if (ImGui::Button(tr("Combattre"))) send_action(act::stand(seat));

                    ImGui::End();
                }
            }
            if (fleet_origin) glow(*fleet_origin, sf::Color(255, 255, 255, 90), 0.62f);
            if (session.active) {  // path already travelled: dots and line
                glow(session.origin, sf::Color(255, 255, 255, 120), 0.5f);
                for (const auto& st : session.steps) glow(st.to, sf::Color(120, 255, 140, 170), st.to == session.pos ? 0.5f : 0.3f);
                if (view && session.steps.size() < 3) {  // hexes we can advance to
                    std::set<iraklia::Hex> enemies;
                    for (const auto& [pos, f] : view->fleets) if (f.first != seat) enemies.insert(pos);
                    const std::set<iraklia::Hex> blocked = fleet_walls(*view);
                    for (const auto& [cell, path] : iraklia::reachable_in(*board, session.pos, 1, enemies, blocked))
                        glow(cell, sf::Color(255, 230, 80, 140), 0.4f);
                }
            }
            // Preview: the path to the hovered hex.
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
        if (board && view && metro.active) {  // Metropolis: everything greyed except the chosen island and the kept buildings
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
                                    // Recruits bought this turn: one mark per slot, set as soon as the view shows it bought or
                                    // its first coin leaves (both can happen in either order when a bot
                                    // chains moves). It is only released when the turn passes to another god: the held view
                                    // from before the purchase does not release it. Released: the grey goes, the coins come back.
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
                                        for (auto& c : recap_coins)  // its departed coins no longer empty it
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
                                    for (const auto& c : recap_coins) {  // coins gone, or waiting to go, for each recruit being paid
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
                                        e.hidden = e.pending = 0;  // all the coins come back
                                        e.grey = 1.f - std::clamp((anim_now - m.released_at) / kGreyFade, 0.f, 1.f);
                                        for (int i = 0; i < price_of(m.god, m.cell); ++i)
                                            e.appear.push_back((anim_now - m.coins_at - kCoinReturnGap * static_cast<float>(i)) / kCoinReturn);
                                    }
                                    return out;
                                }());
            if (shuffling && anim_now - shuffle_at > kShuffleSeconds) shuffling = false;
        }
        // End of bidding: offering pawns, then their coins flying off.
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
                const float rise = 1.f - (1.f - u) * (1.f - u);  // fast, then slower and slower
                const float size = 26.f * (1.f + 0.45f * u);       // grows a little
                sf::Sprite sprite(*coin_tex);
                const auto ts = sf::Vector2f(coin_tex->getSize());
                sprite.setOrigin(ts / 2.f);
                sprite.setScale({size / ts.x, size / ts.y});
                sprite.setPosition({c.from.x, c.from.y - 70.f * rise});
                sprite.setColor(sf::Color(255, 255, 255, static_cast<std::uint8_t>(255.f * (1.f - u) * std::min(1.f, u * 8.f + 0.4f))));
                window.draw(sprite);
            }
            if (view && !incoming_coins.empty()) {  // gains: the reverse, faster and faster towards the reserve coin
                const sf::Vector2f to = iraklia::reserve_coin_center(track_area());
                for (const auto& c : incoming_coins) {
                    const float u = (anim_now - c.start) / kCoinFall;
                    if (u < 0.f || u > 1.f) continue;
                    const float size = 26.f * (1.f + 0.45f * (1.f - u));  // arrives large, shrinks
                    sf::Sprite sprite(*coin_tex);
                    const auto ts = sf::Vector2f(coin_tex->getSize());
                    sprite.setOrigin(ts / 2.f);
                    sprite.setScale({size / ts.x, size / ts.y});
                    sprite.setPosition({to.x, to.y - 70.f * (1.f - u * u)});
                    sprite.setColor(sf::Color(255, 255, 255, static_cast<std::uint8_t>(255.f * std::min(1.f, u * 4.f))));
                    window.draw(sprite);
                }
            }
            for (const auto& c : recap_coins) {  // recruitment: the coin leaves the god's aid, rises and fades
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
            if (view && !lost_coins.empty()) {  // theft: the coin rises shaking, pales and evaporates
                const sf::Vector2f from = iraklia::reserve_coin_center(track_area());
                for (std::size_t i = 0; i < lost_coins.size(); ++i) {
                    const float u = (anim_now - lost_coins[i].start) / kCoinVanish;
                    if (u < 0.f || u > 1.f || lost_coins[i].kind == Loss::offering) continue;
                    if (lost_coins[i].kind == Loss::spent) {  // spending: the reverse of a gain, it rises fast and fades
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
                    const float size = 26.f * (1.f + 0.6f * u);  // expands while dissipating
                    const float sway = 7.f * std::sin(u * 9.f + static_cast<float>(i) * 1.7f) * u;
                    sf::Sprite sprite(*coin_tex);
                    const auto ts = sf::Vector2f(coin_tex->getSize());
                    sprite.setOrigin(ts / 2.f);
                    sprite.setScale({size / ts.x, size / ts.y});
                    sprite.setRotation(sf::degrees(25.f * u * (i % 2 ? 1.f : -1.f)));
                    sprite.setPosition({from.x + sway, from.y - 60.f * u});
                    const auto grey = static_cast<std::uint8_t>(255.f - 110.f * u);  // the gold tarnishes
                    sprite.setColor(sf::Color(grey, grey, grey, static_cast<std::uint8_t>(255.f * (1.f - u) * (1.f - u))));
                    window.draw(sprite);
                }
            }
        }
        // Moving units, on top of the held board (see held_view).
        if (board)
            for (const auto& mv : movers) {
                const float u = std::clamp((anim_now - mv.start) / std::max(mv.duration, 0.01f), 0.f, 1.f);
                if (anim_now < mv.start && !(mv.waits_from >= 0.f && anim_now >= mv.waits_from)) continue;  // u = 0: at its start
                // arrival on a battle hex: the emblem of both sides replaces it (draw_game)
                if (u >= 1.f && !combat.kind.empty() && !combat.where.is_null() &&
                    !(!combat.result.empty() && combat.result_at >= 0.f && anim_now >= combat.result_at)) {
                    const bool here = mv.fleet ? (combat.where.is_array() && !mv.path.empty() &&
                                                  mv.path.back() == iraklia::Hex{combat.where.at(0).get<int>(), combat.where.at(1).get<int>()})
                                               : (combat.where.is_number() && mv.to_island == combat.where.get<int>());
                    if (here) continue;
                }
                sf::Vector2f at;
                if (mv.fleet) {
                    // the whole trip in a single movement, eased only at start and arrival (not at the junctions
                    // between chained steps)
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
                    at = a + (b - a) * e + sf::Vector2f{0.f, -lift * 4.f * e * (1.f - e)};  // an arc, from island to island
                    iraklia::draw_army(window, at, layout.size, mv.player, mv.count, digits);
                }
            }
        // Kraken: glide (or rising up), then shaking and ripples if it devours fleets.
        if (board)
            for (const auto& k : kraken_anims) {
                const float t = anim_now - k.start;
                if (t < 0.f) continue;
                const float glide = k.glide;
                const auto smooth = [](float x) { x = std::clamp(x, 0.f, 1.f); return x * x * (3.f - 2.f * x); };
                const auto to = layout.to_screen(k.to);
                sf::Vector2f at = to;
                float scale = 1.f, alpha = 1.f;
                if (!k.route.empty()) {  // dive, resurfacing, then the path hex by hex
                    const float surf = iraklia::snd::kKrakenSurface, step = iraklia::snd::kKrakenStep;
                    if (t < surf) {
                        const float e = smooth(t / surf);
                        if (k.from && *k.from != k.route.front())  // it sinks at its old hex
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
                if (k.eats && t > glide) {  // the hex shakes, ripples spread out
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
        // Summoned creature: its card large in the middle of the board (for everyone); the Chimera tears in two over
        // the creature it replays. The board, frozen underneath, waits for the end (see show_card).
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
            // a card: gold frame, illustration; `part`: 0 whole, -1 left half, +1 right half (torn)
            const auto draw_card = [&](const std::string& id, sf::Vector2f c, float scale, float alpha, int part, float shift, float angle) {
                const auto a = static_cast<std::uint8_t>(255.f * std::clamp(alpha, 0.f, 1.f));
                sf::Transform trp;
                trp.translate(c + sf::Vector2f{shift, 0.f}).rotate(sf::degrees(angle)).scale({scale, scale});
                const float w = cw, h = ch, b = 6.f;
                // irregular edge of the tear (the same for both halves), in fractions of the width
                constexpr std::array<float, 9> jag = {0.50f, 0.46f, 0.55f, 0.48f, 0.53f, 0.44f, 0.52f, 0.47f, 0.51f};
                const auto edge_x = [&](std::size_t i) { return -w / 2.f - b + (w + 2.f * b) * jag[i]; };
                const auto edge_y = [&](std::size_t i) { return -h / 2.f - b + (h + 2.f * b) * static_cast<float>(i) / (jag.size() - 1); };
                // Drawn in ImGui's top layer: the card goes in front of toasts and windows.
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
                            const sf::Vector2f p = trp.transformPoint({x, y});
                            verts.push_back({ImVec2{p.x, p.y}, uv(x, y)});
                        }
                    }
                    if (tex) {  // same texture id as ImGui-SFML: the OpenGL name
                        ImTextureID id{};
                        const unsigned handle = tex->getNativeHandle();
                        std::memcpy(&id, &handle, sizeof(handle));
                        dl->PushTextureID(id);
                    }
                    dl->PrimReserve(static_cast<int>(verts.size()), static_cast<int>(verts.size()));
                    for (const auto& [p, t] : verts) dl->PrimVtx(p, t, c32);
                    if (tex) dl->PopTextureID();
                };
                quad_strip(sf::Color(212, 175, 90, a), nullptr, b);         // gold frame
                quad_strip(sf::Color(26, 20, 18, a), nullptr, b - 2.f);     // dark rule
                quad_strip(sf::Color(255, 255, 255, a), iraklia::art_texture(id), 0.f);
            };
            const float scale = 0.7f + 0.3f * in;
            if (!tear) {
                draw_card(show.creature, mid, scale, in * out, 0, 0.f, 0.f);
            } else {
                const float u = ease((t - iraklia::snd::kChimeraTear) / 0.6f);  // tear
                draw_card(show.under, mid, 1.f, std::min(1.f, (t - iraklia::snd::kChimeraTear + 0.15f) / 0.3f) * out, 0, 0.f, 0.f);
                if (u < 1.f) {
                    draw_card("chimera", mid, scale, (1.f - u) * in, -1, -u * cw * 0.6f, -u * 9.f);
                    draw_card("chimera", mid, scale, (1.f - u) * in, +1, u * cw * 0.6f, u * 9.f);
                }
            }
            // creature name below the card
            const std::string name = iraklia::creature_name(tear && t > iraklia::snd::kChimeraTear ? show.under : show.creature);
            // sharp font at its size (28 px, that of the banner titles), on a dark rounded background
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
        if (holding) std::swap(view, held_view);  // the rest (buttons, windows) follows the real state
        // --- `Fin de tour` button: strip below the board, with confirmation ------------------------
        const bool can_end_turn = view && view->phase == "actions" && view->actor() == seat && !view->pending_metropolis && !view->pending_clear_track && !(view->battle && view->battle->deciding);
        auto first_apollo = [&] { return view && view->places_cornucopia(seat); };  // no island: no cornucopia to place
        auto mine = [&](int isl) { return view && isl > 0 && view->island_owner.contains(isl) && view->island_owner.at(isl) == seat; };
        auto apollo_choice = [&] { return mine(apollo_island) ? apollo_island : mine(sel_island) ? sel_island : 0; };  // chosen island, otherwise the selection (one's own)
        auto ask_end_turn = [&] {
            if (first_apollo() && apollo_choice() <= 0) say(tr("Sélectionnez d'abord une de vos îles (corne d'abondance d'Apollon), puis terminez le tour."));
            else open_confirm_end = true;
        };
        // --- Turn buttons, stacked bottom right, all the same size: recruit one more priest or
        //     philosopher, undo the last move, undo everything (`Recommencer le tour`, or `Revenir
        //     après …` when an irreversible move closed undo), and `Fin de tour`. ----------------
        if (can_end_turn && view) {
            const float bottom = static_cast<float>(window.getSize().y) - log_h() - 8.f;
            ImGui::SetNextWindowPos({static_cast<float>(window.getSize().x) - 12.f, bottom}, ImGuiCond_Always, {1.f, 1.f});
            ImGui::PushStyleColor(ImGuiCol_WindowBg, {0.f, 0.f, 0.f, 0.f});
            ImGui::PushStyleColor(ImGuiCol_Border, {0.f, 0.f, 0.f, 0.f});
            ImGui::Begin("##boutons_du_tour", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize |
                                                           ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground);
            const ImVec2 button{kTurnButtonW, kTurnButtonH};
            // Recruit one more priest / philosopher (Zeus, Athena), with its icon.
            const std::string g = view->acting_god().value_or("");
            if (!metro.active && (g == "zeus" || g == "athena")) {
                const auto cost = g == "zeus" ? iraklia::prices::recruit_cost(iraklia::prices::kPriest, view->turn_recruited, 1)
                                              : iraklia::prices::recruit_cost(iraklia::prices::kPhilosopher, view->turn_recruited, 1);
                const auto me = view->player(seat);
                if (cost && *cost > 0 && (g != "zeus" || priests_left() > 0)) {
                    // The most complete label that fits right of the icon (`Recruter un philosophe (4 PO)` overflowed).
                    const std::string price = trf(" ({} PO)", {i18n::num(*cost)});
                    const float room = kTurnButtonW - (kTurnButtonH - 8.f) - 12.f - 8.f;  // icon, margins
                    std::string label;
                    for (const char* text : g == "zeus" ? std::initializer_list<const char*>{"Recruter un prêtre", "Un prêtre", "Prêtre"}
                                                        : std::initializer_list<const char*>{"Recruter un philosophe", "Un philosophe", "Philosophe"}) {
                        label = tr(text) + price;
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
                    const float text_w = ImGui::CalcTextSize(label.c_str()).x;  // centred in the space left by the icon
                    ImGui::SetCursorPos({at.x + icon + 12.f + std::max(0.f, (room - text_w) / 2.f), at.y + (kTurnButtonH - ImGui::GetTextLineHeight()) / 2.f});
                    ImGui::TextUnformatted(label.c_str());
                    ImGui::SetCursorPos(after);
                }
            }
            // Turn undo. Greyed when there is nothing to undo (start of the god, or right after an
            // irreversible move: dice, Griffin, card turned over by Zeus).
            const std::string after = view->undo_after;
            const std::string back_label = tr(after == "griffin" ? "Revenir après le Griffon"
                                         : after == "dice" ? "Revenir après les dés"
                                         : after == "draw" ? "Revenir après la pioche"
                                         : after == "decision" ? "Revenir après la décision"
                                         : after == "resume" ? "Revenir après la reprise"
                                                             : "Recommencer le tour");
            ImGui::BeginDisabled(!can_undo());
            // `Annuler` a move is `Undo` in English (the catalog's "Annuler" is a dialog's Cancel)
            if (ImGui::Button(i18n::lang() == i18n::Lang::fr ? "Annuler###undo" : "Undo###undo", button)) request_undo(false);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", view->undo > 0 ? tr("Annuler votre dernier coup (Ctrl+Z).")
                                                       : tr("Rien à annuler : début du tour, ou coup irréversible\n(dés, Griffon, carte retournée par Zeus)."));
            if (ImGui::Button((back_label + "###revenir").c_str(), button)) request_undo(true);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && view->undo > 0)
                ImGui::SetTooltip("%s", after.empty() ? tr("Annuler tous vos coups depuis le début du tour.")
                                                      : tr("Annuler tous vos coups depuis le dernier coup irréversible."));
            ImGui::EndDisabled();
            // First Apollo's cornucopia: the chosen island, just above `Fin de tour`.
            if (first_apollo()) {
                const int isl = apollo_choice();
                if (isl > 0) ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, tr("Corne d'abondance : île %d"), isl);
                else ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, "%s", tr("Sélectionnez votre île (corne d'abondance)"));
            }
            ImGui::PushStyleColor(ImGuiCol_Button, {0.15f, 0.55f, 0.2f, 1.f});
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, {0.2f, 0.7f, 0.28f, 1.f});
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, {0.1f, 0.4f, 0.15f, 1.f});
            if (ImGui::Button(tr("Fin de tour###end_turn"), button)) ask_end_turn();
            ImGui::PopStyleColor(3);
            ImGui::End();
            ImGui::PopStyleColor(2);
        }
        if (open_end_from_menu) { ask_end_turn(); open_end_from_menu = false; }

        // --- Bad-click message (`À vous`, announcements and refusals: toasts, further down) --------------------
        {
            if (bad_click.t < kBadClickSeconds && board) {  // bad-click message, above the hex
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
        // --- End of game: victory banner (drawn by SFML before ImGui rendering) + close button ----
        static bool victory_dismissed = false;
        if (ui_shot_phase == "victory" && view) { view->phase = "finished"; view->winners = {seat}; }  // demo for screenshots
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
            if (ImGui::Button(tr("Fermer"), {160.f, 30.f})) victory_dismissed = true;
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
                    if (pl == seat) ImGui::TextColored(imcolor(pl), tr("Vous avez %d Métropoles : victoire à la fin du cycle (le plus de PO départage)"), n);
                    else ImGui::TextColored(imcolor(pl), tr("%s a %d Métropoles : victoire à la fin du cycle (le plus de PO départage)"), Pseudo(pl).c_str(), n);
                    ImGui::End();
                }
        }

        // --- Toasts: slide in from the right, stack, fade (hover: paused; click: close) ---
        static bool toast_demo_done = false;
        if (ui_shot_arg && view && board && ui_shot_phase == "kraken") {  // screenshot: the Kraken arrives on a fleet, frozen instant
            if (kraken_anims.empty() && !view->fleets.empty()) {
                const auto target = view->fleets.begin()->first;
                std::optional<iraklia::Hex> from;
                for (const auto& t : board->tiles)
                    if (!t.land && t.pos != target && std::abs(t.pos.x - target.x) + std::abs(t.pos.y - target.y) <= 2) { from = t.pos; break; }
                kraken_anims.push_back({from, target, true, 0.f, 1e9f});
            }
            if (!kraken_anims.empty()) kraken_anims.back().start = anim_now - iraklia::snd::kKrakenGlide - 0.3f;
        }
        if (ui_shot_arg && view && ui_shot_phase == "menu") pause_open = true;          // screenshot: Escape menu
        if (ui_shot_arg && ui_shot_phase == "reglages") settings_open = true;   // screenshot: settings (home screen too)
        if (ui_shot_arg && (ui_shot_phase == "card" || ui_shot_phase == "chimera") && view && !toast_demo_done) {  // screenshot: summoned card
            toast_demo_done = true;
            card_shows.push_back(ui_shot_phase == "card" ? CardShow{"harpy", "", anim_now} : CardShow{"chimera", "pegasus", anim_now});
        }
        if (ui_shot_arg && (ui_shot_phase == "card" || ui_shot_phase == "chimera") && !card_shows.empty())  // frozen instant
            card_shows.back().start = anim_now - (ui_shot_phase == "card" ? 0.9f : iraklia::snd::kChimeraTear + 0.22f);
        if (ui_shot_arg && ui_shot_phase == "quotes" && view && !toast_demo_done) {  // screenshot: two quote toasts
            toast_demo_done = true;
            toasts = {}; last_toast_id = 0;
            toasts.set_persistent(false);  // a persistent toast caps its age: the screenshot would wait for it forever
            std::mt19937 demo_rng(3);  // always the same quotes
            if (const auto* q = quotes.draw("priest", demo_rng)) toasts.push(iraklia::Toast::Kind::info, iraklia::quote_toast("priest", 1, *q), 600.f);
            if (const auto* q = quotes.draw("philosopher", demo_rng)) toasts.push(iraklia::Toast::Kind::info, iraklia::quote_toast("philosopher", 1, *q), 600.f);
        }
        if (ui_shot_arg && (ui_shot_phase == "toasts" || ui_shot_phase == "history") && view && board && !toast_demo_done) {  // demo for screenshots (once)
            toast_demo_done = true;
            if (ui_shot_phase == "history") show_history = true;  // and the history window open
            toasts = {}; last_toast_id = 0;
            toasts.set_persistent(prefs.persistent_toasts);
            toasts.push(iraklia::Toast::Kind::announce, tr("Le joueur 2 appelle le Griffon et vole 3 PO au joueur 1."));
            toasts.push(iraklia::Toast::Kind::error, tr("action refusée : l'effet de cette créature est possible : il est obligatoire"));
            toasts.push(iraklia::Toast::Kind::turn, tr("À vous de parier : cliquez une case de la piste d'un dieu, ou Apollon."));
            toasts.push(iraklia::Toast::Kind::info, tr("Connecté au serveur."));
            if (board && !board->islands.empty()) {  // story of a Chimera, illustrated (hover simulated below)
                const int isl = board->islands.begin()->first;
                auto& t = toasts.push(iraklia::Toast::Kind::announce, trf("Le joueur 2 achète Chimère (2 PO) et copie Géant.\nGéant : bâtiment détruit sur l'île {}\nLa défausse est remélangée dans la pioche (14 cartes).", {i18n::num(isl)}), 10.f);

                t.creature = "giant";
                t.islands = {isl};
            }
        }
        for (auto& t : toasts.items()) if (!t.logged && t.cycle == 0 && view) t.cycle = view->cycle;  // dated for the history
        toasts.update(frame_dt.asSeconds());
        std::optional<iraklia::Toast> next_spotlight;
        // History: a real button top right, in the victory panel's colours (shortcut H).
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
            if (ImGui::Button(tr("Historique###history"), {kTurnButtonW, kTurnButtonH})) show_history = !show_history;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Annonces de la partie, par cycle (H)."));
            ImGui::PopStyleVar();
            ImGui::PopStyleColor(4);
            ImGui::End();
            ImGui::PopStyleColor(2);
        }
        if (show_history) {
            const float W = static_cast<float>(window.getSize().x);
            // left of the toast column (340 px from the right edge), so as not to go under it
            ImGui::SetNextWindowPos({std::max(8.f, W - 16.f - 340.f - 12.f - 380.f), 50.f}, ImGuiCond_Appearing);
            ImGui::SetNextWindowSize({380.f, 480.f}, ImGuiCond_Appearing);
            static int history_latest_seen = -1;  // last round seen: on each new round, only it is open
            if (ImGui::Begin(tr("Historique des annonces (H)###history_window"), &show_history, ImGuiWindowFlags_NoSavedSettings)) {
                bool persistent = toasts.persistent();
                if (ImGui::Checkbox(tr("Annonces persistantes (clic droit pour fermer)"), &persistent)) {
                    toasts.set_persistent(persistent);
                    prefs.persistent_toasts = persistent;
                    save_prefs(prefs);
                }
                ImGui::Separator();
                const auto& h = toasts.history();
                if (h.empty()) ImGui::TextDisabled("%s", tr("Rien pour l'instant."));
                // Rounds present, from most recent to oldest (0: before the game).
                std::vector<int> cycles;
                for (const auto& t : h)
                    if (std::ranges::find(cycles, t.cycle) == cycles.end()) cycles.push_back(t.cycle);
                std::ranges::sort(cycles, std::greater<>());
                const int latest = cycles.empty() ? -1 : cycles.front();
                const bool reset_open = latest != history_latest_seen || ImGui::IsWindowAppearing();
                history_latest_seen = latest;
                for (const int cycle : cycles) {
                    if (reset_open) ImGui::SetNextItemOpen(cycle == latest, ImGuiCond_Always);
                    const std::string header = (cycle > 0 ? trf("Cycle {}", {i18n::num(cycle)}) : std::string(tr("Avant la partie"))) +
                                               "###cycle" + std::to_string(cycle);
                    if (!ImGui::CollapsingHeader(header.c_str())) continue;
                    for (std::size_t k = h.size(); k-- > 0;) {
                        const auto& t = h[k];
                        if (t.cycle != cycle) continue;
                        using K = iraklia::Toast::Kind;
                        const ImVec4 c = t.kind == K::error ? ImVec4(1.f, 0.42f, 0.38f, 1.f) : t.kind == K::announce ? ImVec4(1.f, 0.82f, 0.35f, 1.f)
                                       : t.kind == K::turn ? ImVec4(0.45f, 0.95f, 0.5f, 1.f) : ImVec4(0.6f, 0.75f, 0.95f, 1.f);
                        ImGui::PushID(static_cast<int>(k));
                        ImGui::BeginGroup();
                        if (t.undone) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.45f);  // undone move: greyed
                        ImGui::TextColored(c, "%s", t.kind == K::error ? tr("Refusé") : t.kind == K::announce ? tr("Annonce") : t.kind == K::turn ? tr("À vous") : tr("Info"));
                        if (t.undone) { ImGui::SameLine(); ImGui::TextDisabled("%s", tr("(annulé)")); }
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
                ImGui::SetNextWindowPos({right + iraklia::Toasts::slide(t) * (kToastW + 40.f), 60.f + t.y}, ImGuiCond_Always, {1.f, 0.f});  // below the History button
                ImGui::SetNextWindowSizeConstraints({kToastW, 0.f}, {kToastW, 400.f});
                ImGui::SetNextWindowBgAlpha(0.93f);
                ImGui::PushStyleVar(ImGuiStyleVar_Alpha, a);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.f, 10.f});
                ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(accent.x, accent.y, accent.z, 0.7f));
                ImGui::Begin(("##toast" + std::to_string(t.id)).c_str(), nullptr,
                             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove);
                const char* title = t.kind == K::error ? tr("Refusé") : t.kind == K::announce ? tr("Annonce") : t.kind == K::turn ? tr("À vous") : nullptr;
                if (title) ImGui::TextColored(accent, "%s", title);
                if (t.count > 1) { if (title) ImGui::SameLine(); ImGui::TextDisabled("(x%d)", t.count); }
                if (t.undone) { if (title || t.count > 1) ImGui::SameLine(); ImGui::TextDisabled("%s", tr("(annulé)")); }
                ImGui::PushTextWrapPos(kToastW - 16.f);
                if (t.undone) ImGui::TextDisabled("%s", t.text.c_str());  // undone move: greyed
                else ImGui::TextUnformatted(t.text.c_str());
                ImGui::PopTextWrapPos();
                const ImVec2 p0 = ImGui::GetWindowPos(), sz = ImGui::GetWindowSize();
                auto* dl = ImGui::GetWindowDrawList();
                const ImU32 bar = ImGui::GetColorU32(accent);
                // Colour edge on the left and time left at the bottom: thin rounded lines, inside the window's rounded
                // corners (they do not stick out).
                const float inset = std::max(ImGui::GetStyle().WindowRounding, 4.f);
                dl->AddRectFilled({p0.x + 6.f, p0.y + inset}, {p0.x + 8.5f, p0.y + sz.y - inset}, bar, 1.25f);
                if (!toasts.persistent())  // time left (a persistent toast has none, even while leaving)
                    dl->AddRectFilled({p0.x + inset, p0.y + sz.y - 4.5f},
                                      {p0.x + inset + (sz.x - 2.f * inset) * iraklia::Toasts::remaining(t), p0.y + sz.y - 2.5f},
                                      ImGui::GetColorU32(ImVec4(accent.x, accent.y, accent.z, 0.55f)), 1.f);
                t.hovered = ImGui::IsWindowHovered();
                if (t.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) { toasts.dismiss(t.id); audio.play("toast_close"); }  // right click: close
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
            spotlight = toasts.items().back();  // screenshot: as if the mouse hovered the story
        if (open_figurine_confirm) { ImGui::OpenPopup(tr("Figurines annulées ?###figurines")); open_figurine_confirm = false; }
        if (ImGui::BeginPopupModal(tr("Figurines annulées ?###figurines"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            if (!figurine_confirm) ImGui::CloseCurrentPopup();
            else {
                ImGui::TextUnformatted(tr("Il y a déjà une figurine sur cette île."));
                ImGui::TextUnformatted(figurine_confirm_text.c_str());
                if (ImGui::Button(tr("Poser quand même"), {160.f, 0.f})) {
                    send_action(*figurine_confirm);
                    figurine_confirm.reset();
                    pending = {};
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button(tr("Annuler"), {100.f, 0.f})) { figurine_confirm.reset(); ImGui::CloseCurrentPopup(); }
            }
            ImGui::EndPopup();
        }
        if (open_last_island) { ImGui::OpenPopup(tr("Prendre sa dernière île ?###last_island")); open_last_island = false; }
        if (ImGui::BeginPopupModal(tr("Prendre sa dernière île ?###last_island"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            if (!last_island_attack) ImGui::CloseCurrentPopup();
            else {
                const int island = last_island_target(*last_island_attack);
                ImGui::TextColored({1.f, 0.9f, 0.4f, 1.f}, tr("L'île %d est la dernière de son propriétaire : la prendre l'élimine."), island);
                ImGui::Spacing();
                ImGui::TextUnformatted(tr("La partie se terminera à la fin de ce cycle quoi qu'il arrive,\nmais pas forcément en votre faveur : un autre joueur peut encore\nvous prendre une Métropole et gagner à votre place."));
                ImGui::Spacing();
                ImGui::TextUnformatted(tr("Certaines actions pourront vous être imposées (acheter les créatures\nrestantes de la piste). Jusqu'à la fin de votre tour, vous ne pourrez\nplus engager de combat, contre une flotte ou une île : si vous comptiez\nattaquer des navires, faites-le avant de prendre cette île."));
                ImGui::Spacing();
                ImGui::TextUnformatted(tr("Êtes-vous sûr de vouloir prendre cette île ?"));
                if (ImGui::Button(tr("Prendre l'île"), {160.f, 0.f})) {
                    send_now(*last_island_attack);
                    last_island_attack.reset();
                    pending = {};
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button(tr("Annuler"), {100.f, 0.f})) {
                    last_island_attack.reset();
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndPopup();
        }
        if (open_confirm_end) { ImGui::OpenPopup(tr("Terminer le tour ?###end_turn_confirm")); open_confirm_end = false; }
        if (ImGui::BeginPopupModal(tr("Terminer le tour ?###end_turn_confirm"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            if (!can_end_turn) ImGui::CloseCurrentPopup();
            else {
                ImGui::TextUnformatted(tr("Vous ne pourrez plus rien faire avec ce dieu ce cycle."));
                if (first_apollo()) ImGui::Text(tr("Corne d'abondance sur l'île %d."), apollo_choice());
                if (ImGui::Button(tr("Terminer mon tour"), {160.f, 0.f})) {
                    send_action(act::end_turn(seat, first_apollo() ? std::optional<int>(apollo_choice()) : std::nullopt));
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button(tr("Annuler"), {100.f, 0.f})) ImGui::CloseCurrentPopup();

            }
            ImGui::EndPopup();
        }

        if (victory_open && view) {  // dark veil, cartouche with a gold edge, title in Cinzel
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
            centered(tf, i_won ? tr("VICTOIRE") : tr("FIN DE PARTIE"), 72, sf::Color(224, 186, 100), -92.f);
            sf::RectangleShape rule({260.f, 2.f});  // gold rule, diamond in the centre
            rule.setOrigin({130.f, 1.f});
            rule.setPosition({mid.x, mid.y - 38.f});
            rule.setFillColor(sf::Color(150, 122, 70));
            window.draw(rule);
            sf::CircleShape gem(7.f, 4);
            gem.setOrigin({7.f, 7.f});
            gem.setPosition({mid.x, mid.y - 38.f});
            gem.setFillColor(sf::Color(224, 186, 100));
            window.draw(gem);
            // Metropolises held at the end of the game, per player: more than needed to win (2, or 3 with
            // 2 players), it is written.
            const int need = view->players.size() == 2 ? 3 : 2;
            std::map<int, int> metros_at_end;
            for (const auto& [isl2, slots] : view->buildings)
                if (const auto o = view->island_owner.find(isl2); o != view->island_owner.end())
                    for (const auto& b : slots) if (b && *b == "metropolis") ++metros_at_end[o->second];
            float y = -2.f;
            for (const int w : view->winners) {
                const auto c = iraklia::player_color(w);
                const std::string who = w == seat ? std::string(tr("Vous avez gagné")) : trf("{} l'emporte", {Pseudo(w)});
                centered(have_font ? font : tf, who, 30, sf::Color(std::max<int>(c.r, 90), std::max<int>(c.g, 90), std::max<int>(c.b, 90)), y, true);
                y += 38.f;
                if (const int n = metros_at_end[w]; n > need) {
                    static constexpr std::array<const char*, 8> kWords = {"", "", "", "trois", "quatre", "cinq", "six", "sept"};
                    const std::string count = n < static_cast<int>(kWords.size()) ? tr(kWords[static_cast<std::size_t>(n)]) : std::to_string(n);
                    centered(tf, trf("avec {} Métropoles en même temps !", {count}), 22, sf::Color(240, 205, 120), y - 6.f);
                    y += 30.f;
                }
            }
            centered(have_font ? font : tf, trf("{} Métropoles à la fin d'un cycle  ·  à égalité, le plus de PO", {i18n::num(need)}), 15, sf::Color(170, 160, 142), 62.f);
        }
        if (gallery_open()) {
            const auto cards = gallery_cards();
            const sf::Vector2f win(window.getSize());
            const auto mouse = sf::Vector2f(sf::Mouse::getPosition(window));
            const auto hover = ImGui::GetIO().WantCaptureMouse ? std::nullopt : iraklia::gallery_hit(win, cards.size(), mouse);
            if (chimera_picking())
                iraklia::draw_gallery(window, win, cards, hover, tr("Chimère : quelle créature copier ?"),
                                      cards.empty() ? tr("La défausse est vide : cliquez pour annuler.") : tr("Cliquez une carte de la défausse. Un clic ailleurs annule l'achat."),
                                      have_font ? &font : nullptr);
            else
                iraklia::draw_gallery(window, win, cards, hover, trf(cards.size() > 1 ? "Défausse ({} cartes)" : "Défausse ({} carte)", {i18n::num(static_cast<long long>(cards.size()))}),
                                      cards.empty() ? tr("La défausse est vide. Cliquez pour fermer.") : tr("Survolez une carte pour son pouvoir. Cliquez pour fermer."),
                                      have_font ? &font : nullptr);
        }
        // Toast illustration: the islands and hexes concerned pulse gently while the toast is
        // shown; on hover (toast or history), they light up and the creature card appears.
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
                if (const auto* tex = iraklia::art_texture(spotlight->creature)) {  // the card, left of the toast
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
        // Choosing one's colour (seen by all players; the server rejects a colour too close to another).
        if (color_pick.open && in_room && seat > 0) {
            ImGui::SetNextWindowPos(ImVec2(static_cast<float>(window.getSize().x) / 2.f, static_cast<float>(window.getSize().y) / 2.f),
                                    ImGuiCond_Appearing, {0.5f, 0.5f});
            if (ImGui::Begin(tr("Votre couleur###color"), &color_pick.open, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
                ImGui::SetNextItemWidth(220.f);
                ImGui::ColorPicker3("##couleur", color_pick.rgb, ImGuiColorEditFlags_NoAlpha | ImGuiColorEditFlags_NoSidePreview |
                                                                     ImGuiColorEditFlags_PickerHueWheel);
                ImGui::TextUnformatted(tr("Fond de vos pions :"));
                ImGui::SameLine();
                if (ImGui::RadioButton(tr("sombre"), !color_pick.light)) color_pick.light = false;
                ImGui::SameLine();
                if (ImGui::RadioButton(tr("clair"), color_pick.light)) color_pick.light = true;
                {   // preview: a pawn's disc, in the chosen colour and on the chosen background
                    const ImVec2 at = ImGui::GetCursorScreenPos();
                    auto* dl = ImGui::GetWindowDrawList();
                    const ImU32 back = color_pick.light ? IM_COL32(226, 220, 208, 255) : IM_COL32(30, 26, 24, 255);
                    const ImU32 ring = ImGui::GetColorU32(ImVec4(color_pick.rgb[0], color_pick.rgb[1], color_pick.rgb[2], 1.f));
                    dl->AddCircleFilled({at.x + 22.f, at.y + 22.f}, 18.f, back, 48);
                    dl->AddCircle({at.x + 22.f, at.y + 22.f}, 18.f, ring, 48, 4.f);
                    dl->AddCircleFilled({at.x + 22.f, at.y + 22.f}, 7.f, ring, 32);
                    ImGui::Dummy({44.f, 44.f});
                }
                ImGui::TextDisabled("%s", tr("Tous les joueurs la voient. Trop proche de celle d'un autre joueur : refusée."));
                if (ImGui::Button(tr("Valider"))) {
                    char hex[8];
                    std::snprintf(hex, sizeof hex, "#%02x%02x%02x", static_cast<int>(color_pick.rgb[0] * 255.f + 0.5f),
                                  static_cast<int>(color_pick.rgb[1] * 255.f + 0.5f), static_cast<int>(color_pick.rgb[2] * 255.f + 0.5f));
                    net.send(proto::SetColor{hex, color_pick.light ? "light" : "dark"});
                    color_pick.open = false;
                }
                ImGui::SameLine();
                if (ImGui::Button(tr("Couleur du siège"))) {
                    net.send(proto::SetColor{"", color_pick.light ? "light" : "dark"});
                    color_pick.open = false;
                }
                ImGui::SameLine();
                if (ImGui::Button(tr("Annuler"))) color_pick.open = false;
            }
            ImGui::End();
        }
        // Tooltips of zones registered while drawing: player badge (their nickname), icon (the rule).
        {
            std::optional<iraklia::HoverSpot> spot;
            if (!ImGui::GetIO().WantCaptureMouse) spot = iraklia::hover_spots().at(sf::Vector2f(sf::Mouse::getPosition(window)));
            if (spot) {
                ImGui::BeginTooltip();
                if (spot->player > 0) {
                    const auto i = static_cast<std::size_t>(spot->player);
                    const std::string name = i <= seats.size() && seats[i - 1] ? *seats[i - 1] : std::string(tr("place libre"));
                    ImGui::TextColored(imcolor(spot->player), "%s", name.c_str());
                    if (spot->player == seat)
                        ImGui::TextDisabled("%s", spot->text == "ordre" ? tr("vous - cliquez pour choisir votre couleur") : tr("vous"));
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
        // Browser client: no automatic reconnection in the library, we retry every 3 s.
#ifdef __EMSCRIPTEN__
        if (in_room && connection_lost && !net.connected() && reconnect_clock.getElapsedTime().asSeconds() > 3.f) {
            reconnect_clock.restart();
            net.connect(net.url());
        }
#endif
        // Visible disconnection: small logo on every piece of a disconnected player (track, board), and a large
        // logo on our side while our own connection is lost (automatic reconnection, no button).
        {
            // Logo: three signal arcs struck through, in a dark circle.
            const auto offline_logo = [](ImDrawList* dl, ImVec2 c, float r, float alpha) {
                const ImU32 back = ImGui::GetColorU32(ImVec4(0.08f, 0.06f, 0.06f, 0.92f * alpha));
                const ImU32 red = ImGui::GetColorU32(ImVec4(0.95f, 0.32f, 0.28f, alpha));
                const ImU32 white = ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, alpha));
                const float w = std::max(1.2f, r * 0.13f);
                dl->AddCircleFilled(c, r, back, 24);
                dl->AddCircle(c, r, red, 24, w);
                const ImVec2 base{c.x, c.y + r * 0.42f};
                for (int k = 1; k <= 3; ++k) {  // signal arcs, bigger and bigger
                    const float rr = r * 0.22f * static_cast<float>(k);
                    dl->PathArcTo(base, rr, -2.36f, -0.79f, 12);
                    dl->PathStroke(white, ImDrawFlags_None, w);
                }
                dl->AddCircleFilled(base, w * 0.9f, white);
                dl->AddLine({c.x - r * 0.62f, c.y + r * 0.62f}, {c.x + r * 0.62f, c.y - r * 0.62f}, red, w * 1.3f);  // struck through
            };
            auto* bg = ImGui::GetBackgroundDrawList();  // under the ImGui windows, over the track and the board
            const bool game_over = view && view->phase == "finished";  // game over: leaving no longer matters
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
                const char* text = tr("Connexion perdue : reconnexion en cours…");
                const ImVec2 ts = ImGui::CalcTextSize(text);
                const ImVec2 tp{W.x / 2.f - ts.x / 2.f, W.y / 2.f + 36.f};
                fg->AddRectFilled({tp.x - 14.f, tp.y - 8.f}, {tp.x + ts.x + 14.f, tp.y + ts.y + 8.f},
                                  ImGui::GetColorU32(ImVec4(0.06f, 0.05f, 0.05f, 0.9f)), 6.f);  // readable strip
                fg->AddText(tp, ImGui::GetColorU32(ImVec4(1.f, 1.f, 1.f, 1.f)), text);
            }
        }
        // Window title (and browser tab title): `À toi` during our turn.
        {
            const bool my_turn_now = view && ((view->phase == "offerings" && view->bidder() == seat) ||
                                              (view->phase == "actions" && view->actor() == seat));
            const std::string want = my_turn_now ? tr("À toi — Iraklia") : "Iraklia";

            if (want != window_title) {
                window_title = want;
                window.setTitle(sf::String::fromUtf8(want.begin(), want.end()));
            }
        }
        // `C'est ton tour` darkening: rises in 0.25 s, holds, then fades by 1.6 s. Outbid: one
        // second longer (held until 1.9 s, faded by 2.6 s) and darker.
        if (turn_dim.active && !combat.kind.empty()) {  // a battle scene first: the veil falls after it
            turn_dim.clock.restart();
            turn_dim.delay = 0.f;
        } else if (turn_dim.active && view) {
            const bool outbid_dim = turn_dim.focus == TurnDim::Focus::outbid;
            const float kIn = 0.25f, kHold = outbid_dim ? 1.9f : 0.9f, kOut = outbid_dim ? 2.6f : 1.6f, kMax = outbid_dim ? 0.74f : 0.62f;
            const float t = turn_dim.clock.getElapsedTime().asSeconds() - turn_dim.delay;
            if (t >= kOut) turn_dim.active = false;
            else if (t >= 0.f) {
                const float k = t < kIn ? t / kIn : t < kHold ? 1.f : 1.f - (t - kHold) / (kOut - kHold);
                const float alpha = kMax * k * k * (3.f - 2.f * k);  // smooth at both ends
                auto* dl = ImGui::GetForegroundDrawList();
                // Veil over `outer`, except the rectangle `hole` (clipped to `outer`).
                const auto shade_around = [&](sf::FloatRect outer, sf::FloatRect hole, float a) {
                    const ImU32 c = ImGui::GetColorU32(ImVec4(0.f, 0.f, 0.f, a));
                    const float ox0 = outer.position.x, oy0 = outer.position.y, ox1 = ox0 + outer.size.x, oy1 = oy0 + outer.size.y;
                    if (hole.size.x <= 0.f || hole.size.y <= 0.f) { dl->AddRectFilled({ox0, oy0}, {ox1, oy1}, c); return; }
                    const float hx0 = std::clamp(hole.position.x, ox0, ox1), hy0 = std::clamp(hole.position.y, oy0, oy1);
                    const float hx1 = std::clamp(hole.position.x + hole.size.x, ox0, ox1), hy1 = std::clamp(hole.position.y + hole.size.y, oy0, oy1);
                    dl->AddRectFilled({ox0, oy0}, {ox1, hy0}, c);  // top
                    dl->AddRectFilled({ox0, hy1}, {ox1, oy1}, c);  // bottom
                    dl->AddRectFilled({ox0, hy0}, {hx0, hy1}, c);  // left
                    dl->AddRectFilled({hx1, hy0}, {ox1, hy1}, c);  // right
                };
                const sf::FloatRect screen({0.f, 0.f}, sf::Vector2f(window.getSize()));
                const sf::FloatRect track = track_area();
                switch (turn_dim.focus) {
                    case TurnDim::Focus::god: shade_around(screen, iraklia::god_row(*view, track, turn_dim.god), alpha); break;
                    case TurnDim::Focus::track: shade_around(screen, track, alpha); break;
                    case TurnDim::Focus::outbid:  // the lost god; the rest of the track less dark than the board
                        shade_around(screen, track, alpha);
                        shade_around(track, iraklia::god_row(*view, track, turn_dim.god), alpha * 0.55f);
                        break;
                }
            }
        }
        {  // button sounds: hovering a new item (not too often), click
            const ImGuiID hovered = GImGui->HoveredId;
            if (hovered && hovered != last_hovered && hover_cooldown <= 0.f) { audio.play("ui_hover"); hover_cooldown = 0.08f; }
            if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) audio.play("ui_click");
            last_hovered = hovered;
        }
        ImGui::SFML::Render(window);
        if (ui_shot_arg && (ui_shot_phase == "attente" || ui_shot_phase == "reglages") && !view && showcase.t > 2.5f) {  // screenshot: the waiting screen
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
