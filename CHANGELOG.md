# Release notes

One section per version, most recent at the top. Each version that goes to `main` adds its own
in the same PR (what changes for players first, then for whoever runs a server, then
the tools).

## 1.2.0 — not released yet

### Players
- **One-click updates**: when a new version is out, the home screen says so, with an `Update` button. The game
  downloads it, closes, and starts again up to date. Never during a game. In Program Files, Windows asks for its
  permission once. If anything goes wrong, the game stays as it was (`docs/updates.md`).
- **Windows installer**, in French or English: Program Files or any other folder, shortcuts, and an uninstaller that
  can also delete the settings. The zip is still there.
- **Settings, nickname, saved seat and logs** move out of the game folder: `%APPDATA%\Iraklia` and
  `%LOCALAPPDATA%\Iraklia` on Windows, `~/.config/iraklia` and `~/.local/state/iraklia` on Linux. The old ones are not
  moved: type your nickname again, and finish your games before changing version.
- The Windows home screen shows the whole version number ("Version 1" in 1.1.1 and 1.1.2).
- The game starts from any folder (shortcut, terminal).

### Server
- **Server without Python**, for Windows and Linux, in the releases: one program, maps included, with its instructions
  (`docs/server.md`). It is the server rewritten in C++ (`server/native/`): same protocol, same game logs, and each
  server resumes the games of the other. The Python server stays.
- It updates itself when it starts, never while it runs; `--no-update` turns this off.
- Seat tokens no longer appear in its output.

### Tools
- Releases contain the Windows installer and zip, the Linux archive and the two servers; the browser client is no longer published
  there (build it with `client/web/README.md`), but the CI still checks it.
- `client/updater/`: update library and `iraklia-update`; `tools/make_manifest.py`, `tools/installer.iss`,
  `tools/check_installer.ps1`, `tools/update_test_server.py`. The CI plays real updates and failures on Windows and
  Linux, and installs and uninstalls the game.
- `iraklia-client --version`.

## 1.1.2 — 22/12/2026

### Players
- **Linux client in the releases**: each version now also comes with `Iraklia-X.Y.Z-linux-x64.tar.gz`
  (x86-64, glibc 2.38 or newer: Ubuntu 24.04, Debian 13, Fedora 39 or newer). Unpack it and run `./iraklia`.
  It only needs the usual desktop libraries (X11, OpenGL, udev); sound and fonts are built in.
- **Islands of the previous game**: going from a 2-player game to a 3-player one (or back) without restarting the
  client kept the island images and colored outlines of the first map, so the pawns seemed to stand on other
  players' islands. The islands now always match the game's map.
- **Waiting screen**: after a long time in a background tab, the illustrations no longer rush by, one per frame.

### Tools
- `.github/workflows/release.yml`: a `linux` job builds the client on Ubuntu 24.04 with SFML's bundled audio and
  font libraries and the static C++ runtime, runs the client tests, packages it (`tools/package-linux.sh`,
  `client/README-release-linux.txt`) and checks the unpacked archive with an offline board screenshot.

## 1.1.1 — 19/12/2026

