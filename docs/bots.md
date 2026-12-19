# Bots and arena

The bots live in `bots/` (C++23, on top of the rules core: `legal_actions`, `apply`) and
depend on neither the network nor Python. Plan and reasons: `docs/adr/0003-coeur-cpp.md`.

## The arena

    cmake -S core -B build-core -G "Visual Studio 17 2022"
    cmake --build build-core --config Release --target iraklia-arena
    build-core\bin\Release\iraklia-arena.exe --games 2000 --players 4 --bots heuristic,random

Options: `--games`, `--players` (2 to 5), `--bots a,b,…`, `--seed`, `--threads`, `--max-actions`.
The listed bots rotate across seats from one game to the next (seat *i*, game *g*: bot
*(i + g)* modulo the list), so that seating favors no one. A game depends only on its
seed (`seed + game number`): the result does not change with the number of threads. The game's
randomness (dice, draw pile) and the bots' randomness are two separate streams.

The output gives the win rate per bot (a tied win is shared) and per seat, the
speed (≈ 10,000 games/s with 2–4 players on 16 threads), and the exit code is 1 if a bot
played a rejected move.

## Bots

- `random`: a random legal move, passing in only 7% of cases (otherwise it
  almost always ends its turn without doing anything).
- `heuristic`: for each legal move, plays it on a copy of the state (dice rolled at random, the
  same for all compared moves) and keeps the one that improves `advantage` the most (the player's
  score minus the average of the others). It ends its turn when no move improves the position anymore.
  Offerings (see below) and battles (stand firm, or retreat when
  outnumbered) have their own rule.

- `beam` (or `beam:WIDTH:DEPTH`, 6 and 6 by default): beam search over the turn. It
  explores sequences of its own actions (at most DEPTH, keeping the WIDTH best
  distinct positions at each step), judges each position by `advantage` and plays the first
  action of the best sequence; the search is redone at every action. Dice are rolled with
  the same seed for all compared moves. Offerings and battles follow the rule of
  `heuristic`. It does not look at the opponents' turns yet.

## Weight tuning (`iraklia-tune`)

    build-core\bin\Release\iraklia-tune.exe --generations 120 --population 32 --games 500 --out poids.json
    build-core\bin\Release\iraklia-arena.exe --bots heuristic@poids.json,heuristic

Evolution strategy: in each generation, `population` variants of the mean weights (multiplicative
mutation, decreasing `sigma`) each play `games` games (2 to 5 players in turn,
rotating seats) against copies of the mean weights; the best quarters form the new
mean. All variants of a generation play the same seeds. At the end, the mean is
validated on other seeds against the original weights. `--start` resumes from a file,
`--beam-depth P` tunes for the beam search bot rather than the one-move bot. The
Metropolis (100) sets the scale and is not tuned.

A bot takes its weights from a file with `@`: `heuristic@file.json`, `beam:6:6@file.json`.
`bots/weights/tuned-v1.json` is the result of one session (120 generations of 32 variants, 500
games: 408 s on 16 threads).

- `look` (or `beam:WIDTH:DEPTH:FINALISTS`, 6, 6 and 6): like `beam`, but the FINALISTS
  best sequence endings are played out until its next turn: it ends its turn, the
  opponents play with the heuristic (offerings included, its own too), then it judges the
  position at that point. All endings are compared at the same point in the game, which also fixes
  the comparison gap between "end one's turn" (which changes the round) and the other moves.

## Offerings (`offerings.hpp`)

Each bid is scored: **chance of keeping the god × value of the god − gold paid**. A god's value
is what it enables this round:

- a **Metropolis** (the missing 4th building type, the 4th Philosopher with Athena), and much
  more if it wins the game;
- a missing building type, recruits (fleets for Poseidon, troops for Ares, a Priest for
  Zeus, a Philosopher for Athena), Apollo's income (4 gold with a single island, prosperity for
  the first);
- Zeus: a **key creature** on the track (Pegasus, Cyclops, Pan, Chimera) within reach of our gold;
- **the game phase**: Poseidon and Ares are worth more early, Zeus and Athena later (`early`,
  `late`), Poseidon less with high income (`rich`);
