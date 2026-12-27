// Cerveau d'un bot qui joue sur le serveur : reçoit sur l'entrée standard, une ligne JSON par message,
// ce que le serveur montre au joueur, et répond par l'action à jouer. La partie réseau est faite par
// bots/tools/netbot.py.
//
//   {"board": {...}, "seat": 2, "bot": "look@..."}  -> {"ready": true}
//   {"events": [...], "state": {...}}                -> {"action": {...}} ou {"action": null}
//   {"error": "raison"}  (le serveur a refusé)       -> {"action": {...}} (un autre coup)
//
// Pour un joueur qui décide lui-même (tools/iraklia_llm.py : un LLM en ligne de commande), le bot ne choisit rien :
//   {"events": [...], "state": {...}, "observe": true} -> {"action": null} (l'état et l'or sont suivis)
//   {"legal": true} -> {"player": 2, "actions": [...], "truncated": false, "gold": [5, 7]}
//     les coups du joueur qui doit décider (`bot_actions`), et l'or suivi de chaque joueur (siège 1 d'abord)
//
// Le bot ne voit que la vue du joueur (voir view.hpp). Les diagnostics vont sur la sortie d'erreur.

#include <chrono>
#include <cstdio>
#include <iostream>
#include <memory>
#include <random>
#include <string>

#include <nlohmann/json.hpp>

#include "iraklia/bots/bot.hpp"
#include "iraklia/bots/moves.hpp"
#include "iraklia/bots/view.hpp"
#include "iraklia/json_io.hpp"
#include "iraklia/legal.hpp"

using namespace iraklia;
using namespace iraklia::bots;
using nlohmann::json;

namespace {

void reply(const json& message) {
    std::cout << message.dump() << '\n' << std::flush;
}

}  // namespace

int main() {
    std::ios::sync_with_stdio(false);
    Board board;
    PlayerId seat = 0;
    std::unique_ptr<Bot> bot;
    GoldTracker gold;
    json view;
    int refused = 0;
    const auto seed = static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    Pcg32Rng rng(seed);
    std::mt19937_64 dice(seed);

    const auto decide = [&]() -> json {
        if (view.is_null() || bot == nullptr) return nullptr;
        auto state = state_from_view(board, view, seat, gold, rng);
        if (!state) {
            std::cerr << "netbot: " << state.error() << '\n';
            return nullptr;
        }
        if (state->phase == Phase::finished || current_player(*state) != seat) return nullptr;
        Action action;
        if (refused >= 2) {  // le serveur refuse encore : un coup légal au hasard
            ActionList legal;
            legal_actions(board, *state, legal);
            if (legal.empty()) return nullptr;
            action = legal[std::uniform_int_distribution<std::size_t>(0, legal.size() - 1)(dice)];
        } else {
            action = bot->choose(board, *state, rng);
        }
        return action_to_json(board, action);
    };

    // Les coups que le joueur qui doit décider peut jouer, pour un joueur qui choisit lui-même.
    const auto legal = [&]() -> json {
        json out = {{"player", 0}, {"actions", json::array()}, {"truncated", false}, {"gold", json::array()}};
        if (view.is_null()) return out;
        auto state = state_from_view(board, view, seat, gold, rng);
        if (!state) {
            std::cerr << "netbot: " << state.error() << '\n';
            return out;
        }
        for (PlayerId id = 1; id <= state->player_count; ++id) out["gold"].push_back(gold.gold(id));
        if (state->phase == Phase::finished) return out;
        out["player"] = int(current_player(*state));
        const auto list = std::make_unique<ActionList>();  // grande : pas sur la pile
        bot_actions(board, *state, *list);
        for (const Action& action : *list) out["actions"].push_back(action_to_json(board, action));
        out["truncated"] = list->truncated();
        return out;
    };

    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        json message;
        try {
            message = json::parse(line);
        } catch (const json::exception& error) {
            std::cerr << "netbot: ligne illisible : " << error.what() << '\n';
            reply({{"action", nullptr}});
            continue;
        }
        if (message.contains("board")) {
            auto loaded = board_from_json(message.at("board"));
            if (!loaded) {
                std::cerr << "netbot: carte refusée : " << loaded.error() << '\n';
                return 1;
            }
            board = std::move(*loaded);
            // Les règles du salon (variantes, version) ne sont pas dans la carte : `joined.rules`.
            if (const auto r = message.find("rules"); r != message.end() && r->is_object()) {
                auto rules = rules_from_json(*r);
                if (!rules) {
                    std::cerr << "netbot: règles refusées : " << rules.error() << '\n';
                    return 1;
                }
                board.rules = *rules;
            }
            seat =static_cast<PlayerId>(message.at("seat").get<int>());
            const std::string name = message.value("bot", "look");
            bot = make_bot(name);
            if (bot == nullptr) {
                std::cerr << "netbot: bot inconnu : " << name << '\n';
                return 1;
            }
            std::cerr << "netbot: siège " << int(seat) << ", bot " << name << '\n';
            reply({{"ready", true}});
        } else if (message.contains("state")) {
            gold.on_events(message.value("events", json::array()));
            view = message.at("state");
            refused = 0;
            for (const json& p : view.at("players")) {  // vérification : notre or est connu, le suivi doit coller
                if (p.at("id").get<int>() == seat && !p.at("gold").is_null()) {
                    const int actual = p.at("gold").get<int>();
                    if (actual != gold.gold(seat)) {
                        std::cerr << "netbot: or suivi " << gold.gold(seat) << " au lieu de " << actual << '\n';
                        gold.set(seat, static_cast<std::uint16_t>(actual));
                    }
                }
            }
            reply({{"action", message.value("observe", false) ? json(nullptr) : decide()}});
        } else if (message.contains("legal")) {
            reply(legal());
        } else if (message.contains("error")) {
            std::cerr << "netbot: refusé par le serveur : " << message.at("error").dump() << '\n';
            ++refused;
            reply({{"action", decide()}});
        } else {
            reply({{"action", nullptr}});
        }
    }
    return 0;
}
