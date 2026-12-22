# Hosting a server

A release holds the server for Windows and for Linux: `Iraklia-server-<version>-windows-x64.zip` and
`-linux-x64.tar.gz`. One program of a few MB, maps included, nothing to install (Linux: any 64-bit distribution since
glibc 2.28, i.e. Debian 10, Ubuntu 20.04). Starting it, options and addresses to give to the players:
its [`README.txt`](../server/native/README-release.txt).

## Two servers, one protocol

| | C++ (`server/native/`) | Python (`server/src/iraklia/`) |
|---|---|---|
| Use | releases | reference, tests, bots, `tools/dev_game.py`; to go back if the C++ one has a problem |
| Needs | nothing | Python 3.11 and the core's module |
| Rules | `core/` | `core/`, through `bindings/` |
| Options | the same, plus `--no-update` and `--version` | |

Same protocol (`docs/protocol.md`), same game logs (`docs/game-logs.md`): each one resumes the games of the other. To
change server, stop one and start the other on the same `--game-logs` folder. **Any change to one is made in the
other**; `server/native/tests/compare.py` plays the same games on both and compares every answer and every log line.

Differences, all on purpose: the C++ server never writes a seat token in its output, refuses messages nested more
than 64 levels deep, goes on if a log cannot be written (with an error in its output), drops a client that leaves 32 MB
unread, and has no WebSocket compression.

## Code

`net` (sockets, one thread) → `websocket` (RFC 6455, no I/O) → `hub` (connections and lobbies) → `lobby` (seats, games,
undo) → `core/`. Next to them: `protocol`, `gamelog`, `update`. TLS is left to a reverse proxy.

    cmake -S server/native -B build-server
    cmake --build build-server --config Release
    ctest --test-dir build-server -C Release
    python server/native/tests/compare.py build-server/bin/Release/iraklia-server.exe    (in the server's Python environment)

Package: `python tools/package_server.py 1.2.3 build-server`, on a build configured with `-DIRAKLIA_VERSION=1.2.3`.

## Updates

Only when the server starts, never while it runs: it asks GitHub for the latest release, downloads and checks its
package, replaces its files all or nothing (the same code as the game: [`updates.md`](updates.md)) and starts the new
version with the same options. No network, a damaged file or a folder it cannot write in: it says so and starts as it
is. `--no-update` turns this off; a development build never updates itself.

**Games in progress**: they resume only if the new version replays them identically. After a change to the rules, they
do not (warning `journal non repris`): with games to keep, use `--no-update` until they are over.

On Windows the old program stays alive, waiting for the new one, until the server stops (so that a console or a service
keeps following it); its file is removed at the next start. On Linux the process becomes the new version (same PID).