- **denial**: what the god would enable for an opponent (a Metropolis, victory) counts
  for a `denial` share of its value.

These criteria come from the play principles given by the user (see the project memory):
the best god balances its cost, the opportunities it creates and what it denies the others.
`smart_bids = 0` restores the old rule (fixed value per god) for comparison.

## Evaluation (`evaluation.hpp`)

A score per player: Metropolises, building types owned (4 = a Metropolis), Philosophers,
islands, income, gold (capped), troops, fleets, Priests; a win adds 1000. The weights are
handwritten: the next step is to tune them by self-play, then replace them with a
network trained on arena games.

## First measurements (seeds 1 to 2000)

| players | heuristic vs random | games/s |
|---|---|---|
| 2 | 95.8% (random 4.2%) | ≈ 9,300 |
| 3 | 50.7% (random 16%) | ≈ 9,400 |
| 4 | 49.5% (random 0.5%) | ≈ 6,200 |
| 5 | 39.8% (random 0.2%) | ≈ 4,200 |

(A single heuristic against 1, 2, 3 or 4 random bots: the rate is that of all heuristic
seats; with 3 players the heuristic seat wins 50.7% of games over 3,000 seats.)

A game between heuristics lasts ≈ 11 rounds versus ≈ 23 for random bots. Between heuristics,
seats are not balanced with 4 players (≈ 24%, 20%, 25%, 31%): to be checked later,
with more games, before concluding there is a bias from the board or the offering order.

### Beam search vs the one-move heuristic (2000 games)

| bot | players | wins | games/s |
|---|---|---|---|
| `beam:3:3` | 2 | 53.8% | ≈ 2,150 |
| `beam` (6, 6) | 2 | 61.4% | ≈ 720 |
| `beam:12:10` | 2 | 64.8% | ≈ 310 |
| `beam` (2 seats) vs `heuristic` (2 seats) | 4 | 31.9% vs 18.1% per seat | ≈ 320 |

Searching wider and deeper helps, with diminishing returns: the ceiling is mostly
that of the evaluation, which the next steps replace.

### Tuned weights (`tuned-v1.json`) vs the original weights (4000 games)

| players | `heuristic@tuned-v1` | `heuristic` (original) |
|---|---|---|
| 2 | 61.3% | 38.7% |
| 3 | 40.5% per seat | 26.1% per seat |
| 4 | 31.6% per seat | 18.4% per seat |
| 5 | 25.5% per seat | 14.5% per seat |

Training only saw 2 and 4 players: the gain carries over to 3 and 5. With these weights,
beam search still beats the one-move heuristic (58% with 2 players, 2000 games), but by
less than when the weights were bad (61%): part of what it brought was
making up for a bad evaluation. Against random with 4 players: 49.9% of games for the tuned heuristic (random: 0.1%).

What the weights say: income and isolated buildings count much less than
written by hand (income 5 → 2.6; building 3 → 0.6), Philosophers (5 → 8.7), troops (2 → 5.2) and
gold (1 → 1.8) count more. To be read with caution: the tuning seems to prefer armies and
Philosophers over the economy, to reach 2 Metropolises quickly.

### Simulating opponent turns (`tuned-v1` weights, 2-player games, alternating seats)

| bot | against | wins | games/s |
|---|---|---|---|
| `look` (6, 6, 6) | `beam` | 52.8% (1000 games) | ≈ 300 |
| `look` (6, 6, 6) | `heuristic` | 59.6% (1000 games) | ≈ 300 |
| `beam:6:6:3` | `beam` | 50.7% (1500) | ≈ 330 |
| `beam:6:6:15` | `beam` | 53.1% (1500) | ≈ 250 |
| `beam:10:8:15` | `beam` | 52.4% (1500) | ≈ 190 |

With 4 players (2 `look`, 2 `beam`): 26.9% vs 23.1% per seat. The gain is small (around
3 points, just above the noise at 1000–1500 games): predicting the heuristic's replies
teaches little as long as the position evaluation stays linear and poorly informed. That
is the argument for what comes next: a learned evaluation gives the search something to exploit.

