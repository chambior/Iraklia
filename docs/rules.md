# Rules implemented by Iraklia

Reference for the game engine (base game, 2 to 5 players). Written in our own words from the
rulebook and the summary sheet; when in doubt on a point, the physical game is
authoritative. Points to check are gathered at the end of the document (**Open questions**).
The expansions (Hades, Titans, Monuments) will come in separate documents.

The names below ("gold", "troop", "fleet"...) are the ones used in the code.

## 1. Goal of the game

Own **2 Metropolises at the end of a round** (3 with 2 players). If several players manage it in
the same round, the one with the most gold wins. The game is never stopped mid-round.

## 2. Components

- **Gold** (gold pieces): secret; each player starts with 5.
- Per player: 8 fleets, 8 troops, 3 territory markers, 1 or 2 Offering tokens.
- **Board**: sea hexes and islands. An island counts as **a single hex** whatever its
  size: a Port acts on every sea bordering it, a troop protects the whole island.
  Each island has one numbered building slot per hex; the Metropolis overwrites slots
  1 and 2 (only slot 1 on a one-hex island).
- **Income**: prosperity markers on islands (some have them from the start, Apollo
  adds more) and on some "maritime trade" sea hexes.
- Cards: 17 creatures (see §6), 18 Priests, 17 Philosophers (author's edition; v1.0.0
  of the engine had 16 Priests and unlimited Philosophers, see `Material` in
  `core/include/iraklia/board.hpp`). No card left to take: "no more Priests / Philosophers".
  4 God tiles: Poseidon, Ares,
  Zeus, Athena, plus Apollo who has a fixed place.
- Buildings: Port, Fortress, Temple, University (10 of each), 10 Metropolises.
- Special dice: one per combatant and per assault (see **Open questions**).

### Setup

Each player places 2 fleets and 2 troops according to the map (so 2 starting islands, 2 gold of income).
Since 1.0.9, the map's starting positions are drawn at random among the seats (`shuffle_starts`): the seat
now only sets the colour and the order of arrival in the lobby.
The Offering tokens are shuffled at random to set the order of the first round. Creature cards are
shuffled into a draw pile.

## 3. Course of a round

1. **Creature track** — 3 slots (cost 4, 3, 2 gold). The creature at 2 gold is discarded if
   it was not used. The others slide to the right and the track is refilled from the draw pile (reshuffled
   with the discard pile when empty), from the cheapest free slot to the most expensive: the
   last card of the draw pile goes cheaper than the first one drawn after the reshuffle (since
   1.0.8; before, refilling started from the 4-gold slot). In round 1 only one card is placed (at 4 gold); in round 2
   one card is placed on the freed slot if the first was taken, otherwise two cards (4 and 3 gold).
2. **God track** — the 4 gods are shuffled and lined up. With 4 players the 4th is face down
   and will open the next round (the other three are shuffled). With 3 players the first 2 are
   visible and the other 2 hidden; they play the next round, then two pairs are removed at random.
3. **Income** — each player receives 1 gold per prosperity marker they control.
4. **Offerings** (bidding) — see §4.
5. **Actions** — the gods act in track order (§5). After playing, the player places
   their Offering token on the highest-numbered free space of the turn order track.
   The last player to act therefore opens the bidding in the next round.
6. **End of round** — if at least one player has 2 Metropolises, the game is over.

## 4. Offerings

In turn order, each player places their Offering token on a god with a bid. A god
grants its favours only to the highest bid.

- Outbidding on a taken god requires a strictly higher bid. The displaced player takes back their
  token and must **immediately** bid on **another** god, which may displace a third one,
  and so on. The whole chain is resolved before the next player plays.
- Bid > 10: territory marker on "+10", the Offering token gives the rest (13 = +10 and 3).
  **No maximum bid** (official rule, confirmed by the author): above 20, the marker
  counts as many tens as needed (35 = +30 and 5). A cap is a variant (§8).
- **Apollo is free** and several players may take him (space 1, then 2, etc.).
- **Bidding more than you can pay is forbidden** (it would be checkable at the end).
- When everyone is placed, each player pays their bid, **reduced by 1 gold per Priest**, never
  below 1 gold (except Apollo, who is free).
