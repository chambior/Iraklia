#include "actions.hpp"
#include "board_view.hpp"
#include "game_view.hpp"
#include "net.hpp"

#include <SFML/Graphics.hpp>
#include <imgui-SFML.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

namespace {

constexpr unsigned kWidth = 1280, kHeight = 720;
constexpr float kPanel = 400.f;  // largeur du panneau latéral (px)
constexpr float kLog = 150.f;    // hauteur du journal (px)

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

const char* god_label(const std::string& g) {
    if (g == "poseidon") return "Poséidon";
    if (g == "ares") return "Arès";
    if (g == "zeus") return "Zeus";
    if (g == "athena") return "Athéna";
    if (g == "apollo") return "Apollon";
    return g.c_str();
}

const char* player_name(int p) {
    static const char* names[] = {"?", "noir", "jaune", "bleu", "rouge", "vert"};
    return p >= 1 && p <= 5 ? names[p] : names[0];
}

ImVec4 imcolor(int p) {
    if (p == 1) return {0.78f, 0.78f, 0.82f, 1.f};  // le noir serait illisible sur fond sombre
    const auto c = iraklia::player_color(p);
    return {c.r / 255.f, c.g / 255.f, c.b / 255.f, 1.f};
}

enum class Mode { None, FleetOrigin, FleetPath, TroopOrigin, TroopDest };

}  // namespace