### Players
- **Downloads on GitHub**: each version is published in the
  [releases](https://github.com/chambior/Iraklia/releases), with the Windows client and the browser client.
- The Windows client needs no DLL next to it any more (the Visual C++ runtime is linked statically).
- The home screen shows the version number instead of "Version de développement".
- **The game is available in English.** By default it follows the language of the system (French on a French
  system, English otherwise); `Settings` › `Display` › `Langue / Language` switches between French and English at
  once. The browser client follows the browser's language.
- Priest and Philosopher quotes in English come from public-domain translations (Butler, Evelyn-White, Yonge,
  Hicks, Jowett, Chase, Burnet), with sources in `client/assets/sounds/CREDITS.md`; they have no voice, the
  recordings being in French.

### Server
- `error` messages carry a `code` and its `args` next to the French `reason`, and `CreatureEffect` events carry
  `args` next to `detail`, so the client can show them in its own language (`docs/protocol.md`, "Error codes").
  Both are additions: a 1.1.0 client still works with a 1.1.1 server, in French.

### Repository in English
- **The repository is now in English**: code comments, test names, docs (`docs/`, ADRs, rules), READMEs, `CLAUDE.md` and the release notes in this file, older versions included.

### Tools
- **Releases from tags** (`.github/workflows/release.yml`): pushing `vX.Y.Z` builds the Windows and browser
  clients with that version, runs the client tests, packages both zips (`tools/package.ps1`) and publishes the
  release with this file's `## X.Y.Z` section as notes. A manual run publishes an existing tag.
- **Faster, targeted CI** (`.github/workflows/ci.yml`): pushes to `dev`/`main` and PRs to `main` only; only the
  jobs affected by a change run; compilation cache (sccache) and Ninja; a new push cancels the previous run;
  the browser build (Emscripten) is now checked too.
- **`BUILDING.md`**: prerequisites and commands for the client (Windows, Linux, browser), the core, the
  server, and the release process.

## 1.1.0 — 18/12/2026

### Illustrations
- **The illustrations enter the repository** (`client/assets/art/`): god portraits, creature cards, busts,
  icons, buildings, islands, textures, cities and the waiting-screen images. Before, they came from a private repository.
  Rights review (model of each series, licenses read in full, verdicts): `client/assets/art/README.md`;
  credits in the `README.md`.
- Cutouts retouched by the author: Apollo, Ares, Chimera, Chiron, Giant, Harpy, Minotaur, Poseidon, Satyr,
  Sphinx, Sylph.

## 1.0.9 — 18/12/2026

### Rules
- **Each player's color**: a click on one's badge in the turn order
  opens the choice of color and piece backdrop (dark or light). All players see it; a color
  too close to another player's is refused.
- **Priests and Philosophers unlimited** by default. The limit of the author's edition (18 and 17) stays a
  lobby variant (`Matériel limité`, "limited material").
- **Random starts**: at the start of the game, each seat gets one of the map's starts at random
  (islands, army, fleets). The first to arrive in the lobby no longer always gets the same one.

### Interface
- Toasts: colored border and remaining-time bar in thin lines, which no longer stick out of the rounded corners.
- **Nicknames**: everywhere the client wrote "player N" or their color (log, toasts, battle, panels,
  creature thefts), it writes the nickname.
- **Hovering a hex**: the island's number of cornucopias (map and Apollo), and for a sea hex, whether it
  carries a cornucopia.
- **Build**: the building goes on the clicked hex of the island if it is free, otherwise on the nearest free
  hex.
- God hints: the coins no longer flash when a bot chains recruitments and end of turn.
- **Gold counter during an animation** (Kraken, Pegasus, battle): it follows the price in step with the clinks and
  no longer jumps back to the old amount before dropping again at the end of the animation.
- God hints: coins, buildings, helmets and ships smoothed like on the board.
- **Gods changing places** (new round, not when resizing the window): each row glides to its new place in 0.8 s,
  speeding up then slowing down, on a slight arc (to the left if it moves up, to the right if it moves down).
- **Gods with 3 players**: on even rounds, the two grayed-out gods (those of the previous round) carry the
  reshuffle arrows and `Remélange au prochain cycle` ("reshuffle next round"): all four will be drawn at random in the next round.
- **Player thinking** (turn order): a green 3/4-circle arc, faded at both ends, spins (one turn in 2.5 s) around
  their badge, instead of the fixed ring.
- Island figurines on the board: black backdrop behind the illustration (the island no longer shows through).
- Pegasus: the troop stays on its starting hex until its flight begins (it used to disappear during the card).
- **Metropolis**: a city drawn over its two hexes, a bit smaller than them (three images, one per
  orientation of the pair, illustrations session). When you can build, hovering one of your islands without a Metropolis outlines in dots the
  two hexes of the future city. As an option (`Réglages` › `Affichage`, off by default), the `Construire` (build) menu
  warns if the hex will be covered and offers a hex outside the future city.
- **Server address**: the host alone (`127.0.0.1:8765`, `iraklia.tchkll.fr/ws`), without a protocol. The client
  tries an encrypted connection (`wss://`); with a port, also in clear text (`ws://`, first on a local
  address), never for a public server without a port (the seat token is not sent in clear text); if none answers, a single error
  message, with no new attempt until the player tries again.

### Protocol and server
- Rules at version 1.0.9 (`shuffle_starts`, unlimited material). A game started in 1.0.8 resumes with its
  rules.
- New `set_color` message (client → server) and `colors` field of `lobby` (`docs/protocol.md`).

## 1.0.8 — 18/12/2026

### Interface
- **Battles on the board**: no more `Combat` window. Above the battle site, each side has its
  emblem and its strength; at each assault, on each die (white face, border in the player's color), the
  six faces scroll like a reel at constant speed during the dice sound, then stop on the
  value rolled, with the total. The scene first fades in (300 ms, blank dice), then the dice
  roll. All players see the scene, not only the two sides. The army that loses a unit shakes ("−1" in red), the one with
  no one left fades out. To decide, `Fuir` (flee) and `Combattre` (fight) appear under your army; `Fuir`
  leaves only the board to click the destination (`Annuler` to go back).
- During a battle, the whole board dims except its site.
- On the battle hex, an emblem split diagonally in the colors of both sides (attacker top
  left), without strength, replaces the defender's.
- **God hints** (under the track): recruits already bought this turn fade to gray; at each
  recruitment, the coins of the price leave the hint one by one, in step with their clink (the gold counter
  follows). At the end of the turn, they come back one by one, fading in and growing.
- Poseidon: the `Déplacement avancé…` (advanced move) is also offered for a single ship (hex by hex, it picks up
  other ships on the way).
- **Creature track**: at the start of the round, free slots fill from the cheapest to the most
  expensive. When the draw pile runs out along the way, its last card therefore goes to the cheapest slot and the one drawn
  from the reshuffle to the most expensive (before, it was the other way around).
- Battle dice with rounded corners; battle veil with a softened edge; the `C'est à vous` ("your turn") veil waits for the end
  of the battle scene.
- **Server address**: `ws://` is optional (`127.0.0.1:8765` is enough); without a port, `wss://`
  (public server), and `http(s)://` becomes `ws(s)://`.

### Protocol and server
- Rules at version 1.0.8, with a fix gated by the version (`refill_cheapest_first`). A game
  started before (rules 1.0.4) resumes with the old order; a bot compiled before 1.0.8 refuses these rules.

### Tools
- Graphics cards that do not render multisampled textures (Mesa, llvmpipe): the battle
  scene falls back to no smoothing instead of staying empty.
- `voices` test: each spoken quote opens with SFML.

## 1.0.7 — 17/12/2026

### Interface
- **New window theme**: Aegean night, purple and gold, colors taken from the illustrations.
  The old gray theme is still available (`Réglages` > `Affichage`, `Ancien thème des fenêtres (gris)`).
- **Coins gained** (income, Apollo, Griffin, Graeae, Sphinx): they drop into the coin of
  your reserve, each with its clink, and the counter goes up by one at each arrival.
- **Kraken**: it sinks at its old hex, rises at its diving hex then advances hex by
  hex to its destination, where it devours the fleets. Its path is drawn over 16 hexes at most (the
  server refused longer paths).
- The Sphinx now correctly brings in 2 coins per pawn sold in the gains animation.
- **Chained moves** (a bot playing fast): the board advances move by move with the animations, instead
  of staying frozen until the end of the series and then showing everything at once.
- **Cyclops**: the replaced building fades out while spinning and the new one springs up, on a gold ring (the
  Chimera replaying the Cyclops is recognized).
- **Coins stolen** by the Griffin: they fly out of your reserve, tarnishing, and the counter
  drops by one at each of the thief's clinks.
- **Coins spent** (recruitment, building, creature, offerings): the counter drops by one at
  each clink, and the coin flies out of the reserve (out of the bid pawns for offerings).
- The window of a finished battle closes by itself a few seconds after the result, as soon as the game
  continues (end of turn, another move).
- **Connection**: an unreachable server is no longer retried in a loop; the error shows once
  and you retry yourself. Automatic reconnection in the middle of a game does not change.
- A hidden code, for repentant cheaters.
- Final illustrations of the gods and creatures (retouched cutouts).

### Sound
- **Spoken quotes**: when buying your Priests and Philosophers, the quote is read aloud (one
  at a time). Synthetic voice (XTTS-v2, non-commercial Coqui CPML license), credits in
  `client/assets/sounds/CREDITS.md`. New volume category **`Voix`** (voice), at 50% by default.
  A test (`voices_tests`) checks that each quote loads.
- `C'est à vous` ("your turn") at 60% by default.

### Server
- The Kraken's `CreatureEffect` sent to clients carries its diving hex and its path (`start`,
  `path`, `docs/protocol.md`); the game log keeps the core's event.

### Tools
- `prepare_art.py` prefers the `_final` cutouts and no longer overwrites the 1.0.4 coin.

## 1.0.6 — 15/12/2026

### Sound
- **Game sounds** (`docs/sons.md`): interface, notifications (turn, reminder, players arriving and
  leaving), bidding (coins one by one, each god's signature), cards, battles (dice, clash,
  result), buildings, fleets, troops, Kraken, victory. Free sounds (CC0, MIT) or composed for
  Iraklia, credits in `client/assets/sounds/CREDITS.md`.
- **Sound settings**: master volume, per category, per subcategory and per sound, with a play
  button; hover at 5%, gods' signatures, Priest, Philosopher and dislodged pawn muted by default;
  `Rétablir les réglages par défaut` (restore defaults). The **`Sons Gameboy`** set keeps the synthetic sounds from the
  early days.
- Animations wait for their sounds: reshuffle with the noise of the cards, battle area with the
  dice, an action's toasts with its result. With 2 players, each god sounds its own price at the end
  of bidding.
- In the browser too (Web Audio, OGG decoded by libvorbis), preferences kept from one visit to
  the next.

### Interface
- **Summoned creature**: its card shown large in the middle of the board, for everyone; the Chimera tears apart
  onto the creature it replays, whose cry is heard. The board waits for it to end.
- **Gradual moves**: fleets advance hex by hex along their path (Zephyr
  included), troops in an arc; the dice wait for the arrival.
- **Kraken**: it glides to its hex (or bursts out of the sea), the hex shakes if it devours fleets.
- **Summary of each battle** in a toast: site, opponents, assaults, losses, retreat,
  winner; if the attacker takes an island, its buildings and their new number of Metropolises.
- **Quotes**: when buying a Priest or a Philosopher, an excerpt from Homer, Hesiod or a
  Greek philosopher (public-domain translations, Wikisource).
- **Victory screen**: `avec trois Métropoles en même temps !` ("with three Metropolises at once!") (or more) under the winner.
- **Menus**: home screen in the left third (`Jouer`, `Réglages`, `Quitter le jeu`: play, settings, quit), parade of the gods and
  creatures shown large while waiting; settings window (`Affichage`, `Son`: display, sound); **Esc** menu in
  game (resume, settings, history, leave the game). F1 panel and log closed by
  default.
- **Bidding with 2 players**: the displayed cost of a bid takes the other bid into account (Priests
  shared between the two offerings, 1 gold minimum per offering).

### Fixes
- **Last island**: checking the effect of a Pegasus still on the track also counted it in the
  discard pile; with an empty draw pile, the discard pile overflowed and the server stopped.
- The free Priest or Philosopher from Zeus or Athena comes back after an undo; holding Ctrl+Z
  now undoes only one move.
- `--remember` saves the seat of the joined game, even if another game was recorded.
- Text of the `Recruter un philosophe` (recruit a philosopher) button that overflowed.

### Tools
- `tools/deploy_dev_client.sh`: development client in a fixed place, updated after each
  build.
- `tools/prepare_art.py`: large illustrations (`art/full`) for the waiting screen.
- `tools/make_placeholder_sounds.py`: the `Sons Gameboy` set.
- Linux: the client's sound requires `libogg-dev libvorbis-dev libflac-dev` (README).

## 1.0.5 — 14/12/2026

### Interface
- **Turn undo** (`docs/annulation.md`): during your god turn, **Ctrl+Z** or the
  `Annuler` (undo) button takes back the last move, `Recommencer le tour` (restart the turn) takes them all back. Only moves that
  revealed nothing can be undone: a battle (dice), the Griffin, a card turned over by Zeus or
  another player's decision close undo, and the button says how far back you can go
  (`Revenir après …`, "go back to after …"). The other players see the undone moves in their toasts.
- **Your turn**: the icon flashes in the Windows taskbar, the title becomes `À toi` ("your move")
  (also in the browser tab) and the screen briefly dims around what is to be played:
  the god being played, the whole track during offerings, or the lost god when you have just been dislodged
  (longer and darker). The toast says who dislodges you, from which god and for how much.
- **History**: a real button (and the **H** key), announcements grouped by round. Toasts are
  **persistent** by default, Civilization 5 style: they stay until right click (setting in
  the history).
- **Visible disconnection**: the disconnected player sees a logo during automatic reconnection, the others
  see it small on their color. Reconnection finally takes back the seat (the token was not
  sent again, and the browser client did not reconnect).
- Borderless **full screen** on the chosen screen (F11, or F1 › `Affichage` menu: `Plein écran` (full screen) checkbox and
  screen choice), kept from one game to the next; it always went to the primary screen.
- **Appearance**: Iraklia icon (executable, window, tab), digits in Courier Prime Bold centered
  on the ink, new icons (card back, cards, moves, cornucopia, hand-drawn
  coin), cornucopia on the board instead of the ingots (`lingots d'or` (gold ingots) setting in the
  F1 menu), Ares in red like his cape, the playing god bordered in its color, Apollo's slot redrawn
  (cornucopia, first place, other places, income), price of Priests and Philosophers in the bust, taller creature
  cards, retouched illustrations (cleaned edges) and portraits flush with the frame.

### Fixes
- **Window that stopped responding** until an Alt+Tab: the interface thought the window had no focus
  when a focus event was lost; its state is now resynced every frame.

### Protocol and server
- `undo` message (`all?`), `TurnRewound` event emitted by the server, state fields `undo` and
  `undo_after`; `lobby` carries `online` (who is connected), sent to the whole lobby on each arrival,
  reconnection and disconnection (`docs/protocol.md`).
- Game logs: `undo` lines, replayed when a game is resumed (`docs/game-logs.md`); after
  a server restart, undo starts again from the resume point (`undo_after: "resume"`).
- Core: `undo_step` classifies each move (reversible, irreversible, end of turn); the Python module
  exposes `apply_turn` (events and classification) and `restore`.

### Tools
- `tools/dev_scenario_server.py`: scenarios `annulation`, `surenchere`, `victoire` and
  `defaite` (undo, outbid, victory, defeat) to try a version by hand.
- `tools/prepare_art.py` takes the most retouched source of each illustration (`_fixed`,
  `_fixedborder`) and, given names, only regenerates those illustrations.
- `client/tests/number_sheet.cpp`: check sheet for number centering.

## 1.0.4 — 13/12/2026

### Rules
- **A player's last island** (`docs/derniere-ile.md`): you can only take it if, right after the
  conquest, you have the number of Metropolises needed for victory (the Metropolis owed for the 4 building
  types now counts) **and** the game necessarily ends at the end of the round, whatever
  the players still to play do, even with infinite means. The proof is checked at
  landing, before the battle: Pegasus and the Chimera, Zeus's rotation, Ares's fleet
  chains, naval retreats under a Poseidon playing earlier, a Polyphemus on the board coming back
  to the discard pile. If it only holds with the creature track empty, the attack is allowed
  provided all remaining creatures can be bought, and the attacker must do so before
  any other action. Until the end of their turn, an action that would reopen the game is refused, and
  they can no longer start a battle. The client asks for confirmation before the attack.
- **Mandatory creature effects** (FAQ reviewed by the author): you can buy a creature whose
  effect is impossible, it then does nothing (`Acheter sans effet`, "buy without effect"); but a possible effect is
  mandatory, even against yourself. The Sphinx and the Zephyr are optional. The Harpy can remove one of
  your own troops (offered only if there is no enemy troop), the Giant can destroy one of your
  own buildings. The Chimera must take a card from the discard pile, but can choose a card whose
  effect is impossible.
- **Temples**: one discount per Temple per round, no longer per action turn. With 2 players, a
  Temple no longer works for both gods of the same player. A Temple taken from an opponent recharges
  for its new owner; a Temple turned into a Metropolis with the 4 buildings does not recharge;
  a player who loses a Temple (island taken, Giant, Cyclops, Metropolis placed on it) keeps the
  discount of their other Temples.
- **New variant**: stackable figurines, two figurines placed on the same island both
  stay (official rule: they cancel each other). When they cancel, a toast tells everyone, and the
  client warns before placing a figurine on an island that already has one.

### Interface
- **Game hints under the god track**: what each god gives, with tooltips. Zeus and Athena:
  busts of Priests and Philosophers and their price; Poseidon and Ares: ships and troops by price;
  each god's power and building. Full god portraits, offering slots paid by
  Priests tinted purple, placed pawns as a fluted column seen from above.
- **Player summary** in their color, with the Temple discounts remaining.
- **Creatures**: card backs on the draw pile, stacked discard pile with the last card visible, discard pile
  gallery (also for choosing the Chimera's card, replacing the old window),
  animated reshuffle.
- **Toasts**: round income; a 10 s toast per creature bought, which says what the
  Chimera took, warns of a reshuffle and of cancelled figurines, with an illustration on the board
  (islands and hexes concerned) and the card on hover; announcement history.

### Fixes
- **Apollo without an island**: a player who has no island left and goes first on Apollo ends their turn
  without a cornucopia. The client asked them for an island and sent another player's, which
  blocked the game.

### Protocol and server
- Rules at version 1.0.4, with three fixes gated by the version (`temple_once_per_cycle`,
  `last_island_proof`, `mandatory_effects`) and a variant (`figurines_coexist`). A game started
  in 1.0.3 resumes with the rules of the time.
- New fields and messages: `NoEffect` effect (buying without effect), `pending_clear_track` in the state
  (creatures to buy after taking a last island), `temples_used` per player, `FigurinesCancelled`
  event, `effect_required` and `clear_track_pending` refusals (`docs/protocol.md`).
- Core: the legal move list grows to 2048 slots (a Chimera facing a big discard pile
  exceeded 1024); `Rng::clone` to try an action without touching the randomness.
- Known limitation: the server's robot (`server/src/iraklia/bot.py`) cannot buy the creatures
  required after taking a last island; the bots in `bots/` go through the legal moves.

## 1.0.3 — 12/12/2026

### Rules
- **Zephyr**: ten one-hex steps in total, freely split among its fleets; a step takes
  as many ships as you want to a neighboring sea hex, a ship already moved can move again,
  a battle can only come from the last step (players' rule, adopted by the author). Dedicated
  interface: chosen hex, neighboring hexes, number of ships, `Annuler le dernier pas` (undo last step).
- **No offering cap** (official rule, confirmed by the author): beyond 20, you
  click `+10` once per ten (`+20`, `+30`…) then the numbered slot; only what you can
  pay limits the bid.
- **Polyphemus**: his shore can no longer be crossed (Legendary Edition; the base rulebook does not mention
  it), whether with Poseidon or the Zephyr.
- **With 2 players**, an island figurine (Minotaur, Medusa, Chiron, Polyphemus) stays until its owner's first
  turn in the next round, no longer until their second turn in the same round
  (official player aid).

### Interface
- **Animated toasts**: announcements (Griffin theft, creature summoned by an opponent, attack
  suffered), "your turn to bid / to play", server refusals and the connection arrive at the top
  right, slide, stack up and fade out on their own; hovering pauses them, a click closes them.
  No more `Action refusée` window nor banner to close.

### Variants
- When creating a lobby (`Connexion` → `Variantes`), you can choose: offering cap
  (20, 25 or 10), old material (16 Priests, unlimited Philosophers), Zephyr in a single
  move (all or part of a fleet, up to 10 hexes), Chimera without reshuffle, no
  ship pick-up, Polyphemus's shore crossable. The lobby shows its variants to everyone.
  Details: `docs/rules.md` §8.

### Server
- `join` can carry the lobby's rules when creating it; `joined` and `lobby` send them back. Invalid
  rules are refused. The log records them (`join`, `start`); a game from before 1.0.3
  resumes with the 1.0.2 rules.
- An offering above 255 is refused at decoding instead of being truncated.

### Tools
- `iraklia-replay` replays each game with the rules recorded in its log.

## 1.0.2 — 12/12/2026

### Players
- **The game in the browser**, with no installation: it is the same client as on PC, compiled to
  WebAssembly, with the same rendering (compared pixel by pixel with the native client).
- `Reprendre ma place` (take back my seat) works after a page reload, including for those who arrived through
  a `?salon=…&nom=…` link.
- `Reprendre ma place` always reconnects to the server where the seat was taken, and the seat
  token is only sent to that server (the one that actually answered, not the text of the field): a link
  to another server can no longer steal it. An invite link no longer erases the seat
  of a game in progress on another server either.
- Browser: AltGr works (@, #, {, }, €…), Ctrl+A / Ctrl+Z follow the keyboard layout
  (AZERTY), the system clipboard works both ways (on an HTTPS page: over
  `http://` on the local network, the browser blocks it), `rechargez la page` ("reload the page") shows if the
  browser loses the graphics context.
- Browser: sharp rendering at the screen's real pixels (Windows scaling, zoom), F11 puts the
  page in full screen, digits and windows at the size of Segoe UI and Arial (free fonts Selawik
  and Liberation Sans).
- Browser limitations: no touch screen, ImGui cursors always an arrow, Shift+Insert does not
  paste (Ctrl+V does); see `docs/todo.md`.

### Server
- **Games survive a restart**: on startup, the server resumes unfinished lobbies
  from their logs, only if every move replays identically (setup
  included). A started game inactive for 72 h, or a lobby never started and inactive for
  24 h, is not resumed; at most 200 lobbies.
- A damaged log (power cut, full disk) no longer stops the server from starting.
- A malformed action (raw bytes) is refused and recorded in the log, without closing the connection.
- A full server forgets finished or inactive lobbies, except those where players are connected.
- Logs now contain the seat tokens: they are created with 700/600 on Unix, and
  the `token`s must be removed before sharing one (`docs/game-logs.md`). They also record
  connections, departures, unreadable messages and rejected moves.

### Building
- Browser client: `client/web/` (emsdk), served statically behind a reverse proxy
  (WebSocket `/ws`); `client/web/check.sh` compares its rendering with native.

## 1.0.1 — 12/12/2026

Fixes after the 4-player game of 11/12/2026.

### Players
- **Metropolis by conquest**: when a conquest brings together the four building types, you found
  your Metropolis (choice of buildings and island) before continuing.
- **Polyphemus** at the player's choice and guided on the board (fleets to play, push arrows,
  destroyed fleets).
- **Kraken**: illustration over the whole hexagon, guided hex-by-hex movement, stopping when the gold
  is no longer enough to advance.
- Pegasus takes the whole army by default; the cost of moves is shown.
- Sharp `À vous de jouer` ("your turn") banner, shown over the gods, with a real close button;
  Griffin announcement to all players.
- A wrong click is flagged in red on the targeted hex.
- The client no longer sends a bid the engine refuses.
- Windows: no more console window on double-click.

### Rules
- Material of the author's edition: 18 Priests and 17 Philosophers (`plus de Philosophes`, "no more Philosophers", when
  the supply is empty). Game traces without a version are still played with the 1.0.0 rules.
- Chimera and fleet pick-up confirmed; upcoming variants noted in `docs/rules.md`
  (Chimera without reshuffle, no ship pick-up, Zephyr).

### Server and tools
- The network robot founds the Metropolis owed after a conquest.
- `iraklia-replay` replays a server game log.
- `tools/dev_game.py --replay … --upto N --seat S` resumes a real game at a given move,
  locally with robots.

## 1.0.0 — 11/12/2026

First version: rules engine in C++, online game server (lobbies, robots), Windows
client.
