// Differential test: replays the games recorded by the Python engine (see
// server/tests/core_trace.py) and requires the same states and events, move by move.

#include <fstream>

#include "helpers.hpp"
#include "iraklia/cycle.hpp"

using namespace testing_helpers;
using nlohmann::json;

namespace {

/// The events as the Python engine wrote them: the `args` of `CreatureEffect` (added in 1.1.1, after
/// the traces were frozen) are left out of the comparison.
json events_json(const Board& board, const EventLog& log) {
    json out = json::array();
    for (const Event& event : log.events) {
        json written = event_to_json(board, event);
        if (written.at("_") == "CreatureEffect") written.erase("args");
        out.push_back(std::move(written));
    }
    return out;
}

std::vector<Draw> draws_from(const json& list) {
    std::vector<Draw> draws;
    for (const json& entry : list) {
        Draw draw;
        if (entry.at("op") == "shuffle") {
            draw.op = Draw::Op::shuffle;
            draw.perm = entry.at("perm").get<std::vector<std::uint8_t>>();
        } else {
            draw.op = Draw::Op::die;
            draw.face = entry.at("face").get<std::uint8_t>();
        }
        draws.push_back(std::move(draw));
    }
    return draws;
}

/// Replays each game of `file` and compares states and events move by move.
std::size_t replay_file(const char* file, std::size_t minimum) {
    std::ifstream in(std::filesystem::path(DATA_DIR) / file);
    REQUIRE(in.good());
    const json traces = json::parse(in);
    REQUIRE(traces.size() >= minimum);

    for (const json& trace : traces) {
        const int players = trace.at("players").get<int>();
        const int seed = trace.at("seed").get<int>();
        INFO(file << " : joueurs = " << players << ", graine = " << seed);

        Board board = load_map(players);
        board.rules = trace.contains("rules") ? rules_from_json(trace.at("rules")).value() : kRules_1_0_0;  // no version: 1.0.0
        ReplayRng rng(draws_from(trace.at("draws")));
        EventLog log;
        State state;
        if (trace.value("from_snapshot", false)) {  // position prepared on the Python side
            auto loaded = state_from_snapshot(board, trace.at("initial").at("state"));
            REQUIRE(loaded.has_value());
            state = *loaded;
        } else {
            auto created = new_game(board, rng, log);
            REQUIRE(created.has_value());
            state = *created;
            CHECK(events_json(board, log) == trace.at("initial").at("events"));
        }
        CHECK(snapshot(board, state) == trace.at("initial").at("state"));

        std::size_t step_number = 0;
        for (const json& step : trace.at("steps")) {
            INFO("coup " << step_number++ << " : " << step.at("action").dump());
            const auto action = action_from_json(board, step.at("action"));
            REQUIRE(action.has_value());

            const State before = state;
            log.events.clear();
            const ErrorCode code = apply(board, state, *action, rng, log);
            if (step.at("ok").get<bool>()) {
                REQUIRE(code == ErrorCode::ok);
                if (!legacy_sylph(step.at("action"))) {
                    CHECK(action_to_json(board, *action) == step.at("action"));  // and is written back identically
                    CHECK(events_json(board, log) == step.at("events"));
                }
                CHECK(snapshot(board, state) == step.at("state"));
                // the snapshot reloads identically (byte for byte)
                const auto reloaded = state_from_snapshot(board, snapshot(board, state));
                REQUIRE(reloaded.has_value());
                CHECK(*reloaded == state);
            } else {
                CHECK(code != ErrorCode::ok);
                CHECK(state == before);
                CHECK(log.events.empty());
            }
        }
        CHECK(std::string(to_string(state.phase)) == trace.at("final_phase").get<std::string>());
        CHECK(rng.ok());
        CHECK(rng.exhausted());
    }
    return traces.size();
}

}  // namespace

TEST_CASE("Python's offerings games replay identically") {
    replay_file("offerings_traces.json", 12);
}

