// Pieces of the C++ server that tests/compare.py does not reach on its own (it plays whole games against the
// Python server): text, MessagePack checks, WebSocket frames.
#include <cstdio>
#include <cstdlib>
#include <string>

#include "protocol.hpp"
#include "text.hpp"
#include "websocket.hpp"

using namespace iraklia::server;

#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::exit(1); } } while (0)

static std::string refusal(std::string_view raw) {
    try { decode(raw); } catch (const ProtocolError& e) { return e.code; }
    return "";
}
static std::string masked(unsigned first, std::string data) {
    std::string out{static_cast<char>(first), static_cast<char>(0x80 | data.size()), 1, 2, 3, 4};
    for (std::size_t i = 0; i < data.size(); ++i) out += static_cast<char>(data[i] ^ (1 + i % 4));
    return out;
}

int main() {
    // text
    CHECK(valid_utf8("été 🏛") && !valid_utf8("\xC0\x80") && !valid_utf8("\xED\xA0\x80") && !valid_utf8("\xE9t") && !valid_utf8("\xF5\x80\x80\x80"));
    CHECK(length("été") == 3);
    CHECK(strip("\xC2\xA0 été x\t") == "été x" && strip("  ").empty());
    CHECK(repr({{"a", {1, 1.5, true, nullptr, "l'été"}}}) == "{'a': [1, 1.5, True, None, \"l'été\"]}");
    CHECK(shorten("éé", 3) == "é…");

    // MessagePack
    CHECK(refusal("\xC1") == "protocol.invalid_msgpack");
    CHECK(refusal("") == "protocol.invalid_msgpack");
    CHECK(refusal("\x01\x01") == "protocol.invalid_msgpack");          // something after the value
    CHECK(refusal("\xDF\xFF\xFF\xFF\xFF") == "protocol.invalid_msgpack");  // announces 4 billion fields
    CHECK(refusal("\xA1\xFF") == "protocol.invalid_msgpack");          // text that is not UTF-8
    CHECK(refusal(std::string(900000, '\x91')) == "protocol.invalid_msgpack");  // 900,000 nested lists
    CHECK(refusal("\x01") == "protocol.not_a_map");
    CHECK(refusal("\x80") == "protocol.unsupported_version");
    CHECK(std::holds_alternative<Ping>(decode(encode({{"type", "ping"}, {"seq", 3}}))));
    CHECK(refusal(encode({{"type", "ping"}, {"seq", true}})) == "protocol.expected_int");
    CHECK(refusal(encode({{"type", "x"}})) == "protocol.unknown_type");
    CHECK(std::holds_alternative<Unexpected>(decode(encode({{"type", "lobby"}}))));

    // WebSocket: the example of RFC 6455
    const std::string request =
        "GET /x HTTP/1.1\r\nHost: h\r\nupgrade: WebSocket\r\nConnection: keep-alive, Upgrade\r\n"
        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n";
    CHECK(!ws::handshake(request.substr(0, 50)));
    const auto h = ws::handshake(request + "after");
    CHECK(h && h->accepted && h->used == request.size() && h->answer.find("s3pPLMBiTxaQ9kYGzzhZRbK+xOo=") != std::string::npos);
    CHECK(!ws::handshake("GET / HTTP/1.1\r\nHost: h\r\n\r\n")->accepted);
    CHECK(!ws::handshake("POST / HTTP/1.1\r\n\r\n")->accepted);
    CHECK(!ws::handshake(std::string(20000, 'a'))->accepted);

    using E = ws::Reader::Event;
    ws::Reader r;
    const auto bytes = masked(0x02, "ab") + masked(0x89, "p") + masked(0x80, "cd") + masked(0x88, "\x03\xE8");
    for (std::size_t i = 0; i + 1 < bytes.size(); ++i) {  // one byte at a time, except the last
        r.feed(bytes.substr(i, 1));
        const auto e = r.next();
        if (e.kind == E::ping) CHECK(e.data == "p");
        else if (e.kind == E::binary) CHECK(e.data == "abcd");
        else CHECK(e.kind == E::none);
    }
    r.feed(bytes.substr(bytes.size() - 1));
    CHECK(r.next().code == 1000);
    const auto error = [](const std::string& b) { ws::Reader x; x.feed(b); const auto e = x.next(); return e.kind == E::error ? e.code : 0; };
    CHECK(error(std::string("\x82\x01z", 3)) == 1002);          // not masked
    CHECK(error(masked(0x80, "x")) == 1002);                    // continues nothing
    CHECK(error(masked(0xC2, "x")) == 1002);                    // extension
    CHECK(error(masked(0x09, "x")) == 1002);                    // ping in pieces
    CHECK(error(std::string("\x82\xFF\0\0\0\0\0\x20\0\0", 10)) == 1009);  // too large
    CHECK(ws::frame(ws::Op::binary, std::string(300, 'x')).substr(0, 4) == std::string("\x82\x7E\x01\x2C", 4));
    std::puts("ok");
}
