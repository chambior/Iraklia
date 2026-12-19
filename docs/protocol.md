# Iraklia protocol — version 1

**Transport**: WebSocket, binary messages (`ws://` in dev, `wss://` behind a reverse proxy in prod).
**Encoding**: MessagePack. Each message is a map:

| Field  | Type   | Description                      |
|--------|--------|----------------------------------|
| `v`    | int    | Protocol version (current: 1)     |
| `type` | string | Message type                      |
| …      |        | Type-specific fields              |

A malformed message or one with an unknown version gets an `error`; the connection stays open.

## Messages

| type    | Direction       | Fields        | Role                          |
|---------|-----------------|---------------|-------------------------------|
| `ping`  | client → server | `seq: int`    | Link test                     |
| `pong`  | server → client | `seq: int`    | Reply to `ping` (same `seq`)  |
| `error` | server → client | `reason: str`, `code?: str`, `args?: map` | Rejection of a message. `reason`: French text; `code`/`args` (1.1.1): see "Error codes" |
| `get_board` | client → server | `players: int` | Requests the map for that number of players (`error` if unavailable) |
| `board` | server → client | `board: map` | Map in the `docs/board.md` format |

### Lobby and game

| type | Direction | Fields | Role |
|------|------|--------|------|
| `join` | client → server | `room: str`, `name: str`, `players: int` (default 5), `token?: str`, `rules?: map` | Joins (or creates) the lobby `room`, or takes back one's seat with `token`. One connection per seat: the most recent replaces the old one. `rules` (variants, `docs/rules.md` §8) is only used when the lobby is created: an existing lobby keeps its own; invalid rules are refused (`error`). |
| `joined` | server → client | `room`, `seat: int`, `token: str`, `seats: [str\|nil]`, `started: bool`, `rules: map` | Seat assigned. **Keep `token`** to reconnect. `seat` is your player number (1..N). `rules`: the lobby's full rules (`rules_to_json`). |
| `lobby` | server → lobby | `room`, `seats`, `started`, `rules`, `online?: [bool]`, `colors?: [[color, backdrop] \| null]` | Who is seated, and (1.0.5) who is connected, per seat. Sent to the whole lobby on each arrival (including the newcomer), on each reconnection with a token, on each disconnection and (1.0.9) on each color change. `online` absent: server older than 1.0.5. `colors` (1.0.9): per seat, the chosen color (`"#rrggbb"`) and the piece backdrop (`"dark"` or `"light"`), `null`: the seat's color; absent: older server. |
| `set_color` | client → server | `color: str`, `backdrop?: str` (default `"dark"`) | (1.0.9) One's color (`"#rrggbb"`; empty: the seat's) and one's piece backdrop (`"dark"` or `"light"`). Refused (`error`) if malformed or too close to another player's (RGB distance < 90); otherwise the whole lobby gets a `lobby`. Recorded in the log (`color`), restored after a restart. |
| `action` | client → server | `action: map` | A game action (see below). |
| `undo` | client → server | `all?: bool` (default false) | Undoes one's last move of the current god; `all`: all of them (`Recommencer le tour`, "restart the turn"). See below, **Turn undo**. |
| `get_state` | client → server | — | Asks for the state again (after a reconnection). |
| `update` | server → client | `events: [map]`, `state: map` | What just happened and the state **as this player sees it**. |

**Reconnection**: after a drop, the client sends `join` again with its `token` as soon as the connection
is back (the native client reconnects on its own; the browser client retries every 3 s). Without this
`join`, the server does not know which seat to attach the new connection to and sends nothing.

The game starts on its own when all seats are taken (`update` with the game-start
events). A lobby is limited to the player counts for which a map exists (today: 5).
Lobby names: 1 to 32 characters from `A-Z a-z 0-9 - _`; player names: 1 to 24 characters.

### Actions, events, state

An engine object is a map `{"_": "ClassName", fields…}`; a sea hex `Hex` is `[x, y]`;
an enumeration (god, creature, building) is its text value; a tuple is a list; a
dictionary whose keys are not text (islands, hexes) is a **list of pairs**
`[[key, value], …]`. Omitted fields take their default value. An invalid action (unknown
type, extra field, wrong type) returns `error`; the game is not changed.