TEST_CASE("Python's multi-round games and victories replay identically") {
    replay_file("game_traces.json", 100);
}

namespace {

God god_named(const json& name) { return god_from_string(name.get<std::string>()).value(); }

Creature creature_named(const json& name) {
    return name.is_null() ? Creature::none : creature_from_string(name.get<std::string>()).value();
}

SmallVec<God, 4> gods_from(const json& list) {
    SmallVec<God, 4> out;
    for (const json& name : list) out.push_back(god_named(name));
    return out;
}

json gods_json(const SmallVec<God, 4>& gods) {
    json out = json::array();
    for (const God god : gods) out.push_back(std::string(to_string(god)));
    return out;
}

template <std::size_t N>
json creatures_json(const SmallVec<Creature, N>& list) {
    json out = json::array();
    for (const Creature c : list) out.push_back(std::string(to_string(c)));
    return out;
}

template <std::size_t N>
void fill(SmallVec<Creature, N>& vec, const json& list) {
    vec.clear();
    for (const json& name : list) vec.push_back(creature_named(name));
}

}  // namespace

TEST_CASE("arrange_gods and refresh_creatures match Python on varied inputs") {
    std::ifstream in(std::filesystem::path(DATA_DIR) / "cycle_traces.json");
    REQUIRE(in.good());
    const json cases = json::parse(in);
    std::size_t arranged = 0, refreshed = 0;

    for (const json& c : cases) {
        ReplayRng rng(draws_from(c.at("draws")));
        if (c.at("kind") == "arrange_gods") {
            ++arranged;
            INFO("joueurs = " << c.at("players") << ", cycle = " << c.at("cycle"));
            const auto result = arrange_gods(c.at("cycle").get<std::uint16_t>(),
                                             c.at("players").get<std::uint8_t>(),
                                             gods_from(c.at("previous_visible")),
                                             gods_from(c.at("previous_hidden")), rng);
            CHECK(gods_json(result.visible) == c.at("visible"));
            CHECK(gods_json(result.hidden) == c.at("hidden"));
        } else {
            ++refreshed;
            INFO("cycle = " << c.at("cycle") << ", piste = " << c.at("track").dump());
            State state;
            state.cycle = c.at("cycle").get<std::uint16_t>();
            for (std::size_t i = 0; i < 3; ++i) state.creature_track[i] = creature_named(c.at("track")[i]);
            fill(state.creature_draw, c.at("draw"));
            fill(state.creature_discard, c.at("discard"));
            refresh_creatures(state, rng, false);  // order of the Python version

            json track = json::array();
            for (const Creature t : state.creature_track) {
                track.push_back(t == Creature::none ? json(nullptr) : json(std::string(to_string(t))));
            }
            CHECK(track == c.at("after").at("track"));
            CHECK(creatures_json(state.creature_draw) == c.at("after").at("draw"));
            CHECK(creatures_json(state.creature_discard) == c.at("after").at("discard"));
        }
        CHECK(rng.ok());
        CHECK(rng.exhausted());
    }
    CHECK(arranged == 84);
    CHECK(refreshed == 200);
}

TEST_CASE("decoding JSON actions") {
    const Board board = load_map(2);
    CHECK(action_from_json(board, {{"_", "PlaceBid"}, {"player", 2}, {"god", "ares"}, {"amount", 4}}).value() ==
          Action::make(PlaceBid{2, God::ares, 4}));
    CHECK(action_from_json(board, {{"_", "PlaceBid"}, {"player", 2}, {"god", "apollo"}}).value() ==
          Action::make(PlaceBid{2, God::apollo, 0}));
    CHECK_FALSE(action_from_json(board, {{"_", "PlaceBid"}, {"player", 2}, {"god", "hermes"}}).has_value());
    CHECK_FALSE(action_from_json(board, {{"_", "Teleport"}}).has_value());
    CHECK_FALSE(action_from_json(board, {{"player", 2}}).has_value());
}