- **With 2 players** (rulebook p. 6): each has 2 Offering tokens; the 4 tokens are shuffled into
  the turn order; play as with 4 players (3 visible gods, the 4th face down and first in the
  next round). A player may displace their own token. They must be able to pay **the total** of
  their offerings; each Priest saves 1 gold on that total, and each offering costs at least 1 gold
  (two offerings: at least 2 gold, even with many Priests). Sources (research of 14/12/2026):
  2009 French rules p. 6 (« Un Prêtre permet d'économiser 1PO sur la totalité des offrandes »),
  BoardGameGeek FAQ reviewed by the author, read in its Italian translation (« si deve pagare almeno
  1 GP per offerta »). The English rules ("save 1 GP on each offering") are a misleading translation. Each token on Apollo brings its income, but only the
  first Apollo token of the round places the prosperity marker. The game ends at
  **3 Metropolises** instead of 2.

## 5. God actions

The winner of a god performs their actions **in any order**, alternating them at will,
then passes. Possible actions: summon creatures, recruit, build, special action.

| God | Recruit | Build | Special action |
|---|---|---|---|
| **Poseidon** | 1 free fleet; the 2nd costs 1, the 3rd 2, the 4th 3 gold (max 4 per turn, 8 in play) | Port | 1 gold: move fleets (max 3 hexes) |
| **Ares** | 1 free troop; 2nd: 2, 3rd: 3, 4th: 4 gold (max 4 per turn, 8 in play) | Fortress | 1 gold: move troops from one island to another |
| **Zeus** | 1 free Priest; 1 more for 4 gold | Temple | 1 gold: discard a visible creature and replace it from the draw pile |
| **Athena** | 1 free Philosopher; 1 more for 4 gold | University | — |
| **Apollo** | — | — | income (see below) |

- Building costs **2 gold** per building (several of the same type allowed, even on one island).
- The special actions of Poseidon, Ares and Zeus can be repeated as long as you can pay.
- New fleet: on a sea hex adjacent to one of the player's islands, empty, occupied by their fleets,
  or **occupied by an opponent**: all fleets recruited in the action then arrive
  together on that hex (a single hex per action) and attack it (sea battle). New troop: on one of the player's islands.
- **Apollo**: no other action than this one. He plays last. He gives 1 gold if the player has
  several islands, **4 gold if they have only one**. The **first** Apollo player of the round also places
  a prosperity marker on an island of their choice (+1 gold per round, permanent, stackable).

**Turn undo** (online play aid, not a rulebook rule; design:
[annulation.md](annulation.md)). During a god's turn, the player can undo their moves one by
one, never during the bidding nor after passing to the next god. The core classifies each move
(`undo_step`, `core/include/iraklia/undo.hpp`):

- **irreversible** if it revealed information or made another player decide: any battle (dice),
  the Griffin (the target's gold), even when copied by the Chimera, the card turned over by Zeus, and any decision
  by another player (retreat or `Stand`) or any move played mid-battle;
- **end of turn** if it passed to the next god (or ended the round, or the game);
- **reversible** otherwise, including the Chimera's reshuffle (a player's view only gives the number
  of cards in the draw pile) and the Sphinx.

You never go back before the last irreversible move. Randomness is not saved: a hidden reshuffle
redone after an undo may differ, which gives the player nothing since they do not see it.

### Effects of buildings and cards

- **Port**: +1 to the defender's die in sea battles on the seas next to the island, per Port.
- **Fortress**: +1 to the defender's die in battles on the island, per Fortress.
- **Temple**: −1 gold on creature purchases, once per Temple and per round; **minimum 1 gold** per
  creature, whatever the number of Temples. Counted per player (1.0.4): x reductions used this
  round, y Temples owned (Metropolises included), max(y − x, 0) reductions available.
  - x goes back to 0 at the start of each round. With 2 players, a Temple therefore does not serve both
    gods of the same player.
  - Gaining a Temple (island taken, building, Cyclops): y + 1. A captured Temple "recharges" for
    its new owner (FAQ reviewed by the author).
  - Losing a Temple (island taken by someone else, Giant, Cyclops, Metropolis placed on top of it): y − 1 and
    x − 1 (never below 0), to keep the reduction of one's other Temples.
  - The only exception: converting the 4 buildings into a Metropolis. The Metropolis replaces the Temple,
    x and y do not change: no recharge (FAQ reviewed by the author).
- **University**: no power, but it counts towards the Metropolis.
- **Priest**: see §4. **Philosopher**: the 4th is discarded immediately in exchange for a Metropolis.

### Movement

- **Fleets (Poseidon)**: fleets from the same hex leave together, advance at most 3 hexes,
  and may pick up or leave fleets along the way. Entering a hex occupied by an enemy fleet
  **ends the movement** and starts a sea battle. (Pathfinding: `reachable_in`, breadth-first search.)
- **Troops (Ares)**: all or part of the troops of an island to another island **connected by a
  chain of fleets of their colour** (`army_destinations`).
  - Landing on an island without enemy troops: it is taken without a battle, **even with a
    Fortress**.
  - If the starting island is left entirely, a territory marker is placed on it: it stays ours
    as long as nobody lands there (an owned island never becomes neutral again).
  - **Last island**: a player's last island cannot be attacked, unless the attacker has, right after the
    conquest, the number of Metropolises needed to win (2, or 3 with 2 players): their own, the one on the
    targeted island, and the one owed to them if the conquest gives them all 4 building types, provided they have
    an island without a Metropolis to receive it (1.0.4; before, this last one was forgotten). Since
    1.0.4, it must also be proven that the game necessarily ends at the end of the round, whatever
    the players still to play do (certificate, `core/src/last_island.cpp`), checked on landing,
    before the battle. If the proof only holds with an empty creature track, the conquest is allowed
    provided the attacker can buy all the remaining creatures (purchase plan): they then
    cannot do anything else first (`pending_clear_track`). Until the end of their turn, any action
    of the attacker that would break the proof is refused, and so is any action that would open a new battle
    (to be safe). Specification: `docs/derniere-ile.md`.

### Battle

Assaults repeat until only one side is left:
1. Each side rolls a die and adds its number of engaged troops (or fleets), plus the
   Fortress bonus (defender on the island) or Port bonus (defender on a neighbouring sea).
2. The **lower total loses one unit** (returned to its reserve). On a tie, **both** lose one.
3. If units remain on both sides, the **defender** may retreat, otherwise the attacker
   may, otherwise a new assault.
   - Land retreat: to one of the player's islands connected by their fleets to the battle island.
   - Sea retreat: to an adjacent sea hex that is empty or controlled by them.
   - With no valid destination, retreat is impossible.
4. The winner controls the island or sea, and **gains all the buildings** of the island.

In the engine (`combat.py`): the first assault is played as soon as the move enters the
opponent's position. Then each player who can fall back is asked (defender first) for
`Retreat(player, to)` or `Stand(player)`; if nobody can, the assaults follow one another. A
Metropolis counts as a Fortress (land) and as a Port (sea). While a battle is open,
no other action is accepted.

If both sides wipe each other out on an island, the defender keeps it (marker in their colour): it
still brings income and its buildings work, but it has no defence until they recruit.

### Metropolises

Ways to get one:
- **Economic**: the 4 building types (even spread over several islands) are removed and
  replaced by a Metropolis on one of the player's islands: it overwrites slots 1 and 2 of
  that island (the buildings that stood there disappear). If the player has several buildings
  of the same type, **they choose** which one to remove.
- **Intellectual**: 4 Philosophers discarded in exchange for a Metropolis, same slot rules; if
  they have only one island and it already holds a Metropolis, the Philosophers are simply lost.
- **Conquering the 4 types**: a player who takes an island (landing without a battle, battle won,
  including by the defender's retreat, Pegasus...) and thereby owns the 4 building types across
  all their islands immediately founds a Metropolis, exactly as by the economic way:
  they choose the Metropolis island and, if they have several buildings of the same type, which ones to remove
  (rule confirmed by the game's author).
- **Conquest**: taking an island that holds one.

A Metropolis combines the effects of all the buildings.

In the engine (`engine.cpp`): `Build` and the Cyclops found the Metropolis in the same action
(`finish_buildings`, fields `metropolis_island` and `remove`). For conquest, the check is
generic: after **any** successful action, if no battle is open and a player who
has just taken an island during that action (its owner changed) owns the 4 types,
`State::pending_metropolis` receives their number (`arm_pending_metropolis`). A battle that ends
with `Retreat` or `Stand` therefore arms the Metropolis at that moment. A prepared position where a player
would already have the 4 types without a conquest (frozen traces in `core/tests/data`) arms nothing. While it
is armed, only `FoundMetropolis(player, metropolis_island, remove)` from that player is accepted
(error `metropolis_pending` for any other action, like the battle lock); it reuses
`finish_buildings`, emits `MetropolisCreated` and disarms. If all their islands already have a Metropolis,
the 4 buildings are removed without a new Metropolis (as for `Build`).

## 6. Mythological creatures

Summoning a creature: pay the price of its slot (4, 3 or 2 gold, minus Temples), take the
card and **apply the effect immediately**; it then goes to the discard pile (nothing is kept in
hand). The winner of a god may summon several; the last players of the round risk
finding none left. Apollo does not allow summoning.

**Mandatory effect** (FAQ reviewed by the author, 1.0.4 rules, `mandatory_effects`): you may buy a
creature whose effect is impossible, it then does nothing (`NoEffect`); but if the effect is
possible, it is **mandatory**, even against yourself. Only the Sphinx and the Zephyr are optional (0
units sold back, 0 steps), as well as the Kraken's paid movement. The Harpy may remove one of your
own troops, the Giant destroy one of your own buildings. The Chimera must take a card from the
discard pile if it is not empty, but may choose a card whose effect is impossible. Card-by-card
details: `docs/derniere-ile.md` §6.3. Before 1.0.4: purchase refused without a target, Sphinx and Zephyr with at
least one piece or one step, Harpy on an enemy troop only.

### Instant effects

| Creature | Effect |
|---|---|
| **Siren** | Removes an **isolated** enemy fleet from the board and replaces it with one of ours (if the reserve is empty, one is taken back from elsewhere on the board). |
| **Pegasus** | Moves all or part of the troops of an island to another, **without a chain of fleets**; the only way to invade without Ares. |
| **Giant** | Destroys a building (not a Metropolis). |
| **Chimera** | Takes the card of your choice from the discard pile and applies it, then reshuffles discard and draw piles. |
| **Cyclops** | Replaces one of our buildings with another type; if we then have 4 different types, Metropolis. |
| **Sphinx** | "Sells back" fleets, troops, Priests, Philosophers at **2 gold each** (tokens to the reserve, cards to the draw pile). |
| **Harpy** | Removes a troop from the board (returned to its owner). |
| **Griffin** | Steals half (rounded down) of a player's gold, who must **show their fortune** to everyone. |
| **The Graeae** | Collects income again, as at the start of the round. |
| **Pan** (`satyr`) | Steals a Philosopher from the player of your choice. |
| **Dryad** | Steals a Priest from the player of your choice. |
| **Zephyr** (`sylph`) | **10 one-hex steps in total**, shared freely among our fleets (details in §7); the only way to move one's fleets without Poseidon. |

In the engine (`creatures.py`): `BuyCreature(player, slot, effect)` where `effect` is the
creature's own parameter class (target, island, slot...). The **Temple reduction** (−1 gold per
Temple, Metropolis included) is spread over the round's purchases (§5, Temple), never below 1 gold per
creature. Zeus can also pay for `ReplaceCreature` (1 gold). The Chimera reshuffles draw and discard piles,
itself included. 
### Creatures with a figurine (lasting effect)

Five creatures have a figurine because their effect stays on the board. Four (Minotaur, Medusa,
Chiron, Polyphemus) follow the same rule: the figurine is placed on the island of your choice, the effect lasts
as long as it is there, until the start of our next turn, and the card is only discarded when we
play our god's actions in the next round. **Two figurines on the same island cancel out**: cards
discarded, figurines removed. The Kraken is the exception (see below).

| Creature | Effect |
|---|---|
| **Minotaur** | Counts as 2 troops to protect the island, never retreats. In battle, the defender's troops are eliminated first; when only the Minotaur remains, it is eliminated if the defender loses one more assault. |
| **Medusa** | The island's troops cannot be moved (you may land there). |
| **Chiron** | Protects the island against Pegasus, Giant and Harpy: none of them can target its troops or buildings. |
| **Polyphemus** | Fleets adjacent to the island are pushed back one hex, no fleet can land there. The player who played it moves them in the order and direction of their choice; two fleets of different colours do not share a hex; an impossible move destroys the fleet. |
| **Kraken** | Is placed on a sea hex: the fleets there are destroyed (tokens returned). For each extra gold, it advances one hex, destroying the fleets it meets. It then stays on its hex, which no fleet may enter until it is played again; the next player who summons it can make it dive and reappear wherever they want. |

In the engine (`core/src/engine.cpp`, `end_turn`): an island figurine leaves the board at the **start
of its owner's next turn** (card discarded). **With 2 players**, where each plays twice per
round, it is their **first turn of the next round** (official play aid): their second turn of the same
round does not remove it. The 1.0.2 and earlier rules removed it on each of its owner's turns
(kept to replay old games: `Rules::figurines_until_first_turn`). Chosen interpretations, to check on the physical game:
- **Minotaur**: 2 defending troops for its owner on the island, even without troops; the real
  troops are lost first, then the Minotaur all at once; the defender does not retreat.
- **Medusa**: the island's troops can neither leave nor retreat; you may land there.
- **Chiron**: Pegasus (destination island), Giant and Harpy cannot target this island.
- **Polyphemus**: no fleet stops on a hex next to the island (move, drop-off,
  recruitment) or **crosses** it (Legendary Edition: "No Fleet may occupy or move through these
  Sea Areas"; the base rulebook only says "no fleet can land" and does not mention crossing).
  Variant: cross without stopping (literal reading of the base game, rules 1.0.2 and earlier). The
  pushed-back fleets go to a neighbouring hex off the shore; a hex occupied by another
  colour is excluded; destruction only if no hex fits.
- **Kraken**: 1 gold per hex of advance on top of the price; it also destroys your own fleets;
  no fleet may enter the hex it occupies.

## 7. Settled points and open questions

Confirmed on the physical game:
- **Slots**: one building slot per island hex, numbered. Slots 1 and 2 are
  the ones the Metropolis **overwrites** (only slot 1 on a one-hex island). The player chooses the slot
  when building; nothing is chosen afterwards (in the code: slots 0 and 1).
- **17 creatures** in the base game (no useful extra card).
- **Dice**: faces `0, 1, 1, 2, 2, 3`.
- **Kraken**: its card is discarded immediately; only the figurine stays at sea.
- **Siren**: "isolated fleet" = that player's only fleet on its hex.
- **Apollo**: income of 1 gold (several islands) or 4 gold (a single island).
- **Chimera**: it does reshuffle draw and discard piles after use (checked after the game of
  11/12/2026, where the reshuffles before the draw pile ran out all came from it).
- **Fleets**: along the way, a move can **leave and pick up** fleets (`FleetStep.drop`,
  `FleetStep.pickup`).
- **Zephyr**: "The Sylph gives ten moves in total, and you can spend them on any of your fleets in
  any order. […] Moving every fleet on one sea space to an adjacent one counts as a single move,
  however many ships it holds. The Sylph moves fleets only, never troops." (players' consensus,
  RulesPal / BoardGameGeek, adopted by the author). A step takes as many ships as you want from one
  sea hex to a neighbouring one; you do not have to take the whole fleet, and a ship already moved
  may move again. So there is no "pick-up" or "drop-off" as with Poseidon: you chain
  steps. The rulebook says that "creature powers must be used immediately": the
  10 steps are played in one go (no Ares in between). Entering an enemy fleet's hex opens a sea
  battle, which can only be the **last** step. The Kraken blocks its hex, and so does a
  Polyphemus's shore (see above).

Open points, settled from the official texts (`docs/private/regles/`, card summaries):
- **Last island**: the rulebook says "unless the attacker proves they can win the game by
  succeeding in the conquest"; the Metropolis is only an example. Only the number of Metropolises wins
  the game: the engine (`check_last_island`) counts the conqueror's Metropolises right after the conquest
  (§5). The proof that the game then ends at the end of the round is described in `docs/derniere-ile.md`.
- **Medusa**: "the island's troops cannot be moved, but troops can be moved there".
  A retreat is a move: it is therefore forbidden to the island's troops (current behaviour).
- **Polyphemus**: adjacent fleets are pushed back one hex, by the player who plays the card,
  in the order and direction of their choice; two colours do not share a hex; an impossible
  move destroys the fleet; no fleet lands while it is there (current behaviour).
- **Kraken**: "every fleet it meets is destroyed", regardless of colour: your own
  fleets included (current behaviour).
- **Apollo with 2 players**: each Apollo token brings its income (it is a separate action
  turn); only one prosperity marker per round. The rulebook does not cover a player
  who would put both tokens on Apollo: we leave it allowed. To confirm on the physical game.
- **Priests with 2 players**: reduction on the total, 1 gold minimum per offering (§4; confirmed by the FAQ
  reviewed by the author). The Legendary Edition drops this minimum and no longer has each player make two offerings
  (two factions per player): a different rule, not followed here.
- **2/3/4-player boards**: reconstructed from the rulebook's maps (see `docs/board.md`).

## 8. Variants

Chosen when creating a lobby (`Connexion` panel, `Variantes` section); the lobby announces them to
each player and the game log records them. They are, for the most part, the rules we have
read differently across versions. In the code: `Rules` (`core/include/iraklia/board.hpp`), in JSON
through `rules_to_json` / `rules_from_json` (`"version"`: `"1.0.9"`, or `"1.0.0"` / `"1.0.2"` / `"1.0.3"` /
`"1.0.4"` / `"1.0.8"` for the rules of those versions; unknown field or out-of-range value: refused).

| Variant | JSON field | Default (official) | Variant |
|---|---|---|---|
| Offering cap | `bid_cap` | `0`: none | `20` (our versions 1.0.0 to 1.0.2), `25` (Legendary Edition), `10` (2-player house rule) |
| Components | `priests`, `philosophers` | `0`, `0`: unlimited (since 1.0.9) | `18`, `17` (author's edition; default from 1.0.1 to 1.0.8), `16`, `0` (1.0.0) |
| Zephyr in a single move | `zephyr_jump` | `false`: 10 one-hex steps (§7) | all or part of a fleet, a single move of up to 10 hexes; shortest path checked by the engine (no Kraken, no enemy fleet crossed, no Polyphemus shore; ending on an enemy fleet opens a battle) |
| Chimera reshuffle | `chimera_reshuffle` | `true` | `false`: the copied card and the Chimera go to the discard pile; the draw pile is only reshuffled when empty |
| Ship pick-up | `fleet_pickup` | `true` | `false`: along the way, a fleet may leave ships but not pick any up |
| Polyphemus shore | `polyphemus_blocks_passage` | `true`: impassable (Legendary Edition) | `false`: it can be crossed without stopping (literal reading of the base game; 1.0.2 and earlier) |
| Figurines on the same island | `figurines_coexist` | `false`: they cancel out, both cards go to the discard pile (rulebook) | `true`: both stay, each with its effect (1.0.4) |

Rule fixes, not variants: `figurines_until_first_turn` (figurines with 2 players, §6) and
`temple_once_per_cycle` (Temple reduction per round rather than per action turn, 1.0.4) and
`last_island_proof` (last island: Metropolis owed for the 4 types is counted, 1.0.4) and
`mandatory_effects` (mandatory creature effects, purchase with no effect, §6; 1.0.4) and
`refill_cheapest_first` (creature track refilled from cheapest to most expensive, §3; 1.0.8) and
`shuffle_starts` (map starting positions drawn at random among the seats, §2; 1.0.9), set
only by the rules version, to replay old games.

Still settled without a variant, for lack of a text that calls them into question (§7): the 1-gold minimum per
offering with 2 players with Priests, two tokens on Apollo with 2 players, retreat forbidden under
Medusa, the Kraken also destroying our own fleets.

## 9. For the expansions

Hades (modules: heroes, magic items, extra creatures and priestesses), Titans (up to 6
players, new board) and Monuments mostly change **data** (cards, gods, boards) and
add a few actions. The engine must therefore:
- declare creatures, gods and buildings as data rather than hard-coded logic;
- allow new action types to be added without changing the round;
- parametrize the number of players, the board size and the victory condition.
