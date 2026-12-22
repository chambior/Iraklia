# Iraklia

Online board game inspired by the rules of *Cyclades* (Aegean Sea, gods, fleets, armies).
The rules are reimplemented from scratch; **the assets are original**. This project is not
affiliated with any publisher.

- `core/` + `bindings/`: rules core in C++23 (state, actions, `apply`, legal moves), and its Python module
- `bots/`: C++ bots and the arena that runs them (`iraklia-arena`)
- `server/`: authoritative server (networking, lobbies), in Python (`src/`) and in C++ (`native/`, the one in the
  releases); both play games with the core
- `client/`: C++20 client (SFML for the board, Dear ImGui for the UI); the **same client** also
  compiles for the browser (WebAssembly, `client/web/`)
- `docs/`: protocol, rules, architecture decision records (ADR)

## Play, build

- **Play**: download the client from the [releases](https://github.com/chambior/Iraklia/releases): installer or zip
  for Windows, archive for Linux. It then updates itself in one click ([`docs/updates.md`](docs/updates.md)).
- **Host a server**: `Iraklia-server-…` in the same releases, one program for Windows or Linux ([`docs/server.md`](docs/server.md)).
- **Build** the client (Windows, Linux, browser), the core or the server, and **publish a version**:
  [`BUILDING.md`](BUILDING.md). In short, for the Windows client (Visual Studio 2022, CMake ≥ 3.24):

      cmake -S client -B build
      cmake --build build --config Release
      build\bin\Release\iraklia-client.exe

## Trying the prototype

Once the server is installed and the client built (see above):

    py tools/dev_game.py

This Python script (standard library only) starts the server, 4 bots and the client. In the
client: keep the server and the lobby (`salle`), enter a name, click **Rejoindre** (Join): you are the 5th player and the game starts.
The bots play random legal moves with a 0.6 s pause (`--delay`). Closing the client
stops everything. The bots can also be started by hand:
`python -m iraklia.bot --url ws://host:39039 --room salle --count 4`.

Playing: click a hex or an island to select it; the buttons of the `Actions` window
depend on your god. To move, click the start then the destination. Creature purchases
go through the `Action JSON` area for now (see `docs/protocol.md`).

## Status

- M0: skeleton, WebSocket + MessagePack protocol, CI.
- M1: hex board, 5-player map (3 and 4: to redo), fleet pathfinding (A*) and
  army reachability, map display in the client. See `docs/board.md`.

- M2 (in progress): pure, tested game engine: round, creature track, god order, income,
  offerings, Apollo, victory, recruiting, building, Metropolises, movement,
  battles, all 17 creatures (`docs/rules.md`, `docs/adr/0002-moteur-de-jeu.md`).
- M3: networking (lobbies, actions, per-player filtered state, `docs/protocol.md`), client UI,
  test bots: **playable 5-player prototype**. Coming next: authentication, 3/4/2-player maps,
  creature UI, expansions.

## Code review (2026-12-10)

Review of the last 5 commits (client-side board rendering): no serious bug, no breach of the
project's rules (no asset committed, map format and protocol unchanged). Points to
address, most useful first:

- `client/src/main.cpp`, `screenshot()`: `view.troops[arm.island] = {arm.player, 1}` overwrites the
  value; two armies of the same player on one island would show 1 (increment, as for
  fleets). No effect on the current maps.
- `client/src/main.cpp:44-45`: the art folder is looked up relative to the current directory;
  outside the repository root, the screenshot applies no textures, without any error.
- `client/src/track_view.cpp`: the Philosopher colour `{170,120,220}` is close to player 1's purple
  `{138,64,200}` (icons easy to confuse in the reserve); without `icon_priest.png` /
  `icon_philosopher.png`, the bust is an empty medallion.
- `client/src/board_view.cpp`: the border is drawn before the hexes, a neighbouring sea hex outline
  could cover it (to check visually).
- `tools/prepare_art.py`: `x0` can be negative if the source image is very narrow.
- Missing tests: `player_color`, `emblem_back` (5 distinct colours, readable background) and the
  offline screenshot.

## Credits

- **Art** (`client/assets/art/`): generated locally with Animagine XL 4.0, Illustrious XL v2.0 and Z-Image
  Turbo; cut-outs with SAM 2.1 and ViTMatte. Provenance of each series, licences and rights: `client/assets/art/README.md`.
- **Sounds and voices**: `client/assets/sounds/CREDITS.md` (the quote voices, XTTS-v2, are under the Coqui CPML licence,
  non-commercial).
- **Priest and Philosopher quotes** (`client/assets/quotes.json`): public-domain translations, French from
  fr.wikisource.org, English from Project Gutenberg and en.wikisource.org; source and link per quote in the file.

## Principles

1. The game logic (the C++ core, `core/`) is pure — `apply(state, action)` — with no I/O, and tested.
2. The server is authoritative; the client displays the state and sends intents.
3. The protocol is documented in `docs/protocol.md` and versioned.

## Windows / PowerShell

`python` may point to the Microsoft Store alias. Use `py`, or the venv directly:
`server\.venv\Scripts\python -m iraklia.server`.
