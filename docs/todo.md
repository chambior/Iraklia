# To do

The project's work list (highest priority first in each section).

## Games and server

- [ ] **Saving and resuming games**: be able to stop the server, fix bugs and
      resume the game in progress (tests with real players).
  - The log `logs/games/*.jsonl` (see `game-logs.md`) already contains the seed and the actions:
    a game can be replayed... **as long as the engine has not changed**. A rule fix
    makes the replay inconsistent, so the log alone is not enough.
  - A **state snapshot** is needed (full `GameState` via `serial.to_data` / `from_data`, plus
    the random generator's state and the seat tokens), written after each accepted action,
    with a format version number.
  - On startup, the server reloads the saved lobbies; players reconnect with
    their seat token (already planned). Plan a snapshot migration when `GameState` changes.
  - Tests: saving then reloading gives the same state; resuming a bot game halfway through.
- [ ] Authentication (Ed25519) and TLS via a reverse proxy before any opening to the Internet;
      rate limits. Deployment on `gungnir` (not done).
- [ ] Tell players that their moves are recorded (game log).
- [ ] Indicate human/bot on connection rather than the `robot…` name convention.
- [ ] Bots: start from real players' logs to do better than random.

## Rules and content

- [ ] **Game configuration** (lobby): expansions (Hades, Titans, Monuments) and optional rules.
      Default: rules from the French rulebook. Options considered, none done: configurable exact
      number of Priests in the reserve (16 in the base game, 18 in the English edition), maximum bid of 10 with 2 players (house rule).
- [x] Maps and rules for 2, 3 and 4 players (original creations, `tools/make_maps.py`).
- [ ] 2/3/4-player boards faithful to the rulebook (pp. 7-8), if wanted.
- [ ] Open rule questions: Polyphemus "docking", Kraken against its own fleets,
      Medusa and the defender's retreat, last island with a Metropolis, Apollo with 2 players.
- [ ] Expansions (`extensions.md`): Hades, Titans, Monuments (rules not read).
      Hades (module 2): undead (gray troops/fleets); their color will be a light gray on a black
      backdrop, since black is no longer taken by a player (player 1 is purple).
- [ ] A full game played by hand by humans to validate the rules.

## Client

- [ ] **ImGui focus without polling every frame** (user's request, 14/12/2026): since
      1.0.5, `main.cpp` compares `window.hasFocus()` with ImGui-SFML's state **every frame** to
      fix a window that stopped responding until an Alt+Tab (lost focus event). It costs
      almost nothing, but it is permanent polling, to be replaced by a solution that only works
      when needed. Leads: only resync when an input (click, key, mouse move)
      arrives while ImGui thinks the window has no focus; or listen to `WM_ACTIVATE` / `WM_ACTIVATEAPP`
      on Windows; first find out **why** the event is lost (window created in the background?).

User's decisions for 1.0.5 (13/12/2026), to code **after turn undo**
(done: `docs/annulation.md`).

- [x] **"Your turn" notification**: taskbar icon flashing on Windows;
      tab title `À toi` in the web client; screen dimming for 1 to 2 s, as a
      gradient. What stays lit: the tile of the god being played (action turn); the whole track (bidding,
      with no bid in progress); the contested god if one has just been outbid, the rest of the track
      less dimmed than the board.
- [x] **"Dislodged by X at N" toast**: until now the toast only said `Mise dépassée : misez sur
      un autre dieu`, without who or how much. Done: `Mise dépassée : X vous déloge de <dieu> avec N PO`.
- [x] **`Historique` (history) button**: a real, clearly visible button, in the style of the victory panel
      (not an icon); shortcut **H**; announcements **grouped by round**, the last round open
      by default; **no** unread badge.
- [x] **Persistent toasts, Civilization 5 style**: they stay until **right click** (no more
      disappearing after a few seconds); hovering shows on the board what they concern
      (already the case); **no left click**. On by default, on/off setting in the
      history menu.
- [x] **Visible disconnection** (1.0.5 addition, wait for the go-ahead):
      - for the disconnected player: a disconnection logo on screen during automatic reconnection,
        with no button;
      - for the others: the same logo, small, everywhere their color appears.
      - Cause found: after an automatic reconnection, the client did not send its token again (the server
        no longer knew which seat to attach it to); the browser client did not reconnect at all.
        Fixed (1.0.5).
- [x] **1.0.6 — "Your turn" sound**: a discreet signal at the start of the turn, a second more insistent one
      after 20 s of inactivity, never more than two (done with the sound engine, `docs/sons.md`).
- [x] **1.0.6 — Sound engine** on placeholder files: categories and volumes (F1 menu), event
      sounds, coin bursts, end-of-bidding coin animation (`docs/sons.md`).
- [x] **1.0.6 — Real sounds** integrated (`client/assets/sounds`, `sounds.json`, `CREDITS.md`). All sounds
      are decided. OGG is played in the browser too.
- [x] **1.0.6 — Sounds in the browser**: audio part of the SFML port in `client/web` (branch
      `web-audio`). Still to check: preloading of `client/assets/sounds` in the web build.
- [x] **1.0.6 — Quotes** when buying a priest or a philosopher: text only in a toast, with its
      source (`client/assets/quotes.json`: 24 excerpts from Homer and Hesiod, 20 philosophers' quotes,
      public-domain translations copied from Wikisource and rechecked word for word). Checkbox in F1 › `Affichage`.
- [ ] **1.0.7 — Quotes read aloud** (opinion of the sounds session: a recording by the author
      rather than synthesis; only for one's own purchases, never two at once; separate checkbox).
      Code ready: `voice` field of a quote (`quotes.json`), file in `client/assets/sounds/citations/`,
      played when its toast appears (`Audio::narrate`), `Voix` category in the `Son` menu. Remaining: the recordings,
      in a synthetic voice (decision of 15/12), made by the sounds session: `sounds/citations/priest_01.ogg`…
      `philosopher_20.ogg` in `quotes.json` order, mono OGG ~64 kb/s, model license in CREDITS.md.
- [x] **Icon** for the executable, the window and the web tab: in progress in the illustrations
      session.

- [ ] **Metropolis window, to redo** (4th building, Cyclops, conquest): first choose
      one's **four buildings** (one per type) **by clicking them on the board**, then
      select **the island** of the Metropolis at the end. Today: radio buttons in a window
      (island first, then duplicate buildings).
- [x] **1.0.3 — Merge the Zephyr branch** (`sylph-new-rules`, 8a0e566): merged into `dev`.
      Remaining: a hand test in a real game.
- [x] **1.0.3 — Variants and bid cap**: no cap by default (official rule);
      lobby variants (`docs/rules.md` §8): cap 20 / 25 / 10, 1.0.0 material, Zephyr in a
      single move, Chimera without reshuffle, without pick-up, Polyphemus's shore crossable.
      Remaining: a hand test in a real game (track beyond 20, Zephyr in one move).
- [x] **1.0.3 — Animated toasts** (`client/src/toasts.hpp`): announcements (Griffin theft, creature
      summoned by an opponent, attack suffered), "your move" (offering, turn, battle to decide),
      server refusals and connection status slide in from the right, stack up and fade out
      on their own (hover: paused; click: close). They replace the `Annonce` window, the
      `Action refusée` window and the closable `À vous de parier / de jouer` banners.
- [ ] **Client freeze**: a right click made during an Alt+Tab freezes the client until the next
      Alt+Tab; on launch, the `Connecter` button sometimes does not respond (window focus?).
- [ ] **Authoritative pathfinding on the server**: today the client recomputes paths with
      a mirror (BFS, tested against the server) and sends the steps; the server rechecks. For
      long journeys (Zephyr: 10 hexes in total) and to have a single implementation, add
      a `PathQuery` message (start, number of steps) -> reachable hexes + paths, and remove
      `client/src/pathfinding.hpp`. (The server's A* was removed: the board is small, a full traversal is enough.)

- [ ] **Creature track** drawn (3 cards 4/3/2 gold, names and effects in French) and
      **browsing the discard pile** (click on the pile).
- [ ] Hex-by-hex movement: done for fleets (right click > `Avancer case par case…`,
      drop / pick up buttons, confirm). Merging already works: a fleet
      that stops on a friendly hex merges into it (server: `test_move_part_of_the_fleets_and_merge_with_friends`).
      Remaining: validate by hand with real clicks.
- [ ] Right-click menu: extend to the other actions (priests, philosophers, creatures, Metropolis,
      retreat, choice of Apollo's island...). Done: move, recruit, build.

- [ ] Offerings track: done. Remaining: order of actions on the track, creature track
      (free space under the gods), removal of the old bid buttons from the left panel.
- [x] Purchase interface for the 17 creatures (right click on the card > `Appeler`). Limitation: a Metropolis
      created by a Cyclops (4 types together) still goes through JSON input; normal
      construction places it automatically (the case of duplicate buildings goes through JSON).
- [ ] Readable log (events as sentences instead of JSON).
- [ ] Original illustrations (gods, creatures, buildings) to create with friends; plan a
      project asset folder with a fallback to the current shapes.
- [ ] Free font shipped with the client (today Windows's `segoeui.ttf`).
- [ ] Visual feedback: battle dice, animations, sounds.
- [ ] Deduplicate the interfaces (ImGui panel, track, log) once the UI is stable.
- [ ] Validate by hand the guided movement of fleets and armies.

## Client in the browser (`client/web/`)

- [ ] ImGui cursors (hand, text) ignored: always the arrow.
- [ ] No touch input (tablet): only mouse and keyboard.
- [ ] Shift+Insert pastes the old clipboard (only Ctrl+V triggers the `paste` event).
- [ ] `--ui-shot` captures nothing in the browser (`Texture::update(Window)` not implemented):
      to do so that ImGui screens can also be compared with native in `check.sh`.
- [ ] `check.sh` in GitHub CI (Xvfb, emsdk, Playwright).
- [ ] Server: a lobby where a connection stays open is never forgotten by the purge; 200
      idle connections, each in its own lobby, prevent opening new ones as long as they
      stay open (per-address connection limit, connection idle timeout).
- [ ] Server: a move is written to the log right after it is played; after a crash
      between the two, the game resumes without that move.

## Illustrations

- The 22 images provided in `ressources/` (gods, creatures, Hades) are downscaled by
  `py tools/prepare_art.py` into `client/assets/art/<id>.png`. The client shows them on the track
  (god portraits, creature cards) and falls back to simple shapes if they are missing.
- Each image's framing is in `tools/art_crops.json` (`x`, `y` = center as a fraction of the image, `zoom` ≥ 1); `prepare_art.py` also produces the contact sheet `client/assets/art/_contact.png`.
- Both folders are ignored by git: until the origin and license of the images are
  established, they are not published. Zeus has no image (colored disc as fallback).
- To do: use the cards in the creature windows (guide, discard pile, hover), and Hades with the expansion.
