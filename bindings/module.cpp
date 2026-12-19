// Python surface of the core: load a map, create a game, play actions, list legal moves, read the
// state. Actions, events and states go through JSON (text): same format as the protocol
// (docs/protocol.md). Python orchestrates, C++ loops: the heavy operations (search, playouts)
// stay on the C++ side.

#include <memory>
#include <stdexcept>
#include <string>

#include <nanobind/nanobind.h>
#include <nanobind/stl/pair.h>
#include <nanobind/stl/string.h>
#include <nlohmann/json.hpp>

#include "iraklia/engine.hpp"
#include "iraklia/json_io.hpp"
#include "iraklia/legal.hpp"
#include "iraklia/undo.hpp"

namespace nb = nanobind;
using namespace iraklia;

namespace {

/// A game: the board it shares (the state alone cannot decode its indices), the state and its
/// randomness (the seed is enough to replay the game identically).
struct PyState {
    std::shared_ptr<const Board> board;
    State state;
    Pcg32Rng rng;
};

/// Action rejected by the engine (subclass of `ValueError` on the Python side). The message is
/// `message(code)` (French); the Python exception also carries `code`, the stable `code_name`
/// (docs/protocol.md, `engine.<code>`).
struct IllegalActionError : std::runtime_error {
    explicit IllegalActionError(ErrorCode error)
        : std::runtime_error(std::string(message(error))), code(code_name(error)) {}
    std::string code;
};

/// The Python class `IllegalAction` (created at import).
PyObject* illegal_action_type = nullptr;

PlayerId checked_player(const PyState& s, int player) {
    if (player < 1 || player > s.state.player_count) throw nb::index_error("joueur inconnu");
    return static_cast<PlayerId>(player);
}

Rules parse_rules(const std::string& rules_json) {
    const auto data = nlohmann::json::parse(rules_json, nullptr, /*allow_exceptions=*/false);
    if (data.is_discarded()) throw std::invalid_argument("règles : JSON illisible");
    auto rules = rules_from_json(data);
    if (!rules) throw std::invalid_argument(rules.error());
    return *rules;
}

/// The map's board, with the game's rules (a copy: the loaded map is shared).
std::shared_ptr<const Board> with_rules(const std::shared_ptr<const Board>& board, const std::string& rules_json) {
    auto played = std::make_shared<Board>(*board);
    played->rules = parse_rules(rules_json);
    return played;
}

}  // namespace

