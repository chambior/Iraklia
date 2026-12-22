# Game logs

The server (Python or C++, same format) records each game in `logs/games/<UTC date>-<lobby>.jsonl` (one JSON object per
line; folder ignored by git). Can be turned off with `--no-game-logs`; the folder is set with
`--game-logs DIR`. The long-term goal: learn from real players' games to build
better bots.

Common fields: `seq` (1, 2, 3…), `t` (epoch seconds), `room`, `kind`.

| `kind` | Extra fields |
|---|---|
| `start` | `players`, `names` (per seat), `bots` (per seat), `seed`, `rules`, `events` |
| `join` | `players`, `seat`, `name`, `token`, `rules` (the lobby's): a seat taken. **The token is a secret**: the log must stay private |
| `connect` / `disconnect` | `seat`, `reconnect` (connection only): players arriving and leaving |
| `invalid` | `seat`, `reason`, `size`, `head` (first 200 bytes in hex): unreadable network message from a seated player |
| `action` | `player`, `action` (same JSON as on the network), `events` produced |
| `rejected` | `player`, `action`, `reason`: rejected moves (by the engine, or before it: malformed, wrong player); a rejected undo has `action` = `{"_": "Undo"}` |
| `undo` | `player`, `all` (`Recommencer le tour`, "restart the turn"), `undone` (the undone moves, most recent first: `seq` of their `action` line and `action`), `cycle`, `state` (the state returned to, in full: same format as `snapshot`), `events` (the `TurnRewound` sent to the players). See `docs/annulation.md` |

`bots[i]` is true if the seat's name starts with `robot` (the test bots' convention): this
makes it possible to keep only the humans' moves.

## Replaying a game

The seed and the accepted actions are enough, dice included (`rng` is `"pcg32"`: the C++ core's
randomness; older logs, without that field, come from the Python engine and can no longer be replayed):

```python
rules = start.get("rules") or first_join.get("rules") or {"version": "1.0.2"}  # logs from before 1.0.3
game = core.new_game(load_board(start["players"]), start["seed"], json.dumps(rules))
for e in entries:
    if e["kind"] == "action":
        game.apply(json.dumps(e["action"]))
```

**Undos** (1.0.5): undone moves **stay** in the log, followed by an `undo` line.
The randomness moved on during them (a Chimera reshuffle, for example) and is not rewound:
to rebuild the game, replay each `action`, then at each `undo` take back the `state` it
describes (or, like the server, the state from before the last `len(undone)` reversible moves), without
touching the randomness (`State.restore`):

```python
saved = []  # states from before each reversible move of the current god
for e in entries:
    if e["kind"] == "action":
        before = game.copy()
        _, step = game.apply_turn(json.dumps(e["action"]))
        saved = saved + [before] if step == "reversible" else []
    elif e["kind"] == "undo":
        n = len(e["undone"])
        game.restore(saved[-n])
        del saved[-n:]
```

A rejected move never consumes dice, so `rejected` can be ignored when replaying. It is still useful: it shows what players try to do that the
rules forbid (a good sign of interface confusion).

`test_recorded_game_can_be_replayed_exactly` (tests/test_lobby.py) guarantees this property.

## For training bots

Each `action` with `bots[player-1] == false` is a "state → move" example: the state is obtained by
replaying the log up to that point. Rejected moves are counter-examples.

## Resuming after a restart

On startup, the server rereads the log folder (`--game-logs`) and **resumes** every lobby
whose game is not over: seats and tokens come from the `join` lines, the game is
replayed from `seed`, the `action` lines and the `undo` lines (each undo must give back exactly its
`state`, otherwise the lobby is not resumed; the undo stack starts empty). Players reconnect with their token (the client
keeps it) and get back the exact state. The log continues in the same file. Not resumed:
finished games (`GameWon`), logs without `rng` (old engine) or without `join` lines
(from before tokens), lobbies never started and unused for 24 h, and games
started with no activity for 72 h (abandoned: otherwise their lobby name would stay taken
forever). At most `MAX_ROOMS` (200) lobbies are resumed, most recently active first; while
running, when the limit is reached, the server forgets lobbies that are finished or inactive for those
same durations to open new ones. An unreadable log (corrupt bytes, a line that is not an
object, a lobby with no name) is skipped with a warning: it never stops the server from starting.

Limitation: resuming replays the actions with the **current** C++ core code. If a fix changes
a rule or the randomness (`core/`), old games may no longer replay identically;
a fix to networking or lobbies (`server/`) is safe. Safeguard: each replayed move
must give back exactly the `events` recorded in the log; otherwise the lobby is **not** resumed
(warning `ne redonne pas les mêmes événements` in the server logs) rather than
resuming a corrupted game. The setup (events of the `start` line) is checked the same way.

Known limitation: a move is written to the log right after it is played. After a crash between
the two, the game resumes without that last move (the player plays it again).

**Privacy**: the `join` lines contain the **seat tokens** (they let someone take
a player's place in a game in progress). The server creates the folder with mode 700 and the files with
600 (Unix). Before sharing a log (analysis, bots), remove the `token` fields.