Accepted actions: `PlaceBid`, `EndTurn`, `RecruitFleets`, `RecruitTroops`, `RecruitPriests`,
`RecruitPhilosophers`, `Build`, `MoveFleets` (with `FleetStep`s), `MoveTroops`, `Retreat`,
`Stand`, `BuyCreature` (with one of the effect parameters: `SirenEffect`, `PegasusEffect`,
`GiantEffect`, `CyclopsEffect`, `SphinxEffect`, `HarpyEffect`, `GriffinEffect`, `FatesEffect`,
`SatyrEffect`, `DryadEffect`, `SylphEffect`, `ChimeraEffect`, `FigurineEffect`, `PolyphemusEffect`,
`KrakenEffect`, or `NoEffect`), `ReplaceCreature`, `FoundMetropolis`. **Buying without an effect** (rules
1.0.4, `mandatory_effects`): `{"_": "NoEffect"}` is valid for any card, but only if
its effect is impossible or optional (Sphinx, Zephyr); otherwise the purchase is refused
(`effect_required`: a possible effect is mandatory). Inside a Chimera,
`{"_": "ChimeraEffect", "pick": card, "effect": {"_": "NoEffect"}}` copies a card whose effect is
impossible; a bare `NoEffect` for the Chimera is only accepted if the discard pile is empty. The `player` field of an action **must be your own
player number**, otherwise `error`. The definitions are in `core/include/iraklia/action.hpp` (JSON reading and writing: `core/src/json_io.cpp`)
and the rule in `docs/rules.md`.

**Metropolis after a conquest**: when an action (landing, battle won, Pegasus…) gives
a player all 4 building types, the state carries `pending_metropolis` = their number (0 otherwise; field
always present in `update.state`). That player must then send
`{"_": "FoundMetropolis", "player": n, "metropolis_island": island, "remove": [[island, slot], …]}`
(same fields as the Metropolis of `Build`: `remove` empty if each type exists only once, otherwise
exactly 4 slots, one per type). Until that is done, any other action is
refused (`les 4 types de bâtiments sont réunis : il faut d'abord fonder la Métropole`). In return:
the `MetropolisCreated` event (`player`, `island`) and `pending_metropolis` goes back to 0.

**Last island: creatures to buy** (rules 1.0.4, `docs/derniere-ile.md` §6): when a player takes
an opponent's last island and the end-of-game proof only holds with the creature
track empty, the state carries `pending_clear_track` = their number (0 otherwise; field always present in
`update.state`). They can then only buy the remaining creatures (`BuyCreature`, effect mandatory
if possible, otherwise `NoEffect`), and found the Metropolis they are owed first if they have one; any other
action is refused (`clear_track_pending`). The field goes back to 0 when the track is empty. Until the end
of their turn, an action of this player that would reopen the game, or that would start a battle, is refused
(`last_island`); the state then carries `last_island_attacker` = their number (0 otherwise; field always present).

`SylphEffect` (Zephyr): `{"_": "SylphEffect", "moves": [{"from": [x, y], "to": [x, y], "count": n}, …]}`,
at most 10 one-hex steps, played in order; each step gives a `FleetsMoved` event whose
path is just the destination hex. The old format (`MoveFleets` with `FleetStep`, pick-up and
drop-off) is still read, for the frozen traces, and rewritten as one-hex steps.

Events: the types of `core/include/iraklia/events.hpp` (`BidPlaced`, `Recruited`, `FleetsMoved`,
`AssaultResolved`, `CreatureBought`, `GameWon`…), each with its name in `_`.
`FigurinesCancelled` (rules 1.0.4): `{"player": n, "island": island, "placed": creature, "removed": creature}`,
when the figurine `player` just placed cancels the one that was on the island (both cards go to the
discard pile; not with the `figurines_coexist` variant). It comes before the `CreatureEffect` of the placed figurine.
Kraken (1.0.7): in the `update`s it sends, the server adds to the Kraken's `CreatureEffect` (bought or replayed by
the Chimera) `"start": [x, y]` (diving hex) and `"path": [[x, y], …]` (the hexes advanced through, in order), taken
from the action's `KrakenEffect`, so that clients can show the path. The core does not emit them and the game
log keeps the core's event (without these fields); a client must accept their absence.
`CreatureEffect` also carries (1.1.1) `"args"`, the values its French `"detail"` is written from (unchanged),
so that a client can write it in another language:

| creature | `args` |
|----------|--------|
| `fates` | `gold`: income received |
| `siren` | `hex: [x, y]`: the hex where a fleet was placed |
| `giant` | `island`: where a building was destroyed |
| `sphinx` | `count`: pieces sold back |
| `harpy` | `island`: where an enemy troop was removed |
| `griffin` | `gold`: gold stolen, `player`: the victim, `fortune`: the victim's gold before the theft |
| `satyr` | `player`: the victim (a Philosopher stolen) |
| `dryad` | `player`: the victim (a Priest stolen) |
| `minotaur`, `medusa`, `chiron` | `island`: where the figurine was placed |
| `polyphemus` | `island`, `destroyed`: fleets destroyed by the pushes, `cancelled: bool`: cancelled by another figurine (then `destroyed` is 0) |
| `kraken` | `hex: [x, y]`: the Kraken's new hex, `destroyed`: fleets destroyed |

