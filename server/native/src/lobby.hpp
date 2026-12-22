// Game lobbies: seats, start, applying actions. Pure logic, no network. Port of server/src/iraklia/lobby.py.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "gamelog.hpp"
#include "iraklia/board.hpp"
#include "iraklia/rng.hpp"
#include "iraklia/state.hpp"
#include "iraklia/undo.hpp"
#include "protocol.hpp"

namespace iraklia::server {

/// Request refused (lobby full, invalid token, another player's action...).
struct LobbyError : CodedError { using CodedError::CodedError; };

struct Seat {
    std::string name, token;
    std::optional<std::string> color;  // "#rrggbb" chosen by the player; empty: the seat's colour
    std::string backdrop = "dark";
};

/// A game: the board with its rules, the state and its randomness (the seed is enough to replay it).
struct Game {
    std::shared_ptr<const Board> board;
    State state;
    Pcg32Rng rng;
};

class Room {
public:
    Room(std::string id, const json& players, std::optional<std::uint64_t> seed, Recorder recorder, const std::optional<json>& rules);

    const std::string& id() const { return id_; }
    int players() const { return static_cast<int>(seats_.size()); }
    const json& rules() const { return rules_; }
    bool started() const { return game_ != nullptr; }
    bool finished() const;
    bool full() const;
    /// Finished, or no activity for longer than its limit.
    bool idle(double now) const;
    double last_active() const { return last_active_; }

    json names() const;
    json colors() const;  // chosen colour and backdrop per seat, null: the seat's colour

    struct Seated { int seat; std::string token; };
    /// Takes a seat, or takes back one's own with its token.
    Seated join(const std::string& name, const std::optional<std::string>& token);
    void set_color(int seat, const std::string& color, const std::string& backdrop);
    json start();
    /// The state as player `seat` can see it.
    json view(int seat) const;
    json act(int player, const json& action);
    json undo(int player, bool all);
    /// Adds a line to the log: no effect on the game.
    void note(const std::string& kind, Fields fields = {}) { record(kind, std::move(fields)); }

    /// Rebuilds a lobby from its log; nullptr if the log does not replay identically.
    static std::shared_ptr<Room> restore(const std::vector<json>& entries, Recorder recorder);

private:
    struct Saved { State state; json action; std::int64_t seq; };  // before a reversible move
    struct Played { json events; UndoStep step; };

    std::string color_of(int seat) const;
    json begin_game();
    Played play(const json& action);  // throws CodedError: engine.<code> or lobby.invalid_action
    void track_undo(const State& before, const json& action, UndoStep step, const json& events);
    json rewind(int player, std::size_t count, bool all);
    void record(const std::string& kind, Fields fields);

    std::string id_;
    json rules_;
    std::vector<std::optional<Seat>> seats_;
    std::unique_ptr<Game> game_;
    std::uint64_t seed_ = 0;
    Recorder recorder_;
    std::int64_t seq_ = 0;
    double last_active_ = 0;
    std::vector<Saved> undo_;
    std::optional<std::string> undo_after_;  // what `Revenir` cannot go back past (docs/annulation.md)
};

class Lobby {
public:
    static constexpr std::size_t kMaxRooms = 200;
    explicit Lobby(std::function<Recorder(const std::string&)> recorder_for = {}) : recorder_for_(std::move(recorder_for)) {}

    /// Restores the lobbies from before a restart, most recent first; returns how many.
    int restore(std::vector<Resumable> logs);
    /// The existing lobby (its rules stay its own), or a new one.
    std::shared_ptr<Room> room(const std::string& id, const json& players, const std::optional<json>& rules);
    int purge(double now);
    std::size_t size() const { return rooms_.size(); }

    /// Lobbies where someone is connected (given by the hub): never dropped.
    std::function<bool(const Room&)> in_use = [](const Room&) { return false; };

private:
    std::vector<std::shared_ptr<Room>> rooms_;
    std::function<Recorder(const std::string&)> recorder_for_;
};

/// The map file for this number of players; throws CodedError (board.no_map).
json load_map(const json& players);

}  // namespace iraklia::server
