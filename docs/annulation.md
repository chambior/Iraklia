# Turn undo (1.0.5) — approved design

Status: design approved by the user on 13/12/2026, implemented for 1.0.5: move classification
in the core (`core/include/iraklia/undo.hpp`, tests `core/tests/test_undo.cpp`), stack and log on the
server (`Room.undo`, tests `server/tests/test_undo.py`), `undo` message and `TurnRewound` event
(`docs/protocol.md`), Ctrl+Z and the `Annuler` (undo) / `Recommencer le tour` (restart the turn) buttons in the client.

## Principle

- While playing a god, the player undoes their actions **one by one** (Ctrl+Z), from the most
  recent to the oldest.
- Undo goes back at most to the **start of the current god**, or to the state **right after the
  last irreversible action** if one has happened since.
- The **`Recommencer le tour`** button goes back to that point in one step.
- **Never during bidding.** No undo is possible once play moves on to the next god.
- **No limit** on the number of undos per turn.

## Irreversible actions

Single rule: **an action is irreversible if it revealed information to someone, or if it
made another player decide something.**

Irreversible:

- dice rolls (battles);
- the Griffin: the target's gold is revealed;
- the card turned over by Zeus;
- anything that made another player make a decision, for example a retreat.

Reversible:

- the Chimera's reshuffle: the cards stay face down, nothing is drawn or revealed (a
  player's view only gives the number of cards in the draw pile, `core/src/json_io.cpp`);
- the Sphinx;
- a draw pile reshuffle followed by a card revealed by Zeus stays irreversible, because of that
  card.

For any other case, apply the single rule.

## Server

- A **stack of saved states**, one save per reversible action.
- Undo: pop and restore the saved state.
- The stack is **cleared** on every irreversible action and when play moves on to the next god.
- It lives **in memory only**, not in the game save: it is empty after
  a game is resumed (server restart).
- **The randomness state is not saved.** Revealed randomness (dice, Zeus's card) is irreversible,
  so never undone: dice cannot be rerolled. A hidden reshuffle may come out
  differently when redone, which gives no advantage since it reveals nothing.

## Game log

- Each undo is written to it, with:
  - who undoes;
  - which action is undone;
  - when;
  - the state returned to, described.
- **Undone moves stay in the log.**
- Goal: replay the whole course of the game, in particular for bots doing analysis.
- Consequence for resuming (`Room.restore`): the randomness also moves on during undone moves.
  The replay therefore applies every move, including those that will be undone, then each undo
  in log order; that is what gives back the same game.

## Clients

- New **`TurnRewound`** event (who undoes, how far back), sent in an ordinary update
  that carries the restored state. Added on both sides, in `docs/protocol.md`, with a test.
- On receipt, the client clears the current selection, the animations and the track hints
  computed from the undone moves, then redraws from the received state.
- A **"rewind" toast**, added to the history.
- In the history, the announcements of undone moves stay visible, **grayed out**.
- The web client shares this code: check Ctrl+Z and the button in the browser.

## Tests (requirement: rock-solid tests)

No part ships without its tests. At a minimum:

- **Core (Catch2)**: for each action, whether it is reversible or not, following the single rule.
  - Dice, Griffin, Zeus's card and retreat are irreversible.
  - Chimera reshuffle and Sphinx are reversible.
  - A Chimera copying an irreversible card, for example the Griffin: irreversible.
  - A battle opened by Pegasus is irreversible from the first dice roll.
- **Server (pytest)**:
  - Undoing an action gives back exactly the state from before, compared field by field: each
    player's view and the full state.
  - Several undos in a row go back in reverse order. `Recommencer le tour` gives
    the same state as N undos.
  - Undo is refused:
    - during bidding;
    - after an irreversible action, for the actions before it;
    - after moving on to the next god;
    - by a player other than the one playing;
    - when there is nothing to undo.
  - The stack is empty after a game is resumed.
- **Log**: a game with undos, replayed from its log, gives the same final state
  and the same events. The undone moves and the undo lines appear in it with all
  their fields.
- **Randomness**: after an undo, dice and cards already revealed never change. A
  redone hidden reshuffle may differ, without the player seeing anything of it.
- **Protocol**: `TurnRewound` and the undo request message, encoded and decoded on both
  sides (tests on both sides, like the other messages).
- **Client**:
  - on receipt of `TurnRewound`, the selection, animations and hints are cleared;
  - the toast is added to the history;
  - the undone announcements are grayed out.
- **Random game (fuzz)**: games played by bots that undo at random.
  - After each undo, the state must be identical to the save.
  - The games must finish and replay from their log.
- **Bots**: `netbot` keeps playing correctly after a `TurnRewound` received from another
  player.

## Side points

- New client → server message to request an undo (and `Recommencer le tour`):
  added on both sides, in `docs/protocol.md`, with a test.
- `netbot` must accept a `TurnRewound` without doing any itself: it starts again from the received state.
  Tell the bots session.
- The engine (`core/`) must say whether the last action was irreversible, so that the server knows
  when to clear the stack; rule described in `docs/rules.md` and tested (Catch2).
