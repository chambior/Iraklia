#include "net.hpp"

#include <SFML/Graphics.hpp>
#include <imgui-SFML.h>
#include <imgui.h>

#include <string>
#include <vector>

int main() {
    sf::RenderWindow window(sf::VideoMode({1280u, 720u}), "Iraklia");
    window.setFramerateLimit(60);
    if (!ImGui::SFML::Init(window)) return 1;

    iraklia::Net net;
    char url[128] = "ws://127.0.0.1:39039";
    std::int64_t seq = 0;
    std::vector<std::string> log;

    sf::Clock clock;
    while (window.isOpen()) {
        while (const auto event = window.pollEvent()) {
            ImGui::SFML::ProcessEvent(window, *event);
            if (event->is<sf::Event::Closed>()) window.close();
        }
        ImGui::SFML::Update(window, clock.restart());

        for (auto& e : net.poll()) {
            if (e.msg && std::holds_alternative<iraklia::protocol::Pong>(*e.msg))
                log.push_back("pong " + std::to_string(std::get<iraklia::protocol::Pong>(*e.msg).seq));
            else
                log.push_back(e.text);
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
        ImGui::EndDisabled();
        ImGui::Separator();
        for (const auto& l : log) ImGui::TextUnformatted(l.c_str());
        ImGui::End();

        window.clear(sf::Color(18, 52, 86));  // mer
        ImGui::SFML::Render(window);
        window.display();
    }
    ImGui::SFML::Shutdown();
}
