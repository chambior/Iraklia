// Surface Python du cœur : charger une carte, créer une partie, jouer des actions, lister les coups
// légaux, lire l'état. Les actions, événements et états passent en JSON (texte) : même format que
// le protocole (docs/protocol.md). Python orchestre, C++ boucle : les opérations lourdes (recherche,
// playouts) restent côté C++.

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

/// Une partie : le plateau qu'elle partage (l'état seul ne sait pas décoder ses indices), l'état et
/// son hasard (la graine suffit à rejouer la partie à l'identique).
struct PyState {
    std::shared_ptr<const Board> board;
    State state;
    Pcg32Rng rng;
};

/// Action refusée par le moteur (sous-classe de `ValueError` côté Python).
struct IllegalActionError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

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

/// Le plateau de la carte, avec les règles de la partie (une copie : la carte chargée est partagée).
std::shared_ptr<const Board> with_rules(const std::shared_ptr<const Board>& board, const std::string& rules_json) {
    auto played = std::make_shared<Board>(*board);
    played->rules = parse_rules(rules_json);
    return played;
}

}  // namespace

NB_MODULE(iraklia_core, m) {
    m.doc() = "Cœur de règles d'Iraklia (C++23)";
    nb::exception<IllegalActionError>(m, "IllegalAction", PyExc_ValueError);

    nb::class_<std::shared_ptr<const Board>>(m, "Board")
        .def_static("load",
                    [](const std::string& path) {
                        auto board = load_board(path);
                        if (!board) throw std::runtime_error(board.error());
                        return std::make_shared<const Board>(std::move(*board));
                    },
                    nb::arg("path"), "Charge une carte au format v1.")
        .def_prop_ro("players", [](const std::shared_ptr<const Board>& b) { return int{b->players}; });

    nb::class_<PyState>(m, "State")
        .def_prop_ro("cycle", [](const PyState& s) { return int{s.state.cycle}; })
        .def_prop_ro("phase", [](const PyState& s) { return std::string(to_string(s.state.phase)); })
        .def_prop_ro("current_player", [](const PyState& s) { return int{current_player(s.state)}; },
                     "Joueur qui doit décider (0 si la partie est finie).")
        .def("gold", [](const PyState& s, int player) {
            return int{s.state.player(checked_player(s, player)).gold};
        })
        .def("snapshot", [](const PyState& s) { return snapshot(*s.board, s.state).dump(); },
             "L'état complet, en JSON (même format que les traces de tests).")
        .def("view", [](const PyState& s, int player) {
                 if (player != 0) checked_player(s, player);
                 return state_view(*s.board, s.state, static_cast<PlayerId>(player)).dump();
             },
             nb::arg("player"), "L'état vu par ce joueur (0 : spectateur), en JSON, comme le protocole.")
        .def("copy", [](const PyState& s) { return s; }, "Une copie indépendante (état et hasard).")
        .def("legal_actions",
             [](const PyState& s) {
                 const auto list = std::make_unique<ActionList>();  // grande : pas sur la pile
                 legal_actions(*s.board, s.state, *list);
                 nlohmann::json out = nlohmann::json::array();
                 for (const Action& action : *list) out.push_back(action_to_json(*s.board, action));
                 return out.dump();
             },
             "Les actions que `current_player` peut jouer (JSON), avec les simplifications de legal.hpp.")
        .def("apply",
             [](PyState& s, const std::string& action_json) {
                 const auto data = nlohmann::json::parse(action_json, nullptr, /*allow_exceptions=*/false);
                 if (data.is_discarded()) throw std::invalid_argument("action : JSON illisible");
                 const auto action = action_from_json(*s.board, data);
                 if (!action) throw std::invalid_argument(action.error());
                 // un refus ne consomme aucun tirage : on reprend le hasard tel qu'il était
                 const Pcg32Rng rng_before = s.rng;
                 EventLog log;
                 if (const ErrorCode error = apply(*s.board, s.state, *action, s.rng, log); error != ErrorCode::ok) {
                     s.rng = rng_before;
                     throw IllegalActionError(std::string(message(error)));
                 }
                 nlohmann::json events = nlohmann::json::array();
                 for (const Event& event : log.events) events.push_back(event_to_json(*s.board, event));
                 return events.dump();
             },
             nb::arg("action"), "Joue une action (JSON) ; renvoie les événements (JSON) ou lève IllegalAction.")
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
                     throw IllegalActionError(std::string(message(error)));
                 }
                 nlohmann::json events = nlohmann::json::array();
                 for (const Event& event : log.events) events.push_back(event_to_json(*s.board, event));
                 // le décodage a vérifié que le joueur de l'action est un nombre valide
                 const auto player = static_cast<PlayerId>(data.value("player", 0));
                 const UndoStep step = undo_step(before, player, log.events, s.state);
                 return std::make_pair(events.dump(), std::string(to_string(step)));
             },
             nb::arg("action"),
             "Comme apply, et classe le coup pour l'annulation du tour (docs/annulation.md) : renvoie "
             "(événements JSON, 'reversible' | 'irreversible' | 'turn_over' | 'outside').")
        .def("restore",
             [](PyState& s, const PyState& saved) { s.state = saved.state; },
             nb::arg("saved"),
             "Annulation du tour : reprend l'état d'une sauvegarde (copy), sans toucher au hasard en cours.");

    m.def("rules",
          [](const std::string& rules_json) { return rules_to_json(parse_rules(rules_json)).dump(); },
          nb::arg("rules") = "{}",
          "Règles complètes (JSON) à partir de règles partielles ; lève ValueError si elles sont invalides.");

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
          "Crée une partie (règles : JSON, voir `rules`) et lance le premier cycle.");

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
          "Comme new_game, mais renvoie aussi les événements du début de partie (JSON).");

    m.def("state_from_snapshot",
          [](const std::shared_ptr<const Board>& board, const std::string& snapshot_json, std::uint64_t seed) {
              const auto data = nlohmann::json::parse(snapshot_json, nullptr, /*allow_exceptions=*/false);
              if (data.is_discarded()) throw std::invalid_argument("instantané : JSON illisible");
              auto state = state_from_snapshot(*board, data);
              if (!state) throw std::invalid_argument(state.error());
              return PyState{board, *state, Pcg32Rng(seed)};
          },
          nb::arg("board"), nb::arg("snapshot"), nb::arg("seed"),
          "Recharge un état depuis un instantané (position préparée, tests).");
}
