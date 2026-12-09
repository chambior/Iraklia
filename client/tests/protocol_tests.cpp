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
    std::puts("ok");
}