int main(int argc, char** argv) {
    std::optional<std::string> board_arg, shot_arg, state_arg, ui_shot_arg;
    // Options de développement : --auto-join <url> <salon> <nom> rejoint tout seul ;
    // --ui-shot <fichier> enregistre la fenêtre quand c'est à nous de jouer, puis quitte.
    std::optional<std::array<std::string, 3>> auto_join;
    for (int i = 1; i + 3 < argc; ++i)
        if (!std::strcmp(argv[i], "--auto-join")) auto_join = {argv[i + 1], argv[i + 2], argv[i + 3]};
    for (int i = 1; i + 1 < argc; ++i) {
        if (!std::strcmp(argv[i], "--ui-shot")) ui_shot_arg = argv[i + 1];
        if (!std::strcmp(argv[i], "--board")) board_arg = argv[i + 1];
        if (!std::strcmp(argv[i], "--screenshot")) shot_arg = argv[i + 1];
        if (!std::strcmp(argv[i], "--state")) state_arg = argv[i + 1];
    }
    if (board_arg && shot_arg) return screenshot(*board_arg, *shot_arg, state_arg);

    sf::RenderWindow window(sf::VideoMode({kWidth, kHeight}), "Iraklia");
    window.setFramerateLimit(60);
    if (!ImGui::SFML::Init(window)) return 1;
    sf::Font font;
    const bool have_font = font.openFromFile("C:/Windows/Fonts/segoeui.ttf") ||
                           font.openFromFile("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");

    iraklia::Net net;
    Saved saved = load_saved();
    char url[128], room[64], name[64];
    std::snprintf(url, sizeof url, "%s", saved.url.c_str());
    std::snprintf(room, sizeof room, "%s", saved.room.c_str());
    std::snprintf(name, sizeof name, "%s", saved.name.c_str());
    int players = 5;
    bool join_when_connected = false;
    if (auto_join) {
        std::snprintf(url, sizeof url, "%s", (*auto_join)[0].c_str());
        std::snprintf(room, sizeof room, "%s", (*auto_join)[1].c_str());
        std::snprintf(name, sizeof name, "%s", (*auto_join)[2].c_str());
        join_when_connected = true;
        net.connect(url);
    }
    int frames_since_my_turn = 0;
    std::optional<std::string> join_token;

    int seat = 0;
    iraklia::protocol::Seats seats;
    bool in_room = false, started = false, connexion_closed = false;
    std::string session_token;
    std::vector<std::string> log;
    std::optional<iraklia::Board> board;
    std::optional<iraklia::GameView> view;
    iraklia::HexLayout layout;

    // Sélection et saisie d'actions.
    Mode mode = Mode::None;
    std::optional<iraklia::Hex> hovered, sel_hex;
    int sel_island = 0;
    int bid_amount = 1, build_slot = 0, count = 1, slot_to_replace = 0, apollo_island = 0;
    std::optional<iraklia::Hex> fleet_origin;
    std::vector<iraklia::Hex> fleet_path;
    std::optional<int> troop_origin;
    char raw[512] = "{\"_\": \"EndTurn\", \"player\": 1}";

    std::filesystem::create_directories("logs");
    std::ofstream logfile("logs/client.log", std::ios::app);
    auto say = [&](const std::string& s) {
        log.push_back(s);
        if (log.size() > 200) log.erase(log.begin());
        if (logfile) { logfile << s << '\n'; logfile.flush(); }
    };
    auto refit = [&] {
        if (!board) return;
        const auto size = sf::Vector2f(window.getSize());
        layout = iraklia::HexLayout::fit(*board, {size.x - kPanel, size.y - kLog}, 30.f);
        layout.origin.x += kPanel;  // le plateau occupe la zone à droite du panneau
    };
    auto send_action = [&](const json& a) {
        say("-> " + a.dump());
        net.send(proto::ActionMsg{a});
    };
    auto reset_input = [&] { mode = Mode::None; fleet_origin.reset(); fleet_path.clear(); troop_origin.reset(); };

    sf::Clock clock;
    while (window.isOpen()) {
        while (const auto event = window.pollEvent()) {
            ImGui::SFML::ProcessEvent(window, *event);
            if (event->is<sf::Event::Closed>()) window.close();
            if (event->is<sf::Event::Resized>()) {
                window.setView(sf::View(sf::FloatRect({0.f, 0.f}, sf::Vector2f(window.getSize()))));
                refit();
            }
            const auto* click = event->getIf<sf::Event::MouseButtonPressed>();
            if (click && click->button == sf::Mouse::Button::Left && board && !ImGui::GetIO().WantCaptureMouse) {
                const auto h = layout.from_screen(*board, sf::Vector2f(click->position));
                if (h) {
                    sel_hex = h;
                    const auto* t = board->tile_at(*h);
                    sel_island = t && t->land ? t->island : 0;
                    if (mode == Mode::FleetOrigin && view) { fleet_origin = h; mode = Mode::FleetPath; fleet_path.clear(); }
                    else if (mode == Mode::FleetPath && fleet_path.size() < 3) fleet_path.push_back(*h);
                    else if (mode == Mode::TroopOrigin && sel_island) { troop_origin = sel_island; mode = Mode::TroopDest; }
                }
            }
        }
        ImGui::SFML::Update(window, clock.restart());

        for (auto& e : net.poll()) {
            if (!e.msg) {
                say(e.text);
                if (e.text == "connecté" && join_when_connected) {
                    join_when_connected = false;
                    net.send(proto::Join{room, name, players, join_token});
                }
                continue;
            }
            if (const auto* j = std::get_if<proto::Joined>(&*e.msg)) {
                in_room = true; seat = static_cast<int>(j->seat); seats = j->seats; started = j->started;
                session_token = j->token;
                players = static_cast<int>(j->seats.size());
                saved = {url, room, name, j->token};
                save(saved);
                say("place " + std::to_string(seat) + " (" + player_name(seat) + ")");
                net.send(proto::GetBoard{players});
            } else if (const auto* l = std::get_if<proto::Lobby>(&*e.msg)) {
                seats = l->seats; started = l->started;
            } else if (const auto* b = std::get_if<proto::BoardMsg>(&*e.msg)) {
                try { board = iraklia::board_from_json(b->board); refit(); } catch (const std::exception& ex) { say(ex.what()); }
            } else if (const auto* u = std::get_if<proto::Update>(&*e.msg)) {
                try {
                    view = iraklia::game_view_from_json(u->state);
                    started = true;
                    for (const auto& ev : u->events) say(ev.dump().substr(0, 160));
                    reset_input();
                } catch (const std::exception& ex) { say(std::string("état invalide : ") + ex.what()); }
            } else if (const auto* err = std::get_if<proto::Error>(&*e.msg)) {
                say("ERREUR : " + err->reason);
            }
        }

        // --- Panneau latéral (fixe) ------------------------------------------------------------
        const auto ws = window.getSize();
        ImGui::SetNextWindowPos({0.f, 0.f});
        ImGui::SetNextWindowSize({kPanel, static_cast<float>(ws.y)});
        ImGui::Begin("Iraklia", nullptr,
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                         ImGuiWindowFlags_NoTitleBar);
        if (in_room && !connexion_closed) {  // une fois dans le salon, on libère la place
            ImGui::SetNextItemOpen(false);
            connexion_closed = true;
        }
        if (ImGui::CollapsingHeader("Connexion", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::BeginDisabled(in_room);
            ImGui::InputText("Serveur", url, sizeof url);
            ImGui::InputText("Salon", room, sizeof room);
            ImGui::InputText("Nom", name, sizeof name);
            ImGui::SetNextItemWidth(80);
            ImGui::InputInt("Places", &players);
            players = std::clamp(players, 2, 5);
            if (ImGui::Button("Rejoindre")) {
                join_token.reset();
                if (net.connected()) net.send(proto::Join{room, name, players, std::nullopt});
                else { join_when_connected = true; net.connect(url); }
            }
            if (!saved.token.empty()) {
                ImGui::SameLine();
                if (ImGui::Button("Reprendre ma place")) {
                    join_token = saved.token;
                    std::snprintf(room, sizeof room, "%s", saved.room.c_str());
                    if (net.connected()) net.send(proto::Join{room, name, players, join_token});
                    else { join_when_connected = true; net.connect(url); }
                }
            }
            ImGui::EndDisabled();
            if (in_room) {
                ImGui::Text("Salon « %s » - vous êtes le joueur %d (%s)", room, seat, player_name(seat));
                for (std::size_t i = 0; i < seats.size(); ++i)
                    ImGui::TextColored(imcolor(static_cast<int>(i) + 1), "%zu. %s", i + 1,
                                       seats[i] ? seats[i]->c_str() : "(libre)");
                if (!started) ImGui::TextUnformatted("En attente des autres joueurs…");
            }
        }
        if (view) {
            const auto& v = *view;
            if (ImGui::CollapsingHeader("Actions", ImGuiTreeNodeFlags_DefaultOpen)) {
                const bool my_bid = v.phase == "offerings" && v.bidder() == seat;
                const bool my_turn = v.phase == "actions" && v.actor() == seat;
                if (sel_hex) ImGui::Text("Sélection : (%d, %d)%s", sel_hex->x, sel_hex->y, sel_island ? (", île " + std::to_string(sel_island)).c_str() : "");
                if (my_bid) {
                    ImGui::SetNextItemWidth(80);
                    ImGui::InputInt("Offrande", &bid_amount);
                    for (const auto& g : v.gods_visible)
                        if (ImGui::Button((std::string("Miser sur ") + god_label(g)).c_str())) send_action(act::place_bid(seat, g, bid_amount));
                    if (ImGui::Button("Apollon (gratuit)")) send_action(act::place_bid(seat, "apollo", 0));
                }
                if (my_turn && v.battle && v.battle->deciding == seat) {
                    ImGui::TextUnformatted("Combat : battre en retraite ou tenir bon ?");
                    if (ImGui::Button("Tenir bon")) send_action(act::stand(seat));
                    ImGui::SameLine();
                    if (ImGui::Button("Retraite vers la sélection")) {
                        if (v.battle->kind == "sea" && sel_hex) send_action(act::retreat_sea(seat, *sel_hex));
                        else if (v.battle->kind == "land" && sel_island) send_action(act::retreat_land(seat, sel_island));
                    }
                } else if (my_turn) {
                    const std::string god = v.acting_god().value_or("");
                    ImGui::SetNextItemWidth(80);
                    ImGui::InputInt("Quantité", &count);
                    count = std::max(1, count);
                    if (god == "poseidon") {
                        if (ImGui::Button("Recruter une flotte (case sélectionnée)") && sel_hex) send_action(act::recruit_fleets(seat, {*sel_hex}));
                        if (ImGui::Button("Déplacer des flottes…")) { reset_input(); mode = Mode::FleetOrigin; }
                    } else if (god == "ares") {
                        if (ImGui::Button("Recruter une troupe (île sélectionnée)") && sel_island) send_action(act::recruit_troops(seat, {sel_island}));
                        if (ImGui::Button("Déplacer des troupes…")) { reset_input(); mode = Mode::TroopOrigin; }
                    } else if (god == "zeus") {
                        if (ImGui::Button("Recruter un prêtre")) send_action(act::recruit_priests(seat, 1));
                        ImGui::SetNextItemWidth(60);
                        ImGui::InputInt("Case créature", &slot_to_replace);
                        if (ImGui::Button("Remplacer la créature (1 PO)")) send_action(act::replace_creature(seat, slot_to_replace));
                    } else if (god == "athena") {
                        if (ImGui::Button("Recruter un philosophe")) send_action(act::recruit_philosophers(seat, 1, {}));
                    }
                    if (god != "apollo" && god != "") {
                        ImGui::SetNextItemWidth(60);
                        ImGui::InputInt("Emplacement", &build_slot);
                        if (ImGui::Button("Construire sur l'île sélectionnée (2 PO)") && sel_island) send_action(act::build(seat, sel_island, build_slot));
                    }
                    if (mode == Mode::FleetOrigin) ImGui::TextUnformatted("Cliquez sur la case de départ des flottes.");
                    if (mode == Mode::FleetPath) {
                        ImGui::Text("Départ (%d, %d), %zu case(s) ; cliquez la suite (3 max).", fleet_origin->x, fleet_origin->y, fleet_path.size());
                        if (ImGui::Button("Envoyer le déplacement") && !fleet_path.empty()) {
                            std::vector<act::Step> steps;
                            for (const auto& h : fleet_path) steps.push_back({h, 0, 0});
                            send_action(act::move_fleets(seat, *fleet_origin, count, steps));
                        }
                    }
                    if (mode == Mode::TroopOrigin) ImGui::TextUnformatted("Cliquez sur l'île de départ des troupes.");
                    if (mode == Mode::TroopDest) {
                        ImGui::Text("Départ : île %d. Cliquez l'île d'arrivée.", *troop_origin);
                        if (ImGui::Button("Envoyer le déplacement") && sel_island && sel_island != *troop_origin)
                            send_action(act::move_troops(seat, *troop_origin, sel_island, count));
                    }
                    if (mode != Mode::None && ImGui::Button("Annuler la saisie")) reset_input();
                    ImGui::Separator();
                    if (god == "apollo") { ImGui::SetNextItemWidth(60); ImGui::InputInt("Île (1er Apollon)", &apollo_island); }
                    if (ImGui::Button("Fin de tour"))
                        send_action(act::end_turn(seat, god == "apollo" && apollo_island > 0 ? std::optional<int>(apollo_island) : std::nullopt));
                }
                if (view) {
                    ImGui::SeparatorText("Action JSON (créatures, cas particuliers)");
                    ImGui::InputText("##raw", raw, sizeof raw);
                    if (ImGui::Button("Envoyer")) {
                        try { send_action(json::parse(raw)); } catch (const std::exception& ex) { say(std::string("JSON invalide : ") + ex.what()); }
                    }
                }
            }
            if (ImGui::CollapsingHeader("Partie", ImGuiTreeNodeFlags_DefaultOpen)) {
                ImGui::Text("Cycle %d - %s", v.cycle, v.phase == "offerings" ? "offrandes" : v.phase == "actions" ? "actions" : "terminée");
                for (const int w : v.winners) ImGui::TextColored(imcolor(w), "VICTOIRE du joueur %d !", w);
                if (ImGui::BeginTable("joueurs", 4)) {
                    ImGui::TableSetupColumn("Joueur"); ImGui::TableSetupColumn("PO");
                    ImGui::TableSetupColumn("Prêtres"); ImGui::TableSetupColumn("Philo.");
                    ImGui::TableHeadersRow();
                    for (const auto& p : v.players) {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn(); ImGui::TextColored(imcolor(p.id), "%d %s", p.id, player_name(p.id));
                        ImGui::TableNextColumn(); if (p.gold) ImGui::Text("%d", *p.gold); else ImGui::TextUnformatted("?");
                        ImGui::TableNextColumn(); ImGui::Text("%d", p.priests);
                        ImGui::TableNextColumn(); ImGui::Text("%d", p.philosophers);
                    }
                    ImGui::EndTable();
                }
                const auto to_play = v.phase == "offerings" ? v.bidder() : v.actor();
                if (to_play) {
                    ImGui::TextColored(imcolor(*to_play), "À %s de jouer%s", *to_play == seat ? "VOUS" : player_name(*to_play),
                                       v.phase == "actions" && v.acting_god() ? (std::string(" (") + god_label(*v.acting_god()) + ")").c_str() : "");
                }
                ImGui::SeparatorText("Dieux et offrandes");
                for (const auto& g : v.gods_visible) {
                    const auto it = v.bids.find(g);
                    if (it != v.bids.end()) ImGui::TextColored(imcolor(it->second.player), "%s : %d (joueur %d)", god_label(g), it->second.amount, it->second.player);
                    else ImGui::Text("%s : libre", god_label(g));
                }
                ImGui::SeparatorText("Créatures (4 / 3 / 2 PO)");
                for (std::size_t i = 0; i < v.creature_track.size(); ++i)
                    ImGui::Text("%zu. %s", i, v.creature_track[i] ? v.creature_track[i]->c_str() : "-");
                ImGui::Text("Pioche : %d, défausse : %zu", v.creature_draw, v.creature_discard.size());
                if (v.battle) ImGui::TextColored({1.f, 0.4f, 0.4f, 1.f}, "COMBAT %s : %d contre %d (%d attaquant(s))",
                                                 v.battle->kind == "sea" ? "naval" : "terrestre", v.battle->attacker, v.battle->defender, v.battle->attackers);
            }
        }
        ImGui::End();

        // --- Journal (bas de l'écran, à droite du panneau) ---------------------------------------
        ImGui::SetNextWindowPos({kPanel, static_cast<float>(ws.y) - kLog});
        ImGui::SetNextWindowSize({static_cast<float>(ws.x) - kPanel, kLog});
        ImGui::Begin("Journal", nullptr,
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
        for (const auto& l : log) ImGui::TextWrapped("%s", l.c_str());
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) ImGui::SetScrollHereY(1.f);
        ImGui::End();

        hovered.reset();
        if (board && !ImGui::GetIO().WantCaptureMouse)
            hovered = layout.from_screen(*board, sf::Vector2f(sf::Mouse::getPosition(window)));
        if (hovered && board) {
            const auto* t = board->tile_at(*hovered);
            ImGui::BeginTooltip();
            ImGui::Text("(%d, %d)", hovered->x, hovered->y);
            if (t && t->land) ImGui::Text("Île %d", t->island);
            else ImGui::TextUnformatted("Mer");
            if (view) {
                if (const auto f = view->fleets.find(*hovered); f != view->fleets.end())
                    ImGui::Text("%d flotte(s) du joueur %d", f->second.second, f->second.first);
                if (t && t->land) {
                    if (const auto o = view->island_owner.find(t->island); o != view->island_owner.end() && o->second)
                        ImGui::Text("Propriétaire : joueur %d", o->second);
                    if (const auto tr = view->troops.find(t->island); tr != view->troops.end())
                        ImGui::Text("%d troupe(s) du joueur %d", tr->second.second, tr->second.first);
                }
            }
            ImGui::EndTooltip();
        }

        window.clear(sf::Color(18, 52, 86));  // mer
        if (board) {
            if (view) iraklia::draw_game(window, *board, *view, layout, have_font ? &font : nullptr, sel_hex);
            else iraklia::draw_board(window, *board, layout, hovered);
            for (const auto& h : fleet_path)  // chemin de flottes en cours de saisie
                if (board->tile_at(h)) {
                    sf::CircleShape dot(layout.size * 0.2f);
                    dot.setOrigin({layout.size * 0.2f, layout.size * 0.2f});
                    dot.setPosition(layout.to_screen(h));
                    dot.setFillColor(sf::Color::White);
                    window.draw(dot);
                }
        }
        ImGui::SFML::Render(window);
        if (ui_shot_arg && view) {
            const bool mine = (view->phase == "offerings" && view->bidder() == seat) ||
                              (view->phase == "actions" && view->actor() == seat);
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
