// Surface Python minimale du cœur : charger une carte, créer une partie, lire l'état.
// Python orchestre, C++ boucle : les opérations lourdes (recherche, playouts) vivront côté C++.

#include <memory>
#include <stdexcept>
#include <string>

#include <nanobind/nanobind.h>
#include <nanobind/stl/string.h>
#include <nlohmann/json.hpp>

#include "iraklia/engine.hpp"
#include "iraklia/json_io.hpp"

namespace nb = nanobind;
using namespace iraklia;

namespace {

/// Un état avec le plateau qu'il partage (l'état seul ne sait pas décoder ses indices).
struct PyState {
    std::shared_ptr<const Board> board;
    State state;
};

}  // namespace

NB_MODULE(iraklia_core, m) {
    m.doc() = "Cœur de règles d'Iraklia (C++23)";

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
        .def("gold", [](const PyState& s, int player) {
            if (player < 1 || player > s.state.player_count) throw nb::index_error("joueur inconnu");
            return int{s.state.player(static_cast<PlayerId>(player)).gold};
        })
        .def("snapshot", [](const PyState& s) { return snapshot(*s.board, s.state).dump(); },
             "L'état complet, en JSON (même format que les traces de tests).");

    m.def("new_game",
          [](const std::shared_ptr<const Board>& board, std::uint64_t seed) {
              Pcg32Rng rng(seed);
              NullSink sink;
              auto state = new_game(*board, rng, sink);
              if (!state) throw std::runtime_error(std::string(message(state.error())));
              return PyState{board, *state};
          },
          nb::arg("board"), nb::arg("seed"), "Crée une partie et lance le premier cycle.");
}
