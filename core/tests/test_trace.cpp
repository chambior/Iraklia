// Test différentiel : rejoue les parties enregistrées par le moteur Python (voir
// server/tests/core_trace.py) et exige les mêmes états et les mêmes événements, coup par coup.

#include <fstream>

#include "helpers.hpp"
#include "iraklia/cycle.hpp"

using namespace testing_helpers;
using nlohmann::json;

namespace {

json events_json(const EventLog& log) {
    json out = json::array();
    for (const Event& event : log.events) out.push_back(event_to_json(event));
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

}  // namespace

TEST_CASE("les parties d'offrandes de Python se rejouent à l'identique") {
    std::ifstream in(std::filesystem::path(DATA_DIR) / "offerings_traces.json");
    REQUIRE(in.good());
    const json traces = json::parse(in);
    REQUIRE(traces.size() >= 12);

    for (const json& trace : traces) {
        const int players = trace.at("players").get<int>();
        const int seed = trace.at("seed").get<int>();
        INFO("joueurs = " << players << ", graine = " << seed);

        const Board board = load_map(players);
        ReplayRng rng(draws_from(trace.at("draws")));
        EventLog log;
        auto created = new_game(board, rng, log);
        REQUIRE(created.has_value());
        State state = *created;

        CHECK(snapshot(board, state) == trace.at("initial").at("state"));
        CHECK(events_json(log) == trace.at("initial").at("events"));

        std::size_t step_number = 0;
        for (const json& step : trace.at("steps")) {
            INFO("coup " << step_number++ << " : " << step.at("action").dump());
            const auto action = action_from_json(step.at("action"));
            REQUIRE(action.has_value());

            const State before = state;
            log.events.clear();
            const ErrorCode code = apply(board, state, *action, rng, log);
            if (step.at("ok").get<bool>()) {
                REQUIRE(code == ErrorCode::ok);
                CHECK(events_json(log) == step.at("events"));
                CHECK(snapshot(board, state) == step.at("state"));
            } else {
                CHECK(code != ErrorCode::ok);
                CHECK(state == before);
                CHECK(log.events.empty());
            }
        }
        CHECK(state.phase == Phase::actions);
        CHECK(rng.ok());
        CHECK(rng.exhausted());
    }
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

TEST_CASE("arrange_gods et refresh_creatures reproduisent Python sur des entrées variées") {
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
            refresh_creatures(state, rng);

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

TEST_CASE("décodage des actions JSON") {
    CHECK(action_from_json({{"_", "PlaceBid"}, {"player", 2}, {"god", "ares"}, {"amount", 4}}).value() ==
          Action::make(PlaceBid{2, God::ares, 4}));
    CHECK(action_from_json({{"_", "PlaceBid"}, {"player", 2}, {"god", "apollo"}}).value() ==
          Action::make(PlaceBid{2, God::apollo, 0}));
    CHECK_FALSE(action_from_json({{"_", "PlaceBid"}, {"player", 2}, {"god", "hermes"}}).has_value());
    CHECK_FALSE(action_from_json({{"_", "Teleport"}}).has_value());
    CHECK_FALSE(action_from_json({{"player", 2}}).has_value());
}
