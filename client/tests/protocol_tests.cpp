#include "protocol.hpp"

#include <cstdio>
#include <cstdlib>

using namespace iraklia::protocol;

#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

int main() {
    const auto b = encode(Ping{42});
    const auto m = decode(b.data(), b.size());
    CHECK(m && std::holds_alternative<Ping>(*m) && std::get<Ping>(*m).seq == 42);

    const std::uint8_t garbage[] = {0xc1};
    CHECK(!decode(garbage, 1));

    // Octets produits par le serveur Python : {"v":1,"type":"pong","seq":7}
    const std::uint8_t py[] = {0x83, 0xa1, 'v', 0x01, 0xa4, 't','y','p','e', 0xa4, 'p','o','n','g',
                               0xa3, 's','e','q', 0x07};
    const auto p = decode(py, sizeof py);
    CHECK(p && std::holds_alternative<Pong>(*p) && std::get<Pong>(*p).seq == 7);
    // Messages de salon : aller-retour C++.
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

    // Octets produits par le serveur Python (voir server/src/iraklia/protocol.py).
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
    }

    // Un joined sans liste de places est rejeté sans exception.
    {
        const auto bad = nlohmann::json::to_msgpack(
            {{"v", 1}, {"type", "joined"}, {"room", "g"}, {"seat", 1}, {"token", "t"},
             {"seats", 3}, {"started", false}});
        CHECK(!decode(bad.data(), bad.size()));
    }
    std::puts("ok");
}
