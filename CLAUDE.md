# Iraklia — notes for the agent

- Server: it plays its games with the C++ core, so build the Python module first (see the next line), then `cd server && .venv\Scripts\activate && pytest && mypy && ruff check .`
- C++ core (`core/`): `cmake -S core -B build-core -G "Visual Studio 17 2022" && cmake --build build-core --config Release && ctest --test-dir build-core -C Release`. Python module: add `-DIRAKLIA_BUILD_PYTHON=ON -DPython_EXECUTABLE=<venv python>` and build the `iraklia_core` target. See `docs/adr/0003-coeur-cpp.md`.
- The rules live in `core/` (C++23); the servers only handle the network and the lobbies. The Python engine was removed (milestone 5d): the traces in `core/tests/data/*.json` are frozen (generated at commit `ae3108e`, see `docs/adr/0003-coeur-cpp.md`). Any rule that is changed or added goes in `core/`, with a Catch2 test; the traces are not regenerated.
- Server in C++ (`server/native/`, the one in the releases, `docs/server.md`): `cmake -S server/native -B build-server && cmake --build build-server --config Release && ctest --test-dir build-server -C Release`. A change to one server is made in the other, then `python server/native/tests/compare.py <exe>` (server venv).
- Client: `cmake -S client -B build -G "Visual Studio 17 2022" && cmake --build build --config Release && ctest --test-dir build -C Release`
- Offline board screenshot: `build\bin\Release\iraklia-client.exe --board server/src/iraklia/maps/5p.json --screenshot out.png`
- Screenshot of a game "with a bit of everything": `py tools/demo_state.py server/src/iraklia/maps/5p.json demo.json` then `build\bin\Release\iraklia-client.exe --board server/src/iraklia/maps/5p.json --state demo.json --screenshot out.png` (redo it after every visual change to the board).
- The C++ tests read the server's maps (`server/src/iraklia/maps/*.json`): any change to the format is made on both sides + `docs/board.md`.
- Game logic stays pure (no I/O); every new protocol message is added on both sides + `docs/protocol.md` + a test.
- Never commit copyrighted assets (see `docs/adr/0001-architecture.md`).
- Release notes: each version adds its section at the top of `CHANGELOG.md`, in the PR that merges it into `main`.
- Releases: a `vX.Y.Z` tag pushed on `main` triggers `.github/workflows/release.yml`, which builds, tests, packages the zips (`tools/package.ps1`) and publishes the release with the `## X.Y.Z` section of the CHANGELOG as notes (see `BUILDING.md`). The CI (`ci.yml`) is a safety net: tests run locally first.
- Updates (`client/updater/`, `docs/updates.md`): the elevated updater trusts nothing it is given; a file added to the packages goes through `tools/make_manifest.py`; never publish a build made with `IRAKLIA_UPDATE_TEST`.
- No Claude attribution in commits (commits in the user's name only).
- Engine: `core/src/engine.cpp` (`apply`), rules in `docs/rules.md`; every added rule is described there and tested. Copyrighted references go in `docs/private/` (ignored by git).
