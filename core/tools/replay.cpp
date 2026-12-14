// Rejoue un journal de partie du serveur (docs/game-logs.md : une ligne `start` avec la graine,
// puis une ligne par action acceptée) et affiche, coup par coup, les événements et l'état des
// créatures (piste, pioche, défausse). Sert à reproduire un bug signalé après une partie.
//
//   iraklia-replay <carte.json> <journal.jsonl> [--state N]
//
// --state N : écrit en plus l'instantané complet après l'action numéro N du journal (champ "s").
// Code de sortie 1 si une action du journal est refusée par le moteur actuel.

#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "iraklia/engine.hpp"
#include "iraklia/error.hpp"
#include "iraklia/json_io.hpp"
#include "iraklia/rng.hpp"
#include "iraklia/sink.hpp"
#include "iraklia/undo.hpp"

using namespace iraklia;
using nlohmann::json;

namespace {

std::string creatures_line(const json& snap) {
    auto list = [](const json& l) {
        std::string out;
        for (const json& c : l) out += (out.empty() ? "" : ",") + (c.is_null() ? std::string("-") : c.get<std::string>());
        return out;
    };
    return "piste=[" + list(snap.at("creature_track")) + "] pioche(" + std::to_string(snap.at("creature_draw").size()) +
           ")=[" + list(snap.at("creature_draw")) + "] défausse(" + std::to_string(snap.at("creature_discard").size()) +
           ")=[" + list(snap.at("creature_discard")) + "]";
}

/// Joueurs qui possèdent les 4 types de bâtiments (Port, Forteresse, Temple, Université) sur leurs îles.
std::string four_types_line(const json& snap) {
    std::map<int, int> owner;
    for (const json& pair : snap.at("island_owner")) owner[pair[0].get<int>()] = pair[1].get<int>();
    std::map<int, std::set<std::string>> kinds;
    for (const json& pair : snap.at("buildings"))
        for (const json& b : pair[1])
            if (b.is_string() && b != "metropolis") kinds[owner[pair[0].get<int>()]].insert(b.get<std::string>());
    std::string out;
    for (const auto& [player, set] : kinds)
        if (player > 0 && set.size() == 4) out += " " + std::to_string(player);
    return out.empty() ? "" : "REMARQUE : 4 types de bâtiments sans Métropole, joueur(s)" + out;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage : iraklia-replay <carte.json> <journal.jsonl> [--state N]\n");
        return 2;
    }
    long dump_at = -1;
    for (int i = 3; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--state") dump_at = std::stol(argv[i + 1]);

    auto board = load_board(argv[1]);
    if (!board) { std::fprintf(stderr, "carte : %s\n", board.error().c_str()); return 2; }
    std::ifstream in(argv[2]);
    if (!in) { std::fprintf(stderr, "journal introuvable : %s\n", argv[2]); return 2; }

    std::string line;
    std::optional<State> state;
    std::optional<Pcg32Rng> rng;
    std::optional<json> join_rules;  // règles notées à la création du salon (premier join)
    std::vector<State> saved;        // annulation : états d'avant chaque coup réversible du dieu en cours
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        const json entry = json::parse(line);
        if (entry.value("kind", "") == "join" && !join_rules && entry.contains("rules")) join_rules = entry.at("rules");
        if (entry.value("kind", "") == "start") {
            // Règles de la partie : celles de la ligne start, sinon du premier join, sinon (journal
            // d'avant la 1.0.3) les règles 1.0.2, comme le serveur à la reprise d'une partie.
            const json noted = entry.contains("rules") ? entry.at("rules") : join_rules.value_or(json{{"version", "1.0.2"}});
            const auto rules = rules_from_json(noted);
            if (!rules) { std::fprintf(stderr, "règles : %s\n", rules.error().c_str()); return 2; }
            board->rules = *rules;
            rng.emplace(entry.at("seed").get<std::uint64_t>());
            EventLog log;
            auto created = new_game(*board, *rng, log);
            if (!created) { std::fprintf(stderr, "new_game : %s\n", std::string(message(created.error())).c_str()); return 2; }
            state = *created;
            std::cout << "start graine=" << entry.at("seed") << " joueurs=" << entry.at("players")
                      << " règles=" << rules_to_json(*rules).dump() << "\n";
            for (const Event& e : log.events) std::cout << "    " << event_to_json(*board, e).dump() << "\n";
            std::cout << "    " << creatures_line(snapshot(*board, *state)) << "\n";
            continue;
        }
        // Annulation du tour (1.0.5) : on reprend l'état d'avant les `undone` derniers coups
        // réversibles, sans toucher au hasard (comme le serveur ; docs/game-logs.md).
        if (entry.value("kind", "") == "undo") {
            const long s = entry.value("seq", 0L);
            const std::size_t count = entry.value("undone", json::array()).size();
            if (!state || count == 0 || count > saved.size()) {
                std::fprintf(stderr, "s=%ld : annulation sans coup à annuler\n", s);
                return 1;
            }
            *state = saved[saved.size() - count];
            saved.resize(saved.size() - count);
            const json snap = snapshot(*board, *state);
            std::cout << "s=" << s << " ANNULATION de " << count << " coup(s) par le joueur " << entry.value("player", 0)
                      << "\n    " << creatures_line(snap) << "\n";
            if (entry.contains("state") && entry.at("state") != snap) {
                std::cout << "    ÉTAT DIFFÉRENT de celui noté au journal\n";
                return 1;
            }
            if (s == dump_at) std::cout << "ÉTAT " << snap.dump() << "\n";
            continue;
        }
        // Deux formats : compact {"s","a"} (journaux déployés) ou celui de docs/game-logs.md
        // ({"seq","kind":"action","action"} ; les lignes "rejected" n'ont rien changé à la partie).
        json payload;
        long s = 0;
        if (entry.contains("a")) {
            payload = entry.at("a");
            s = entry.at("s").get<long>();
        } else if (entry.value("kind", "") == "action") {
            payload = entry.at("action");
            s = entry.value("seq", 0L);
        } else {
            continue;
        }
        if (!state) { std::fprintf(stderr, "action avant la ligne start\n"); return 2; }
        const auto action = action_from_json(*board, payload);
        if (!action) { std::fprintf(stderr, "s=%ld : action illisible : %s\n", s, action.error().c_str()); return 1; }
        EventLog log;
        const State before = *state;
        const ErrorCode code = apply(*board, *state, *action, *rng, log);
        std::cout << "s=" << s << " " << payload.dump() << "\n";
        if (code != ErrorCode::ok) {
            std::cout << "    REFUSÉE : " << message(code) << "\n";
            return 1;
        }
        if (undo_step(before, static_cast<PlayerId>(payload.value("player", 0)), log.events, *state) ==
            UndoStep::reversible) {
            saved.push_back(before);
        } else {
            saved.clear();
        }
        for (const Event& e : log.events) std::cout << "    " << event_to_json(*board, e).dump() << "\n";
        const json snap = snapshot(*board, *state);
        std::cout << "    " << creatures_line(snap) << "\n";
        if (const std::string note = four_types_line(snap); !note.empty()) std::cout << "    " << note << "\n";
        if (s == dump_at) std::cout << "ÉTAT " << snap.dump() << "\n";
    }
    return 0;
}
