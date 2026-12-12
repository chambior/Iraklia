#include "iraklia/bots/replay.hpp"

#include "iraklia/engine.hpp"
#include "iraklia/json_io.hpp"
#include "iraklia/sink.hpp"

namespace iraklia::bots {

std::expected<LoggedGame, std::string> parse_game_log(std::istream& in) {
    LoggedGame game;
    bool started = false;
    std::string line;
    unsigned number = 0;
    while (std::getline(in, line)) {
        ++number;
        if (line.find_first_not_of(" \t\r") == std::string::npos) continue;
        nlohmann::json entry;
        try {
            entry = nlohmann::json::parse(line);
        } catch (const nlohmann::json::exception& error) {
            return std::unexpected("ligne " + std::to_string(number) + " : JSON invalide (" + error.what() + ")");
        }
        try {
            const std::string kind = entry.value("kind", "");
            const auto seq = entry.value("seq", 0U);
            if (kind == "start") {
                if (started) return std::unexpected("deux lignes start");
                if (entry.value("rng", "") != "pcg32")
                    return std::unexpected("hasard autre que pcg32 : journal du moteur Python, non rejouable");
                started = true;
                game.room = entry.value("room", "");
                game.players = entry.at("players").get<unsigned>();
                game.names = entry.at("names").get<std::vector<std::string>>();
                game.bots = entry.at("bots").get<std::vector<bool>>();
                game.seed = entry.at("seed").get<std::uint64_t>();
                game.start_events = entry.value("events", nlohmann::json::array());
                // Règles de la partie (docs/game-logs.md) : absentes avant la 1.0.3, ce sont alors
                // celles de la 1.0.2.
                const nlohmann::json rules = entry.contains("rules") && entry.at("rules").is_object()
                                                 ? entry.at("rules")
                                                 : nlohmann::json{{"version", "1.0.2"}};
                auto parsed = rules_from_json(rules);
                if (!parsed) return std::unexpected("start : règles refusées (" + parsed.error() + ")");
                game.rules = *parsed;
                if (game.names.size() != game.players || game.bots.size() != game.players)
                    return std::unexpected("start : names ou bots ne correspondent pas à players");
            } else if (kind == "action") {
                if (!started) return std::unexpected("action avant la ligne start");
                game.actions.push_back({seq, entry.at("player").get<PlayerId>(), entry.at("action"),
                                        entry.value("events", nlohmann::json::array())});
            } else if (kind == "rejected") {
                if (!started) continue;
                game.rejections.push_back({seq, entry.at("player").get<PlayerId>(), entry.at("action"),
                                           entry.value("reason", "")});
            }
            // join, connect, disconnect... : rien à rejouer
        } catch (const nlohmann::json::exception& error) {
            return std::unexpected("ligne " + std::to_string(number) + " : " + error.what());
        }
    }
    if (!started) return std::unexpected("pas de ligne start");
    return game;
}

namespace {

std::string compare_events(const Board& board, const std::vector<Event>& produced, const nlohmann::json& logged) {
    nlohmann::json mine = nlohmann::json::array();
    for (const Event& event : produced) mine.push_back(event_to_json(board, event));
    if (mine == logged) return {};
    return "le moteur produit " + mine.dump() + " au lieu de " + logged.dump();
}

}  // namespace

std::expected<Replay, std::string> replay_game(const Board& map, const LoggedGame& game) {
    if (map.players != game.players) return std::unexpected("carte d'un autre nombre de joueurs");
    Board board = map;
    board.rules = game.rules;  // la partie se rejoue avec ses propres règles
    Pcg32Rng rng(game.seed);
    EventLog log;
    auto created = new_game(board, rng, log);
    if (!created) return std::unexpected("new_game refuse la carte");
    if (auto problem = compare_events(board, log.events, game.start_events); !problem.empty())
        return std::unexpected("début de partie : " + problem);

    Replay replay{{}, *created};
    State& state = replay.final_state;
    replay.steps.reserve(game.actions.size());
    for (const LoggedAction& logged : game.actions) {
        const std::string where = "seq " + std::to_string(logged.seq) + " : ";
        auto action = action_from_json(board, logged.action);
        if (!action) return std::unexpected(where + action.error());
        replay.steps.push_back({state, rng, *action});
        log.events.clear();
        if (const ErrorCode code = apply(board, state, *action, rng, log); code != ErrorCode::ok)
            return std::unexpected(where + "action refusée par le moteur (" + std::string(message(code)) + ")");
        if (auto problem = compare_events(board, log.events, logged.events); !problem.empty())
            return std::unexpected(where + problem);
    }
    return replay;
}

}  // namespace iraklia::bots