The frozen traces (`core/tests/data`) predate `args`: their comparison ignores it.

**Turn undo** (1.0.5, `docs/annulation.md`): during their god turn, the acting player
sends `{"type": "undo"}` (their last move) or `{"type": "undo", "all": true}` (all those of the current
god). Only reversible moves played since the start of the god, or since the last
irreversible move (dice, Griffin, card turned over by Zeus, another player's decision), can be undone; never
during bidding nor after moving on to the next god. Otherwise: `error` (`rien à annuler`, "nothing to undo", or
`vous ne pouvez annuler que pendant votre tour de dieu`, "you can only undo during your god turn"). In return, **all** players receive
an `update` with the restored state and a single event, emitted by the server (not by the engine):
`{"_": "TurnRewound", "player": n, "all": bool, "undone": k, "remaining": r, "actions": [{"seq": s, "action": a}, …]}`
— `all` true for `Recommencer le tour`, `undone` moves undone, `remaining` still undoable, `actions` the undone moves from most recent to
oldest (`seq`: their line in the log, 0 without a log). The client then clears its selection,
its animations and its hints computed from the undone moves, and redraws from the received state.

State (`update.state`): the fields of `GameState` without the map (ask for it with `get_board`), plus
`undo` (1.0.5): number of moves the acting player can still undo (public, 0 outside a god
turn), and `undo_after`: what closed undo during this god, how far "undo all" goes back
— `"griffin"`, `"dice"` (a battle), `"draw"` (card turned over by Zeus), `"decision"` (another player
decided), `"resume"` (game resumed after a server restart), or `nil` (the start of the god).
Hidden from each player: `creature_draw` and `gods_hidden` become **numbers** of cards, and
the other players' `gold` field is `nil`. Offerings, the discard pile and figurines are public.

Each player in `players` also carries `temples_used` (1.0.4): Temple discounts they have already
used this round (public: it can be deduced from purchases and lost Temples; `docs/rules.md` §5,
Temple). Always 0 for rules older than 1.0.4, where `turn.temple_discount_used` counts those of the
current turn; in 1.0.4, `turn.temple_discount_used` mirrors the acting player's value.

## Error codes

(1.1.1) Besides `reason` (French text, unchanged: French clients show it as is), an `error` carries
`code`, a stable id, and `args`, the values the text is built from (`{name: str | int}`, absent when there are
none). A client in another language looks `code` up in its catalog (`client/src/i18n_en_server.inc`), fills the
`{name}` placeholders from `args`, and shows `reason` for an unknown or missing code (older server).

- `engine.<name>`: an action refused by the core. `<name>` is the `ErrorCode` enumerator
  (`core/include/iraklia/error.hpp`, `code_name()`, e.g. `engine.bid_too_small`), no args;
  `reason` is `action refusée : <message()>`.
- `lobby.*` (no args unless given): `bad_room_name`, `bad_backdrop`, `bad_color`, `free_seat`,
  `color_too_close {name}` (the other player), `color_too_close_free_seat {seat}`, `unknown_token`,
  `bad_name {max}`, `already_started`, `name_taken`, `full`, `missing_players`, `not_started`, `not_your_action`,
  `unreadable_action {detail}`, `invalid_action {detail}`, `undo_not_your_turn`, `nothing_to_undo`,
  `too_many_rooms`, `rules_not_object`, `invalid_rules {detail}`, `join_first`, `already_joined`.
  `detail` is a technical French text (core or Python), not translated.
- `board.no_map {players}`.
- `protocol.*` (malformed messages, client bugs): `unexpected_message`, `binary_expected`, `invalid_msgpack`,
  `not_a_map`, `unsupported_version {version}`, `unknown_type {type}` (both as Python `repr`),
  `expected_int {field}`, `expected_string {field}`, `expected_map {field}`, `expected_bool {field}`,
  `expected_seats`, `expected_online`, `expected_colors`, `expected_events`, `expected_args`.
- `last_island.*`: the reasons of the core's `LastIslandCheck` (`code` without the prefix, and `args`):
  `too_few_metropolises {needed, have}`, `game_continues`, `metropolis_take {player, god, island}`,
  `metropolis_takes {player, god, island, more}` (the first take of the sequence, then `more` takes),
  `track_purchase_impossible`. Not sent yet: a refused last-island attack gives `engine.last_island`.

## Coming up

Authentication (Ed25519 key, challenge/signature: it will replace the seat token), lobby list,
spectators, a player resigning. Any incompatible change increments `v`.

Reference implementations: `server/src/iraklia/protocol.py`, `serial.py`, `hub.py`,
`client/src/protocol.hpp`.
