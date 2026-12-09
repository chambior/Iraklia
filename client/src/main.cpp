#include "board_view.hpp"
#include "net.hpp"

#include <SFML/Graphics.hpp>
#include <imgui-SFML.h>
#include <imgui.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

namespace {

constexpr unsigned kWidth = 1280, kHeight = 720;

// Mode hors-ligne : charge une carte JSON et l'enregistre en PNG (vérification visuelle, CI).
int screenshot(const std::string& board_path, const std::string& out_path,
               const std::optional<std::string>& state_path) {
    try {
        std::ifstream in(board_path);
        if (!in) { std::fprintf(stderr, "carte introuvable : %s\n", board_path.c_str()); return 1; }
        const auto board = iraklia::board_from_json(nlohmann::json::parse(in));
        sf::RenderTexture rt({kWidth, kHeight});
        rt.clear(sf::Color(18, 52, 86));
        const sf::Vector2f area{static_cast<float>(kWidth), static_cast<float>(kHeight)};
        const auto layout = iraklia::HexLayout::fit(board, area);
        if (state_path) {
            std::ifstream sin(*state_path);
            if (!sin) { std::fprintf(stderr, "état introuvable : %s\n", state_path->c_str()); return 1; }
            const auto view = iraklia::game_view_from_json(nlohmann::json::parse(sin));
            sf::Font font;
            const bool have_font = font.openFromFile("C:/Windows/Fonts/segoeui.ttf") ||
                                   font.openFromFile("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
            iraklia::draw_game(rt, board, view, layout, have_font ? &font : nullptr);
        } else {
            iraklia::draw_board(rt, board, layout);
        }
        rt.display();
        return rt.getTexture().copyToImage().saveToFile(out_path) ? 0 : 1;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "erreur : %s\n", e.what());
        return 1;
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::optional<std::string> board_arg, shot_arg, state_arg;
    for (int i = 1; i + 1 < argc; ++i) {
        if (!std::strcmp(argv[i], "--board")) board_arg = argv[i + 1];
        if (!std::strcmp(argv[i], "--screenshot")) shot_arg = argv[i + 1];
        if (!std::strcmp(argv[i], "--state")) state_arg = argv[i + 1];
    }
    if (board_arg && shot_arg) return screenshot(*board_arg, *shot_arg, state_arg);

    sf::RenderWindow window(sf::VideoMode({kWidth, kHeight}), "Iraklia");
    window.setFramerateLimit(60);
    if (!ImGui::SFML::Init(window)) return 1;

    iraklia::Net net;
    char url[128] = "ws://127.0.0.1:39039";
    int players = 5;
    std::int64_t seq = 0;
    std::vector<std::string> log;
    std::optional<iraklia::Board> board;
    iraklia::HexLayout layout;

    auto refit = [&] {
        if (board) layout = iraklia::HexLayout::fit(*board, sf::Vector2f(window.getSize()));
    };

    sf::Clock clock;
    while (window.isOpen()) {
        while (const auto event = window.pollEvent()) {
            ImGui::SFML::ProcessEvent(window, *event);
            if (event->is<sf::Event::Closed>()) window.close();
            if (event->is<sf::Event::Resized>()) {
                window.setView(sf::View(sf::FloatRect({0.f, 0.f}, sf::Vector2f(window.getSize()))));
                refit();
            }
        }
        ImGui::SFML::Update(window, clock.restart());

        for (auto& e : net.poll()) {
            if (!e.msg) { log.push_back(e.text); continue; }
            namespace p = iraklia::protocol;
            if (const auto* pong = std::get_if<p::Pong>(&*e.msg)) {
                log.push_back("pong " + std::to_string(pong->seq));
            } else if (const auto* b = std::get_if<p::BoardMsg>(&*e.msg)) {
                try {
                    board = iraklia::board_from_json(b->board);
                    refit();
                    log.push_back("carte reçue : " + std::to_string(board->tiles.size()) + " cases, " +
                                  std::to_string(board->islands.size()) + " îles");
                } catch (const std::exception& ex) {
                    log.push_back(ex.what());
                }
            } else if (const auto* err = std::get_if<p::Error>(&*e.msg)) {
                log.push_back("erreur serveur : " + err->reason);
            }
        }

        ImGui::Begin("Connexion");
        ImGui::InputText("Serveur", url, sizeof url);
        if (ImGui::Button("Se connecter")) net.connect(url);
        ImGui::SameLine();
        ImGui::BeginDisabled(!net.connected());
        if (ImGui::Button("Ping")) {
            net.send(iraklia::protocol::Ping{++seq});
            log.push_back("ping " + std::to_string(seq));
        }
        ImGui::SetNextItemWidth(80);
        ImGui::InputInt("Joueurs", &players);
        players = std::clamp(players, 2, 5);
        ImGui::SameLine();
        if (ImGui::Button("Charger la carte")) net.send(iraklia::protocol::GetBoard{players});
        ImGui::EndDisabled();
        ImGui::Separator();
        for (const auto& l : log) ImGui::TextUnformatted(l.c_str());
        ImGui::End();

        std::optional<iraklia::Hex> hover;
        if (board && !ImGui::GetIO().WantCaptureMouse)
            hover = layout.from_screen(*board, sf::Vector2f(sf::Mouse::getPosition(window)));
        if (hover) {
            ImGui::BeginTooltip();
            ImGui::Text("(%d, %d)", hover->x, hover->y);
            if (const auto* t = board->tile_at(*hover)) {
                if (t->land) {
                    ImGui::Text("Île %d", t->island);
                    if (const auto it = board->islands.find(t->island); it != board->islands.end())
                        ImGui::Text("%zu case(s), %d corne(s), joueur %d", it->second.tiles.size(),
                                    it->second.horns, it->second.owner);
                } else {
                    ImGui::TextUnformatted(t->horn ? "Mer (corne d'abondance)" : "Mer");
                }
            }
            for (const auto& f : board->fleets)
                if (f.pos == *hover) ImGui::Text("Flotte du joueur %d", f.player);
            ImGui::EndTooltip();
        }

        window.clear(sf::Color(18, 52, 86));  // mer
        if (board) iraklia::draw_board(window, *board, layout, hover);
        ImGui::SFML::Render(window);
        window.display();
    }
    ImGui::SFML::Shutdown();
}
