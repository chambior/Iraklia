// Coups légaux : le générateur C++ doit produire exactement ceux de `legal.py` (traces de Python),
// sans doublon, sans jamais proposer un coup que `apply` refuse, et tenir dans la liste.

#include <bit>
#include <fstream>
#include <set>

#include "helpers.hpp"
#include "iraklia/legal.hpp"

using namespace testing_helpers;
using nlohmann::json;

namespace {

using Bytes = std::array<std::byte, sizeof(Action)>;

Bytes bytes_of(const Action& action) { return std::bit_cast<Bytes>(action); }

std::string describe(const Action& action) {
    static constexpr const char* digits = "0123456789abcdef";
    std::string text = "action " + std::to_string(static_cast<int>(action.kind())) + " :";
    for (const std::byte b : bytes_of(action)) {
        text += ' ';
        text += digits[std::to_integer<unsigned>(b) >> 4];
        text += digits[std::to_integer<unsigned>(b) & 15U];
    }
    return text;
}

struct Totals {
    std::size_t states = 0;
    std::size_t actions = 0;
    std::size_t largest = 0;
};

/// Compare les coups légaux de `state` à ceux de Python (`expected`, au format JSON des actions).
void check_state(const Board& board, const State& state, const json& expected, Totals& totals) {
    ActionList list;
    legal_actions(board, state, list);
    REQUIRE_FALSE(list.truncated());

    std::set<Bytes> mine;
    for (const Action& action : list) {
        CHECK(mine.insert(bytes_of(action)).second);  // pas de doublon
    }
    std::set<Bytes> theirs;
    for (const json& data : expected) {
        const auto action = action_from_json(board, data);
        REQUIRE(action.has_value());
        theirs.insert(bytes_of(*action));
        if (!legacy_sylph(data)) CHECK(action_to_json(board, *action) == data);  // l'écriture JSON est celle de Python
        if (!mine.contains(bytes_of(*action))) FAIL_CHECK("manque : " << data.dump());
    }
    for (const Action& action : list) {
        if (!theirs.contains(bytes_of(action))) FAIL_CHECK("en trop : " << describe(action));
    }
    CHECK(list.size() == expected.size());
    ++totals.states;
    totals.actions += list.size();
    totals.largest = std::max(totals.largest, list.size());
}

}  // namespace

TEST_CASE("les coups légaux sont ceux de legal.py sur toutes les positions des traces") {
    Totals totals;
    for (const char* file : {"offerings_traces.json", "game_traces.json"}) {
        std::ifstream in(std::filesystem::path(DATA_DIR) / file);
        REQUIRE(in.good());
        const json traces = json::parse(in);
        for (const json& trace : traces) {
            const int players = trace.at("players").get<int>();
            INFO(file << " : joueurs = " << players << ", graine = " << trace.at("seed"));
            Board board = load_map(players);
            board.rules = trace.contains("rules") ? rules_from_json(trace.at("rules")).value() : kRules_1_0_0;  // sans version : 1.0.0
            const auto initial = state_from_snapshot(board, trace.at("initial").at("state"));
            REQUIRE(initial.has_value());
            check_state(board, *initial, trace.at("initial").at("legal"), totals);
            std::size_t step_number = 0;
            for (const json& step : trace.at("steps")) {
                ++step_number;
                if (!step.at("ok").get<bool>()) continue;
                INFO("après le coup " << step_number << " : " << step.at("action").dump());
                const auto state = state_from_snapshot(board, step.at("state"));
                REQUIRE(state.has_value());
                check_state(board, *state, step.at("legal"), totals);
            }
        }
    }
    CHECK(totals.states > 1200);
    CHECK(totals.largest > 150);  // les achats de créatures donnent les plus longues listes
}

TEST_CASE("des parties jouées au hasard parmi les coups légaux vont à leur terme") {
    std::size_t finished = 0, bought = 0, largest = 0;
    for (const int players : {2, 3, 4, 5}) {
        for (std::uint64_t seed = 1; seed <= 6; ++seed) {
            INFO("joueurs = " << players << ", graine = " << seed);
            const Board board = load_map(players);
            Pcg32Rng rng(seed);
            Pcg32Rng chooser(seed + 1000);
            NullSink sink;
            State state = *new_game(board, rng, sink);
            ActionList list;
            for (std::size_t step = 0; step < 6000 && state.phase != Phase::finished; ++step) {
                legal_actions(board, state, list);
                REQUIRE_FALSE(list.truncated());
                REQUIRE_FALSE(list.empty());
                REQUIRE(current_player(state) != 0);
                largest = std::max(largest, list.size());
                // on joue plutôt autre chose que finir son tour, pour que la partie ne soit pas vide
                std::vector<const Action*> busy;
                for (const Action& action : list) {
                    if (action.kind() != ActionKind::end_turn) busy.push_back(&action);
                }
                const bool rush = busy.empty() || chooser.below(100) < 7;
                const Action& pick = rush ? list[chooser.below(static_cast<std::uint32_t>(list.size()))]
                                          : *busy[chooser.below(static_cast<std::uint32_t>(busy.size()))];
                bought += pick.kind() == ActionKind::buy_creature ? 1U : 0U;
                REQUIRE(apply(board, state, pick, rng, sink) == ErrorCode::ok);
            }
            finished += state.phase == Phase::finished ? 1U : 0U;
            if (state.phase == Phase::finished) {
                CHECK(current_player(state) == 0);
                legal_actions(board, state, list);
                CHECK(list.empty());
            }
        }
    }
    CHECK(bought > 50);
    CHECK(finished > 0);
    CHECK(largest > 50);
}

TEST_CASE("la liste d'actions a une capacité fixe et signale la troncature") {
    ActionList list;
    CHECK(list.empty());
    for (std::size_t i = 0; i < kMaxLegalActions; ++i) list.push(Action::make(EndTurn{1, 0}));
    CHECK(list.size() == kMaxLegalActions);
    CHECK_FALSE(list.truncated());
    list.push(Action::make(Stand{1}));
    CHECK(list.size() == kMaxLegalActions);
    CHECK(list.truncated());
    list.clear();
    CHECK(list.empty());
    CHECK_FALSE(list.truncated());
}