NB_MODULE(iraklia_core, m) {
    m.doc() = "Iraklia rules core (C++23)";
    illegal_action_type = PyErr_NewExceptionWithDoc(
        "iraklia_core.IllegalAction", "Action rejected by the engine; `code`: the ErrorCode's stable name.",
        PyExc_ValueError, nullptr);
    if (illegal_action_type == nullptr) throw nb::python_error();
    m.attr("IllegalAction") = nb::handle(illegal_action_type);
    nb::register_exception_translator([](const std::exception_ptr& p, void*) {
        try {
            std::rethrow_exception(p);
        } catch (const IllegalActionError& error) {
            nb::object instance = nb::handle(illegal_action_type)(nb::str(error.what()));
            instance.attr("code") = nb::str(error.code.c_str());
            PyErr_SetObject(illegal_action_type, instance.ptr());
        }
    });

    nb::class_<std::shared_ptr<const Board>>(m, "Board")
        .def_static("load",
                    [](const std::string& path) {
                        auto board = load_board(path);
                        if (!board) throw std::runtime_error(board.error());
                        return std::make_shared<const Board>(std::move(*board));
                    },
                    nb::arg("path"), "Loads a map in v1 format.")
        .def_prop_ro("players", [](const std::shared_ptr<const Board>& b) { return int{b->players}; });

    nb::class_<PyState>(m, "State")
        .def_prop_ro("cycle", [](const PyState& s) { return int{s.state.cycle}; })
        .def_prop_ro("phase", [](const PyState& s) { return std::string(to_string(s.state.phase)); })
        .def_prop_ro("current_player", [](const PyState& s) { return int{current_player(s.state)}; },
                     "Player who must decide (0 if the game is over).")
        .def("gold", [](const PyState& s, int player) {
            return int{s.state.player(checked_player(s, player)).gold};
        })
        .def("snapshot", [](const PyState& s) { return snapshot(*s.board, s.state).dump(); },
             "The full state, as JSON (same format as the test traces).")
        .def("view", [](const PyState& s, int player) {
                 if (player != 0) checked_player(s, player);
                 return state_view(*s.board, s.state, static_cast<PlayerId>(player)).dump();
             },
             nb::arg("player"), "The state as seen by this player (0: spectator), as JSON, like the protocol.")
        .def("copy", [](const PyState& s) { return s; }, "An independent copy (state and randomness).")
        .def("legal_actions",
             [](const PyState& s) {
                 const auto list = std::make_unique<ActionList>();  // large: not on the stack
                 legal_actions(*s.board, s.state, *list);
                 nlohmann::json out = nlohmann::json::array();
                 for (const Action& action : *list) out.push_back(action_to_json(*s.board, action));
                 return out.dump();
             },
             "The actions `current_player` can play (JSON), with the simplifications of legal.hpp.")
        .def("apply",
             [](PyState& s, const std::string& action_json) {
                 const auto data = nlohmann::json::parse(action_json, nullptr, /*allow_exceptions=*/false);
                 if (data.is_discarded()) throw std::invalid_argument("action : JSON illisible");
                 const auto action = action_from_json(*s.board, data);
                 if (!action) throw std::invalid_argument(action.error());
                 // a rejection consumes no draw: restore the randomness as it was
                 const Pcg32Rng rng_before = s.rng;
                 EventLog log;
                 if (const ErrorCode error = apply(*s.board, s.state, *action, s.rng, log); error != ErrorCode::ok) {
                     s.rng = rng_before;
                     throw IllegalActionError(error);
                 }
                 nlohmann::json events = nlohmann::json::array();
                 for (const Event& event : log.events) events.push_back(event_to_json(*s.board, event));
                 return events.dump();
             },
             nb::arg("action"), "Plays an action (JSON); returns the events (JSON) or raises IllegalAction.")
        .def("apply_turn",
             [](PyState& s, const std::string& action_json) {
                 const auto data = nlohmann::json::parse(action_json, nullptr, /*allow_exceptions=*/false);
                 if (data.is_discarded()) throw std::invalid_argument("action : JSON illisible");
                 const auto action = action_from_json(*s.board, data);
                 if (!action) throw std::invalid_argument(action.error());
                 const Pcg32Rng rng_before = s.rng;
                 const State before = s.state;
                 EventLog log;
                 if (const ErrorCode error = apply(*s.board, s.state, *action, s.rng, log); error != ErrorCode::ok) {
                     s.rng = rng_before;
                     throw IllegalActionError(error);
                 }
                 nlohmann::json events = nlohmann::json::array();
                 for (const Event& event : log.events) events.push_back(event_to_json(*s.board, event));
                 // decoding has checked that the action's player is a valid number
                 const auto player = static_cast<PlayerId>(data.value("player", 0));
                 const UndoStep step = undo_step(before, player, log.events, s.state);
                 return std::make_pair(events.dump(), std::string(to_string(step)));
             },
             nb::arg("action"),
             "Like apply, and classifies the move for turn undo (docs/annulation.md): returns "
             "(JSON events, 'reversible' | 'irreversible' | 'turn_over' | 'outside').")
        .def("restore",
             [](PyState& s, const PyState& saved) { s.state = saved.state; },
             nb::arg("saved"),
             "Turn undo: restores the state from a saved copy (copy), without touching the current randomness.");

    m.def("rules",
          [](const std::string& rules_json) { return rules_to_json(parse_rules(rules_json)).dump(); },
          nb::arg("rules") = "{}",
          "Full rules (JSON) from partial rules; raises ValueError if they are invalid.");

    m.def("new_game",
          [](const std::shared_ptr<const Board>& board, std::uint64_t seed, const std::string& rules_json) {
              const auto played = with_rules(board, rules_json);
              Pcg32Rng rng(seed);
              NullSink sink;
              auto state = new_game(*played, rng, sink);
              if (!state) throw std::runtime_error(std::string(message(state.error())));
              return PyState{played, *state, rng};
          },
          nb::arg("board"), nb::arg("seed"), nb::arg("rules") = "{}",
          "Creates a game (rules: JSON, see `rules`) and starts the first round.");

    m.def("start_game",
          [](const std::shared_ptr<const Board>& board, std::uint64_t seed, const std::string& rules_json) {
              const auto played = with_rules(board, rules_json);
              Pcg32Rng rng(seed);
              EventLog log;
              auto state = new_game(*played, rng, log);
              if (!state) throw std::runtime_error(std::string(message(state.error())));
              nlohmann::json events = nlohmann::json::array();
              for (const Event& event : log.events) events.push_back(event_to_json(*played, event));
              return std::make_pair(PyState{played, *state, rng}, events.dump());
          },
          nb::arg("board"), nb::arg("seed"), nb::arg("rules") = "{}",
          "Like new_game, but also returns the events of the start of the game (JSON).");

    m.def("state_from_snapshot",
          [](const std::shared_ptr<const Board>& board, const std::string& snapshot_json, std::uint64_t seed) {
              const auto data = nlohmann::json::parse(snapshot_json, nullptr, /*allow_exceptions=*/false);
              if (data.is_discarded()) throw std::invalid_argument("instantané : JSON illisible");
              auto state = state_from_snapshot(*board, data);
              if (!state) throw std::invalid_argument(state.error());
              return PyState{board, *state, Pcg32Rng(seed)};
          },
          nb::arg("board"), nb::arg("snapshot"), nb::arg("seed"),
          "Reloads a state from a snapshot (prepared position, tests).");
}