## Contextual offerings and weights v2, v3

Contextual bids, with the `tuned-v1` weights (4000 games): **68.7%** against the old
bids with 2 players, 27.9% vs 22.1% per seat with 4 players; games last longer
(≈ 15 rounds instead of 11 with 2 players). The bids were then tuned along with the rest:

- `tuned-v2.json` (100 generations, 2 and 4 players only): 87% against v1 with 2 players, but it
  **loses with 3 players** (27% vs 39% per seat): overfitting to the two trained formats.
- `tuned-v3.json` (100 generations, 2 to 5 players, starting from v2, 522 s): the best compromise.

| players | v3 vs v1 | v3 vs v2 |
|---|---|---|
| 2 | 78.5% | 30.0% (v2 better) |
| 3 | 33.2% per seat (even) | 50.0% per seat |
| 4 | 33.1% per seat | 30.7% per seat |
| 5 | 32.1% per seat | 21.8% per seat |

What the tuning changed: **income weighs much more** (2.6 → 10.3; 13.4 in v2),
Philosophers a bit less (8.7 → 3.4), denial of opponents went up to 0.79 (v2: 0.96). That
fits the principle "economy first, block the others second". The default
`Weights` remain the handwritten ones; to play the best bot, use
`heuristic@bots/weights/tuned-v3.json` (or `look@…`).

### To watch

- **Unbalanced seats: it is the starting position, not the turn order.** Between identical bots
  (v3, 6000 games with 4 players), wins go 21%, 16%, 26% and 37% depending on the seat. By
  swapping seats 1↔4 and 2↔3 in a copy of the map (starting islands, fleets and armies),
  the advantage follows the position: 37%, 25%, 17% and 21%. So the flaw is neither in the rules
  nor in the offering order (random in the 1st round): some starting positions are worth
  more than others. All starts have 2 gold of income, but some get it from islands alone
  (a 2-cornucopia on a one-hex island), others from an island and a sea cornucopia under a fleet:
  the latter income is coveted. Measured over 200 games (v3, 4 players): the bots leave
  their sea cornucopia of their own accord only 93 times; opponents take 1,769 of them (fleet
  moves 451, Polyphemus 302, fleets recruited on the hex 289, Siren 257, Kraken 251, Chimera
  129, Zephyr 85). This is the "classic" from `docs/strategy.md`: Poseidon early to take the
  others' sea cornucopias. It is consistent with the physical
  game, where placement gives an advantage; with 2, 3, 4 and 5 players, the positions that win
  more are always those whose income all comes from islands. The arena's per-seat rates are
  therefore per-position rates; bot comparisons, on the other hand, are made with rotating seats.
- A bot that knows the threat is still a bot: the measurements are bots against bots, not against a human.

## Where we are, and what's next

Done: arena, `random` / `heuristic` / `beam` / `look` bots, evaluation tuned by self-play
(`tuned-v3.json`), contextual offerings. The play principles that guide them are in
`docs/strategy.md`. No test against a human so far.

Still to do, in the order I recommend:

1. **Military threats**: first attempt on the `bots-menaces` branch (uncertain gain, see the
   end of `docs/bots.md` on that branch). Defend one's sea cornucopias (bots almost never leave them
   of their own accord, but get them taken) and take the others' with
   Poseidon early in the game (classic).
2. **Multiple paths to victory**: reward having several open, and the
   threat of an opponent winning in one turn (Athena: 2 Philosophers + 3 buildings).
3. **Play against a bot** with the existing client (no bot is plugged into the server yet;
   `server/src/iraklia/bot.py` is the old Python robot).
4. **Neural network evaluation**, trained on the GPU from arena games
   (C++ plays and records, PyTorch trains, C++ evaluates the exported network). To do once
   the training games look like real games.
5. Redo the tuning (`iraklia-tune`) after each change to the evaluation, on all 4
   formats (2 to 5 players), and check against previous versions (`tuned-v1/2/3`).
