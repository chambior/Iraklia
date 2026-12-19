#include "protocol.hpp"
#include "server_url.hpp"

#include <cstdio>
#include <cstdlib>

using namespace iraklia::protocol;

#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

int main() {
    // server address: the host only, tried with wss:// then ws://
    CHECK(iraklia::server_address("127.0.0.1:39250") == "127.0.0.1:39250");
    CHECK(iraklia::server_address("  localhost:8765 ") == "localhost:8765");
    CHECK(iraklia::server_address("ws://127.0.0.1:39250") == "127.0.0.1:39250");
    CHECK(iraklia::server_address("wss://iraklia.tchkll.fr/ws") == "iraklia.tchkll.fr/ws");
    CHECK(iraklia::server_address("https://iraklia.tchkll.fr") == "iraklia.tchkll.fr");
    CHECK(iraklia::server_address("http://127.0.0.1:1") == "127.0.0.1:1");
    CHECK(iraklia::server_address("") == "");
    CHECK((iraklia::server_url_candidates("127.0.0.1:39250") == std::vector<std::string>{"ws://127.0.0.1:39250", "wss://127.0.0.1:39250"}));
    CHECK((iraklia::server_url_candidates("jeu.example.org:39039") == std::vector<std::string>{"wss://jeu.example.org:39039", "ws://jeu.example.org:39039"}));
    CHECK((iraklia::server_url_candidates("ws://iraklia.tchkll.fr/ws") == std::vector<std::string>{"wss://iraklia.tchkll.fr/ws"}));  // no port: never in clear
    CHECK(iraklia::server_url_candidates(" ").empty());
    {   // 1.0.9: chosen color (client -> server) and lobby colors
        const auto sc = encode(SetColor{"#112233", "light"});
        const auto back = decode(sc.data(), sc.size());
        CHECK(back && std::holds_alternative<SetColor>(*back) && std::get<SetColor>(*back).color == "#112233" &&
              std::get<SetColor>(*back).backdrop == "light");
        Lobby l{"r", {std::string("a"), std::nullopt}, false, nlohmann::json::object(), {}, {SeatColor{"#e0e0e0", "dark"}, std::nullopt}};
        const auto lb = encode(l);
        const auto ld = decode(lb.data(), lb.size());
        CHECK(ld && std::holds_alternative<Lobby>(*ld));
        const auto& got = std::get<Lobby>(*ld).colors;
        CHECK(got.size() == 2 && got[0] && got[0]->color == "#e0e0e0" && got[0]->backdrop == "dark" && !got[1]);
        Lobby old{"r", {std::string("a")}, false, nlohmann::json::object(), {}, {}};  // server older than 1.0.9
        const auto ob = encode(old);
        const auto od = decode(ob.data(), ob.size());
        CHECK(od && std::get<Lobby>(*od).colors.empty());
    }
    const auto b = encode(Ping{42});
    const auto m = decode(b.data(), b.size());
    CHECK(m && std::holds_alternative<Ping>(*m) && std::get<Ping>(*m).seq == 42);

    const std::uint8_t garbage[] = {0xc1};
    CHECK(!decode(garbage, 1));

    // Bytes produced by the Python server: {"v":1,"type":"pong","seq":7}
    const std::uint8_t py[] = {0x83, 0xa1, 'v', 0x01, 0xa4, 't','y','p','e', 0xa4, 'p','o','n','g',
                               0xa3, 's','e','q', 0x07};
    const auto p = decode(py, sizeof py);
    CHECK(p && std::holds_alternative<Pong>(*p) && std::get<Pong>(*p).seq == 7);
    // Lobby messages: C++ round trip.
    {
        const auto jb = encode(Join{"salle", "ana", 5, std::string("tok")});
        const auto jm = decode(jb.data(), jb.size());
        CHECK(jm && std::holds_alternative<Join>(*jm));
        const auto& join = std::get<Join>(*jm);
        CHECK(join.room == "salle" && join.name == "ana" && join.players == 5 && join.token == "tok");

        const auto nb = encode(Join{"salle", "ana", 5, std::nullopt});
        CHECK(!std::get<Join>(*decode(nb.data(), nb.size())).token);

        const auto ab = encode(ActionMsg{{{"_", "EndTurn"}, {"player", 1}}});
        const auto am = decode(ab.data(), ab.size());
        CHECK(am && std::get<ActionMsg>(*am).action.at("_") == "EndTurn");

        const auto gb = encode(GetState{});
        const auto gm = decode(gb.data(), gb.size());
        CHECK(gm && std::holds_alternative<GetState>(*gm));
    }

    // Bytes produced by the Python server (see server/src/iraklia/protocol.py).
    {
        // Joined("g", 2, "tok", ("ana", None), True)
        const std::uint8_t joined[] = {
            0x87, 0xa1, 0x76, 0x01, 0xa4, 0x74, 0x79, 0x70, 0x65, 0xa6, 0x6a, 0x6f, 0x69, 0x6e,
            0x65, 0x64, 0xa4, 0x72, 0x6f, 0x6f, 0x6d, 0xa1, 0x67, 0xa4, 0x73, 0x65, 0x61, 0x74,
            0x02, 0xa5, 0x74, 0x6f, 0x6b, 0x65, 0x6e, 0xa3, 0x74, 0x6f, 0x6b, 0xa5, 0x73, 0x65,
            0x61, 0x74, 0x73, 0x92, 0xa3, 0x61, 0x6e, 0x61, 0xc0, 0xa7, 0x73, 0x74, 0x61, 0x72,
            0x74, 0x65, 0x64, 0xc3};
        const auto jm = decode(joined, sizeof joined);
        CHECK(jm && std::holds_alternative<Joined>(*jm));
        const auto& j = std::get<Joined>(*jm);
        CHECK(j.room == "g" && j.seat == 2 && j.token == "tok" && j.started);
        CHECK(j.seats.size() == 2 && j.seats[0] == "ana" && !j.seats[1]);

        // Update(({"_": "TurnEnded", "player": 1},), {"cycle": 1})
        const std::uint8_t update[] = {
            0x84, 0xa1, 0x76, 0x01, 0xa4, 0x74, 0x79, 0x70, 0x65, 0xa6, 0x75, 0x70, 0x64, 0x61,
            0x74, 0x65, 0xa6, 0x65, 0x76, 0x65, 0x6e, 0x74, 0x73, 0x91, 0x82, 0xa1, 0x5f, 0xa9,
            0x54, 0x75, 0x72, 0x6e, 0x45, 0x6e, 0x64, 0x65, 0x64, 0xa6, 0x70, 0x6c, 0x61, 0x79,
            0x65, 0x72, 0x01, 0xa5, 0x73, 0x74, 0x61, 0x74, 0x65, 0x81, 0xa5, 0x63, 0x79, 0x63,
            0x6c, 0x65, 0x01};
        const auto um = decode(update, sizeof update);
        CHECK(um && std::holds_alternative<Update>(*um));
        const auto& u = std::get<Update>(*um);
        CHECK(u.events.size() == 1 && u.events[0].at("_") == "TurnEnded" && u.state.at("cycle") == 1);

        // Undo(all=True): turn undo (docs/annulation.md)
        const std::uint8_t undo[] = {0x83, 0xa1, 0x76, 0x01, 0xa4, 0x74, 0x79, 0x70, 0x65, 0xa4,
                                     0x75, 0x6e, 0x64, 0x6f, 0xa3, 0x61, 0x6c, 0x6c, 0xc3};
        const auto dm = decode(undo, sizeof undo);
        CHECK(dm && std::holds_alternative<Undo>(*dm) && std::get<Undo>(*dm).all);
        // what the client sends reads back as the server expects (keys in another order)
        const auto ours = encode(Undo{true});
        CHECK(nlohmann::json::from_msgpack(ours) == nlohmann::json::from_msgpack(undo, undo + sizeof undo));
    }

    // Undo: `all` optional (false by default), and rejected if not a boolean.
    {
        const auto bare = nlohmann::json::to_msgpack({{"v", 1}, {"type", "undo"}});
        const auto bm = decode(bare.data(), bare.size());
        CHECK(bm && std::holds_alternative<Undo>(*bm) && !std::get<Undo>(*bm).all);
        const auto bad = nlohmann::json::to_msgpack({{"v", 1}, {"type", "undo"}, {"all", 1}});
        CHECK(!decode(bad.data(), bad.size()));
    }

    // A joined without a seat list is rejected without an exception.
    {
        const auto bad = nlohmann::json::to_msgpack(
            {{"v", 1}, {"type", "joined"}, {"room", "g"}, {"seat", 1}, {"token", "t"},
             {"seats", 3}, {"started", false}});
        CHECK(!decode(bad.data(), bad.size()));
    }

    // Every message round-trips, including those only the server sends.
    {
        auto roundtrip = [](const Message& m) {
            const auto b = encode(m);
            const auto d = decode(b.data(), b.size());
            CHECK(d.has_value());
            return *d;
        };
        CHECK(std::get<Pong>(roundtrip(Pong{9})).seq == 9);
        CHECK(std::get<Error>(roundtrip(Error{"boum"})).reason == "boum");
        {   // 1.1.1: code and named args of a refusal (English text)
            const auto err = std::get<Error>(roundtrip(Error{"mise trop faible", "engine.bid_too_small", {{"min", 3}}}));
            CHECK(err.code == "engine.bid_too_small");
            CHECK(err.args.at("min") == 3);
            CHECK(std::get<Error>(roundtrip(Error{"x"})).code.empty());
        }
        CHECK(std::get<GetBoard>(roundtrip(GetBoard{3})).players == 3);
        CHECK(std::get<BoardMsg>(roundtrip(BoardMsg{{{"version", 1}}})).board.at("version") == 1);
        const auto joined = std::get<Joined>(roundtrip(Joined{"r", 4, "t", {std::nullopt, "bob"}, true}));
        CHECK(joined.seat == 4 && joined.started && joined.seats.size() == 2 && !joined.seats[0] &&
              joined.seats[1] == "bob");
        const auto lobby = std::get<Lobby>(roundtrip(Lobby{"r", {"a", std::nullopt, "c"}, false}));
        CHECK(lobby.room == "r" && !lobby.started && lobby.seats.size() == 3 && !lobby.seats[1]);
        CHECK(lobby.rules.is_object() && lobby.rules.empty());  // server older than 1.0.3: no rules
        // Game rules: sent with join, sent back by joined and lobby.
        const auto rjoin = std::get<Join>(roundtrip(Join{"r", "ana", 2, std::nullopt, nlohmann::json{{"bid_cap", 10}}}));
        CHECK(rjoin.rules && rjoin.rules->at("bid_cap") == 10);
        CHECK(!std::get<Join>(roundtrip(Join{"r", "ana", 2, std::nullopt, std::nullopt})).rules);
        Joined with_rules{"r", 1, "t", {"ana"}, false};
        with_rules.rules = {{"version", "1.0.3"}, {"zephyr_jump", true}};
        CHECK(std::get<Joined>(roundtrip(with_rules)).rules.at("zephyr_jump") == true);
        Lobby lobby_rules{"r", {"ana"}, false};
        lobby_rules.rules = {{"bid_cap", 25}};
        CHECK(std::get<Lobby>(roundtrip(lobby_rules)).rules.at("bid_cap") == 25);
        // Who is connected (1.0.5): optional, a list of booleans per seat.
        Lobby presence{"r", {"ana", "bob"}, true};
        presence.online = {true, false};
        CHECK((std::get<Lobby>(roundtrip(presence)).online == std::vector<bool>{true, false}));
        CHECK(std::get<Lobby>(roundtrip(Lobby{"r", {"ana"}, true})).online.empty());
        const auto bad_online = nlohmann::json::to_msgpack(
            {{"v", 1}, {"type", "lobby"}, {"room", "r"}, {"seats", {"a"}}, {"started", true}, {"online", {1}}});
        CHECK(!decode(bad_online.data(), bad_online.size()));
        const auto up = std::get<Update>(roundtrip(Update{{{{"_", "X"}}, {{"_", "Y"}}}, {{"cycle", 2}}}));
        CHECK(up.events.size() == 2 && up.events[1].at("_") == "Y" && up.state.at("cycle") == 2);
        CHECK(std::holds_alternative<GetState>(roundtrip(GetState{})));
        CHECK(!std::get<Undo>(roundtrip(Undo{})).all);
        CHECK(std::get<Undo>(roundtrip(Undo{true})).all);
        // Lobby defaults: 5 seats, no token, empty name accepted.
        const auto minimal = nlohmann::json::to_msgpack({{"v", 1}, {"type", "join"}, {"room", "r"}});
        const auto jm = decode(minimal.data(), minimal.size());
        CHECK(jm && std::get<Join>(*jm).players == 5 && std::get<Join>(*jm).name.empty() && !std::get<Join>(*jm).token);
        const auto err = nlohmann::json::to_msgpack({{"v", 1}, {"type", "error"}});
        CHECK(std::get<Error>(*decode(err.data(), err.size())).reason.empty());
    }

    // Malformed messages: silent rejection (nullopt), never an exception or a crash.
    {
        using nlohmann::json;
        const json bad[] = {
            json::array({1, 2}),                                             // not a map
            {{"v", 2}, {"type", "ping"}, {"seq", 1}},                        // wrong version
            {{"type", "ping"}, {"seq", 1}},                                  // no version
            {{"v", 1}},                                                      // no type
            {{"v", 1}, {"type", "inconnu"}},                                 // unknown type
            {{"v", 1}, {"type", "ping"}},                                    // missing field
            {{"v", 1}, {"type", "ping"}, {"seq", "x"}},                      // wrong field type
            {{"v", 1}, {"type", "pong"}},
            {{"v", 1}, {"type", "get_board"}},
            {{"v", 1}, {"type", "board"}, {"board", 3}},                     // map with no shape
            {{"v", 1}, {"type", "join"}},                                    // missing room
            {{"v", 1}, {"type", "join"}, {"room", "r"}, {"token", 3}},       // non-string token
            {{"v", 1}, {"type", "joined"}, {"room", "r"}},                   // rest missing
            {{"v", 1}, {"type", "joined"}, {"room", "r"}, {"seat", 1}, {"token", "t"},
             {"seats", {1}}, {"started", true}},                              // non-string seat
            {{"v", 1}, {"type", "lobby"}, {"room", "r"}, {"seats", 3}, {"started", true}},
            {{"v", 1}, {"type", "action"}, {"action", 3}},
            {{"v", 1}, {"type", "update"}, {"events", 3}, {"state", json::object()}},
            {{"v", 1}, {"type", "update"}, {"events", json::array()}, {"state", 3}},
        };
        for (const auto& j : bad) {
            const auto bytes = json::to_msgpack(j);
            CHECK(!decode(bytes.data(), bytes.size()));
        }
        CHECK(!decode(nullptr, 0));  // empty message
        const std::uint8_t truncated[] = {0x83, 0xa1, 'v'};
        CHECK(!decode(truncated, sizeof truncated));
    }
    std::puts("ok");
}
