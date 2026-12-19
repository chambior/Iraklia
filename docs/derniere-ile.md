# Attacking a player's last island (1.0.4 specification)

Status: implemented in 1.0.4 (`core/src/last_island.cpp`, `check_last_island` and `apply` in
`core/src/engine.cpp`, tests `core/tests/test_last_island.cpp`), under the rule fix
`Rules::last_island_proof`. Deviations decided by the user during implementation:
- after the conquest, until the end of their turn, any action of the attacker that would open a new
  battle is refused (to be safe: a sea battle would let them push enemy fleets back,
  which the proof does not track); this replaces the "second conquest" of §7;
- the client asks for confirmation before the attack: the game will end, not necessarily in the
  attacker's favour, purchases may be forced on them, and they will not be able to fight again this turn.
Not done yet: the detailed reasons of §8 in the protocol (the engine computes them; the refusal
keeps the generic `last_island` message).

## 1. The rule

The rulebook says: a player's last island cannot be attacked, "unless the attacker proves they can
win the game by succeeding in the conquest". Our reading, with no variant:

> A player's last island may be taken only if, right after the conquest:
> 1. the attacker has the number of Metropolises needed to win (2, or 3 with 2 players);
> 2. **and** the game necessarily ends at the end of this round, whatever the players still to
>    play do, even with unlimited means.

We prove that the game **ends**, not that the attacker wins: if another player takes a
Metropolis from them and reaches the count themselves, the proof holds (they win, or the gold tiebreak applies).
A player is never eliminated unless the attacker has the count at the moment of the conquest.

**The rule is the same whatever the number of players**, with no special case for 2 players:
only T changes, since it is the game's victory condition. No variant.

The proof is **conservative**: the engine applies the reasoning of this document. If it does not prove
the end of the game, the attack is refused, even if a finer analysis would have allowed it
(example: the Cyclops bought after the conquest thanks to the reduction of a captured Temple). Errors always
lean towards "the game goes on".

## 2. Vocabulary

- **Last island conquest**: a landing (Ares, Pegasus, Chimera as Pegasus) on an island whose
  owner has no other, when that owner is not the attacker. It is the only way to eliminate
  a player. A Harpy removing the last troop, or a battle where both sides wipe each other out, does not
  take the island.
- **City**: a Metropolis. **T**: the victory count (2, or 3 with 2 players).
- **Remaining order R**: the action turns still to be played in this round, after the attacker's,
  in the order of `ActionsStarted`: (player, god). With 2 players, a player may appear twice.
- **In contention**: the players who own at least one island after the conquest. An eliminated player can no longer
  take back an island this round: they have no troops left and cannot recruit anywhere. **n**: their number.
- **Post-conquest state**: the state where the last island belongs to the attacker, with its buildings. The
  check depends neither on the troops left after the battle nor on the dice. It is the state
  **after buying** the card used for the attack: with Pegasus, its track slot is empty and
  Pegasus is in the discard pile; with the Chimera as Pegasus, its slot is empty and the discard pile is
  reshuffled into the draw pile (`chimera_reshuffle`); the attacker's gold is already paid (Ares
  move or card price). Computed before the purchase, the proof would still see Pegasus on the track
  and wrongly refuse (salle42, seq 240).

## 3. Why it can be checked

A Metropolis is never destroyed: the Giant does not target it, and no other card removes it.
It only changes hands through an **island capture**. New Metropolises (Athena, `Build`,
Cyclops, conquering the 4 types) only **increase** the counts, and so bring the end closer.
It is therefore enough to prove that **no sequence of captures** by the players in R leaves everyone
below T at the end of the round. Metropolises that could be created are ignored: that is conservative.

## 4. Precondition (P0)

The attacker counts, in the post-conquest state:
- their current Metropolises;
- \+ 1 if the captured island has one;
- \+ 1 if the conquest gives them the 4 building types (`arm_pending_metropolis` would be armed),
  **provided** they have an island without a Metropolis to receive it. Otherwise the 4 buildings go
  without a new Metropolis (as for `Build`), and that one does not count.

If this total is below T: refusal, reason "you need N Metropolises after the conquest".

This is already a fix to 1.0.3: the current condition forgets the third point (Metropolis
owed after conquering the 4 types, introduced in 1.0.1).

## 5. The end-of-game certificate

It is evaluated in the post-conquest state, in the following order.

### 5.1 Pigeonhole shortcut

Let M be the total number of Metropolises after the conquest (counting the one from P0), and n the players in
contention. If **M ≥ n·(T − 1) + 1**, someone necessarily has T Metropolises at the end of the round, whatever
the captures: the conquest is allowed.
These examples are consequences of the formula, not cases to code:
- 2 players: n = 1, always true once P0 holds (nobody is left to take anything back).
- 3 players: n = 2, it is enough for the other player in contention to have a Metropolis. With A at 2 and B at 1, if B
  takes one from A, B has 2 and wins.
- 4 players: M ≥ 4. 5 players: M ≥ 5.

This is your "rule 0", generalized and exact. Otherwise, move on to the threats.

### 5.2 Creatures accessible to a player X in R

Acc(X) is the set of creatures X could summon during their turn, with unlimited means:
- the creatures on the track;
- \+ the whole **discard pile at X's turn**, Disc(X), if the Chimera is accessible: it copies any
  card in the discard pile, Pegasus included if it is there. Disc(X) is the post-conquest discard pile, plus
  the Polyphemus in the cases of §5.2.1;
- **all creatures** if X is on Zeus, or if a Zeus turn precedes it in R (any
  player, even eliminated), **and the track is not empty**. With enough gold, cycling finds
  any card: Pegasus has no figurine, it is always in the draw pile, the discard pile or
  on the track, and the discard pile is reshuffled when the draw pile is empty. An empty slot cannot be
  cycled (`empty_track_slot`, checked in the engine), and nothing refills the track mid-round.

An Apollo turn does not allow summoning creatures.

#### 5.2.1 A Polyphemus on the board returning to the discard pile

The discard pile grows during R: an island figurine (Minotaur, Medusa, Chiron, Polyphemus) leaving the
board returns to it (`release_figurines`, `place_figurine`). Among the cards used to take an
island (Pegasus, Siren, Zephyr, Polyphemus), only Polyphemus has a figurine: it is the only case to handle.
Pegasus, the Siren and the Zephyr are never on the board, so always in the draw pile, the discard pile
or on the track.

A Polyphemus placed on the board, belonging to player Z, is in Disc(X) for the turn (X, god) of R if one of
these two cases happens **no later than X's turn**, that is before their turn or at the start of
it:

1. **Release**: a turn of Z in R, before X's or that very turn if it is Z's, releases their
   figurines. The engine releases a player's figurines on that player's first turn of the round
   (with `Rules::figurines_until_first_turn = false`: on each of their turns; the check reads the
   game's rules). This is deterministic once the offerings are done: the order R is known. If
   Z's first turn of the round has already passed (before or during the attacker's turn), or if it
   falls after X's turn, this case does not apply. X may be Z: their Polyphemus returns
   to the discard pile at the start of their turn, and they copy it with the Chimera.
2. **Cancellation**: a turn (Y, god) of R, before X's or X's own, lets Y
   summon a figurine creature, that is Acc(Y) contains the Minotaur, Medusa, Chiron
   or Polyphemus. Y places it on the Polyphemus's island and both cards go to the discard pile. Acc(Y) is
   computed with Disc(Y): a figurine that returned earlier (case 1) and is copied by the Chimera counts. If the
   variant where two figurines on the same island both stay is active, this case does not
   apply.

Disc(X) is an **overestimate** of the real discard pile: the Chimera reshuffles the discard pile into the
draw pile after use, which empties it. Cooperating players keep the discard pile as long as
possible; and a reshuffle only removes cards, so the overestimate stays conservative.

If the Polyphemus only returns after X's turn, it does not count for X: a guaranteed victory is not
blocked by a return that comes too late. A Polyphemus placed on the board never counts as a
block in the proof (§5.3).

#### 5.2.2 Monotonicity along R

Acc(X) is the set of creatures X can summon when the players before them play in their
favour, with unlimited means. This is not a textbook assumption, it is the **real scenario** the
proof guards against:
- the attacker does not know the gold the others keep hidden: they must assume it is enough for
  everything;
- the players still to play have only one goal, not losing. Rational players, and the
  human players of real games, **cooperate as much as possible** to prevent the end of the game: a
  Zeus will cycle the track to bring Pegasus or Polyphemus to the player who can take back a
  Metropolis, rather than keep them for themselves.

The proof must therefore hold against this coalition, the strongest possible one. Any move it allows is
a move the opponents can play, and an attack is allowed only if none of them prevents the end.

If Y's turn precedes X's in R, then Acc(Y) ⊆ Acc(X):
- the track is taken from the post-conquest state, the same for everyone;
- Disc, as defined in §5.2.1, only grows along R (the real discard pile may be
  emptied by a reshuffle, Disc overestimates it);
- if Y is on Zeus, or follows a Zeus turn, that Zeus turn also precedes X. All the creatures
  of the draw pile are accessible to every player who plays after a Zeus: Zeus brings them onto the track
  for them. Acc(X) therefore already contains everything Y can reach.

In a given sequence of moves, Y may buy a card and take it away from X; the coalition then picks
the sequence that suits it, and the search of §5.4 tries them all. The inclusion guarantees that the proof
already counts, for X, any creature a player before them can reach: it only adds
threats, so it can never wrongly let an attack through. That is why §5.3 only
looks at Acc(X):
- a **Polyphemus played by Y** can push X's fleets, since the player who plays it pushes the
  fleets of every colour. Polyphemus is in Acc(Y), hence in Acc(X), and X already has "all
  islands";
- a **Siren played by Y** only converts a fleet to Y's benefit.

Any creature added later whose access depends on the player (personal card, hand) would break
this monotonicity: §5.3 would then have to be revisited.

### 5.3 What a player X can take

For each turn (X, god) of R, assuming X **wins every battle** (dice and
the 8-troop limit are ignored, which is conservative), the set Take(X) of islands they can take.

Take(X) is a **fixed set**, computed once in the post-conquest state, which **contains the
islands of X** at that moment: a player before them may take one of X's Metropolises, and X
takes it back on their turn. It is the search of §5.4 that filters out, at X's turn, the Metropolises that are
not (or no longer) theirs. On Metropolises alone, a recapture creates no new sequence: taking
and then being retaken amounts to not taking, and the search also tries that sequence. But
the fixed set does not depend on this argument, which would fail if the search ever tracked anything
other than the Metropolis owners (Temples, buildings): this is the form to code.

- **Pegasus**: if Pegasus ∈ Acc(X) and X has troops on an island, or is on Ares and
  owns an island to recruit some. Take(X) = **all islands**.
- **Ares**: if X is on Ares. Take(X) = the following closure, X's islands included: start from
  X's islands. Two islands bordered by the same connected component of X's fleets join up, and a
  captured island becomes a new starting point. X's fleets are those of the post-conquest state,
  **extended by sea retreats** (§5.3.1). If Acc(X) contains the Siren (an isolated enemy fleet becomes theirs), the Zephyr
  (10 steps of their fleets) or Polyphemus (the player who plays it pushes the fleets, their own
  included, wherever they want): **all islands**, in version 1 (see §9 for refinements).
  Components are computed on **X's fleets only**, in the post-conquest state, like
  `reachable_islands`: no path is removed for the Kraken, a Polyphemus's shore, a
  Medusa or enemy fleets, which may move or disappear before X's turn. These blocks
  are never used by the proof in version 1.
- Otherwise (Poseidon or Athena without Pegasus, Apollo, eliminated player): nothing.

#### 5.3.1 Sea retreats before X's turn

X's fleets can move before their turn without X playing: when a player attacks them at sea, X
may pull their fleet back. Engine rules (`run_assaults`, `valid_retreats`, `docs/rules.md` §5):
after **each** assault, if units remain on both sides, the defender may retreat,
whatever the assault's outcome; the whole stack moves back one hex, to a neighbouring hex that is empty or
theirs, excluding the Kraken and a Polyphemus's shore. The proof must hold whatever the dice: a fleet
of X that survives the first assault can retreat.

Only a **Poseidon** turn of another player p, placed before X's in R, can attack
X's fleets (the Zephyr too, but then it is in Acc(X) and X already has all islands). An
eliminated player keeps their fleets: their Poseidon turn counts too.

**Budget.** Each retreat is preceded by an assault, and each assault destroys at least one ship, on
one of the two sides: Poseidon if it loses the assault, X if it wins it (X still retreats if it has
ships left), both on a tie. For a retreat to happen, each side keeps at least one
ship. Hence the maximum number of retreats, across all of X's stacks:

    D = (P − 1) + (F − 1)

- P = n + 4: p's n fleets in play in the post-conquest state, plus the 4 they can recruit during
  their turn. No cap at 8: the limit applies to the fleets in play at a given moment, and losses
  during the turn free up room for recruits (spotted during the 1.0.4 review);
- F = the total of X's fleets in the post-conquest state. A retreat onto a hex where X already has
  fleets merges the stacks, without changing F.

With a single ship facing p (F = 1), D = n + 3. If there are several Poseidon turns
before X (impossible with 3 players or more, each god comes up only once), their budgets are added.

**Version 1.** The stacks share the budget D however the coalition likes (a single one may take
it all). We overestimate: **each** stack of X may end up on any hex at most D
steps from its position (hex by hex, ignoring blocks). The Ares closure is
computed with one fleet of X on each of those hexes. The real positions are always in this
set: no false positive. There are false negatives when two stacks would have to advance at the
same time; this is accepted (very rare case). The exact split of the budget is a refinement (§9). Ships
lost along the way are also ignored; they only shorten the chains.

If no Poseidon turn of another player precedes X, or if X has no fleet, nothing changes.

### 5.4 Search over the Metropolises

Only Metropolis islands are kept. A search state is the owner of each
Metropolis. R is walked in order. At X's turn, **every subset** of
Take(X) ∩ {Metropolises not owned by X} is tried: each passes to X. At the end of R, if a player has at
least T Metropolises, the sequence is "finished".

**The certificate is valid if every sequence is finished.**

At X's turn, the search accepts any number of captures, without counting the creature
summons they would need. In reality, a player summons at most **3 creatures per turn**: the track has 3
slots, nothing refills it during the round, and an empty slot cannot be cycled. A Zeus can therefore
summon Pegasus three times by cycling the whole draw pile; a player who follows a Zeus only has what
the Zeus leaves them on the track. The search covers these cases and more: it only adds
threats, so it is conservative. The resulting false negatives (a player who would need
more summons than they have) are accepted; the 3-summon limit is a refinement (§9).

Cost: at most 10 Metropolises and 4 remaining turns.
In practice, 2 to 6 Metropolises and 2^k subsets per turn, with a table of states already seen: a few
microseconds. This search covers your rules 1 to 5 without writing them one by one:

| Your rule | What makes it fall out of the search |
|---|---|
| 0 (someone else has 2 cities) | §5.1, and the search for cases without a shortcut (5 players) |
| 1 (no Pegasus, Zeus or Ares afterwards) | Take(X) empty for every X: every sequence is finished |
| 2 (we are on Ares, nobody else has soldiers) | Pegasus without troops: Take empty |
| 3 (Zeus afterwards, track empty or emptied) | empty track: Acc(Zeus) without cycling; see §6 to empty it |
| 4 (Ares afterwards, no path, or they already have a city) | fleet closure; their capture makes them win, the sequence is finished |
| 5 (Zeus and Ares) | both at once, with Zeus before Ares giving them all the creatures |

## 6. The obligation to empty the track

If the certificate fails in the post-conquest state, it is tried again with an **empty track**. The
creatures bought go to the discard pile: the Chimera is no longer on the track, and Zeus's cycling
is impossible. If it passes this way, the conquest is allowed **with the obligation** to buy all the
remaining creatures, if the attacker can pay for them.

### 6.1 Cost

After the conquest, the attacker has G gold, once the move or the Pegasus of the attack is paid.
Their reduction reserve D is the one the engine already uses for `BuyCreature` (`creature_cost`):
Temples owned (Metropolises included) − `turn.temple_discount_used`, at least 0. The certificate
must call **the same function** as the purchase, not recompute a copy: if the Temple rule
changes, both stay in agreement. Reductions are interchangeable: no Temple has an
identity, and the player does not have to choose which one is used. For the remaining slots, at prices
p₁…pₖ:

    cost = Σ pᵢ − min(D, Σ (pᵢ − 1))

This is exact, since each creature costs at least 1 gold. If G < cost: refusal, reason "you must
be able to buy the N remaining creatures (X gold)".

Temple rules adopted for 1.0.4 (BoardGameGeek FAQ reviewed by the author, already matching
the engine, see §12):
- **A captured Temple gives its reduction again** to the new owner, even if it has already been used this
  round: the Temples of the captured island are added to D. This is what can make the obligation affordable
  "thanks to the conquest".
- **A Temple used then converted into a Metropolis does not give it again**: the Metropolis counts as a
  Temple, D does not change, and `temple_discount_used` is not reset.
- A Metropolis placed on a Temple that is not one of the 4 removed buildings loses that Temple:
  D drops by 1. With the identity-less reserve, this holds even if that Temple had already been used. It is
  conservative for the proof, and it is the current behaviour of purchases.

### 6.2 The forced state

- The engine arms `State::pending_clear_track = attacker` when the conquest happens, that is at the
  end of the won battle or on landing without a battle. If the battle is lost, nothing is armed:
  nobody is eliminated.
- While it is armed, only these are accepted from that player: `BuyCreature` (any slot) and
  `FoundMetropolis` if `pending_metropolis` is also armed (it goes first, as today).
  `EndTurn` and the rest are refused (`clear_track_pending`). It is disarmed when the track is empty.
- The view sends `pending_clear_track` like `pending_metropolis`: the field is always present, 0
  by default. To be added on both sides, in `docs/protocol.md` and in a test (repository rule).

### 6.3 Mandatory effects (official rule)

Source: BoardGameGeek FAQ "Cyclades FAQ (reviewed by the designer)", French copy on
faqjeux.pbworks, found by the "Iraklia-2" session: « Puis-je acheter une créature même si je ne
suis pas en mesure d'en appliquer l'effet ? — Oui. Toutefois, si l'effet de la créature est possible,
il est obligatoire. Exception : les effets du Sphinx et de la Sylphe sont optionnels. » (Can I buy a
creature even if I cannot apply its effect? Yes. However, if the creature's effect is possible, it is
mandatory. Exception: the Sphinx and Sylph effects are optional.) The rulebook
adds that powers are used immediately.

This is a general rule of the game, not only of the forced state. The engine currently refuses the purchase
when the effect has no target: this is a bug to fix (1.0.4 rule fix, set
by the rules version, see §12). A purchase **with no effect** is accepted only if no effect is
possible; otherwise the effect is mandatory, even if it harms the buyer.

| Creature | Effect | No effect only if... |
|---|---|---|
| Dryad | steal a Priest from an opponent (not from oneself) | no opponent has a Priest |
| Pan (`satyr`, the Philosopher thief) | steal a Philosopher from an opponent (not from oneself) | no opponent has a Philosopher |
| Griffin | take half of an opponent's gold, rounded down | never: always applicable, possibly 0 gold |
| Harpy | remove a troop, **including one of one's own** (user's decision; the text does not say "enemy") | no targetable troop (outside a Chiron island) |
| Giant | destroy a building, **including one of one's own** (FAQ), never a Metropolis | no targetable building (outside a Chiron island) |
| Siren | take an isolated enemy fleet | no isolated enemy fleet |
| Sphinx | sell back units | **optional**: 0 units allowed |
| Zephyr | 10 fleet steps | **optional**: 0 steps allowed (FAQ) |
| Chimera | take a card from the discard pile and use it | empty discard pile. Otherwise one must be taken; a card whose effect is impossible may be chosen even if another would be possible (user's decision), or the Sphinx or the Zephyr to do nothing. The reshuffle happens in every case |
| Pegasus | move at least one troop from an island | no move possible |
| Cyclops | replace one of one's own buildings (not a Metropolis) | no building of one's own |
| The Graeae | new income | never: always applicable, possibly 0 gold |
| Minotaur, Medusa, Chiron, Polyphemus | place the figurine on the island of one's choice, any island; on an island that already has a figurine, both cancel out | never: placing is always possible |
| Polyphemus (pushes) | push back **all** the fleets on the coast, order and direction of one's choice; a fleet that cannot move is destroyed | no fleet on the coast, or figurine cancelled |
| Kraken | placed on the sea hex of one's choice, even occupied (fleets there are destroyed, one's own included); the paid movement is **optional** | never: placing is always possible |

Interface: the Harpy only offers one of one's own troops if no enemy troop is
targetable (user's decision). The engine accepts any targetable troop.

Consequence for the obligation: the attacker must apply every possible effect, even against themselves (the
Giant or the Cyclops on their buildings, which may make them lose a Temple and so a reduction;
Polyphemus with all its pushes; the Harpy on their troops). The cost of §6.1 is therefore a
necessary condition, not a sufficient one: the plan of §6.4 decides.

### 6.4 Purchase plan

The obligation is allowed only if there is a **plan**: an order for buying the remaining creatures and,
for each one, a legal effect (§6.3), such that after each purchase P0 and the certificate still hold,
and the gold covers each purchase (Temple reductions recomputed by `creature_cost` after
each effect, gains from the Griffin or the Graeae counted).

Search: the purchase orders are tried (at most 3 cards, so at most 6 orders), and for each
card the legal effects one by one (those `legal_actions` enumerates), stopping at the first that
keeps the proof. In practice, the first effect tried is almost always enough (a Polyphemus that does not break
the proof, even if it pushes boats). The Chimera is preferably tried first: once
bought, no figurine sent back to the discard pile can be copied any more. The search may miss a
plan that exists (it stops at the first valid effect of each card): accepted false negative. If
no plan is found: refusal, reason "cannot buy the remaining creatures without reopening
the game".

In the forced state, the attacker freely chooses their purchases and effects: a purchase is accepted only
if **a plan remains** for the following creatures (§7). A choice that would corner them later is
refused right away, so the forced state cannot block the game.

## 7. Invariant for the rest of the attacker's turn

After a last island conquest, **every following action of the attacker during this turn** is
accepted only if P0 and the certificate still hold in the resulting state, with the obligation if any,
that is if a purchase plan (§6.4) remains for the creatures still on the track. The
engine enforces it, not a case-by-case check. This covers:
- **Zeus cycling the track after the conquest**: it could bring Pegasus back. The action is
  refused if it breaks the proof.
- **Polyphemus**: a push that brings Ares's fleets closer to our Metropolises is refused.
- **The owed Metropolis, placed on a Temple**: it may lower the reserve D. Only placements
  that keep the obligation affordable are accepted. At the conquest, the attack is allowed if there is at
  least one valid placement. The client only shows the placements the server accepts, as it does
  for legal moves.
- **A second last island conquest in the same turn**: same check, on the current state.
  1.0.4 implementation: more conservative, any action that opens a battle is refused (see the status).

`legal_actions` must apply the same filter, so that bots and the client do not offer a
refused move.

## 8. Explained refusals

The error code stays `last_island`. The reason says why, in French, with the first capture
sequence found by the search (planned French messages, English gloss in parentheses):
- « il faut avoir 2 Métropoles après la conquête (tu en aurais 1) » (you need 2 Metropolises after the conquest; you would have 1);
- « Arès (bleu) peut reprendre ta Métropole de l'île 4 » / « Pégase reste accessible à vert, qui a des
  troupes » / « Zeus (rouge) peut faire tourner la piste » (Ares (blue) can retake your Metropolis on island 4 /
  Pegasus is still accessible to green, who has troops / Zeus (red) can cycle the track);
- « il faut pouvoir acheter les 2 créatures restantes (5 PO, tu en as 3) » (you must be able to buy the 2 remaining creatures: 5 gold, you have 3);
- « impossible d'acheter les créatures restantes sans rouvrir la partie » (cannot buy the remaining creatures without reopening the game; no plan, §6.4);
- « la flotte de vert peut reculer jusqu'à … sous les attaques de Poséidon (rouge) » (green's fleet can retreat as far as ... under Poseidon's (red) attacks; §5.3.1).

## 9. Possible refinements (each one only allows more attacks)

Only to be done if the case comes up in a game. Version 1 stays correct without them.
- **Zephyr, Siren, Polyphemus**: compute the paths actually opened instead of "all
  islands" (10 fleet steps, an isolated fleet converted, Polyphemus pushes): your rule 4 (a).
- **Dice-proof defence**: your rule 2 extended. A Metropolis X cannot take even with the
  worst dice (X rolls 3, we roll 0; faces `0,1,1,2,2,3`), counting Fortresses, the Minotaur and
  all the troops X can bring: through Ares all those of their component, through Pegasus their largest
  group. If 2 creatures remain and Zeus is still to play, count **two** Pegasus (Chimera, or
  cycling the whole deck): each player's two largest groups. The counter is to buy
  Pegasus or the other card thanks to the reduction of a captured Temple, same mechanism as in §6.
- **Chiron or Polyphemus on our Metropolises**: they block Pegasus or landing. But another
  figurine placed on the same island cancels them, so no figurine creature must be
  accessible to the threatening players any more either.
- **Medusa** on a threatening player's starting island, **Kraken** blocking a sea of a chain.
- **8-troop limit** and 4 recruitments per Ares turn.
- **Sea retreats** (§5.3.1): split the budget D exactly between X's stacks instead of
  giving the whole budget to each.
- **Creature summons** (§5.4): at most 3 per turn, and what the Zeus actually leaves on the track
  for the players who follow.
- **Purchase plan** (§6.4): try several effects per card instead of the first valid one.

## 10. Eliminated player

They have no island left but keep their remaining turns of the round: their bids are paid. The proof guarantees
that the game stops at the end of the round.
- Apollo without an island: this is what blocked salle42 on the last turn. Already fixed for 1.0.4, nothing
  to add here.
- Other gods: `EndTurn` alone is enough. They can still buy creatures (which is why an
  eliminated Zeus counts as a supplier in §5.2).

## 11. Tests

Catch2, in `core/tests`:
1. **P0**: A has 1 Metropolis, the target has none: refusal. Same case with a conquest that completes
   the 4 types and a free island for the Metropolis: allowed. Without a free island: refusal.
2. **Pigeonhole**: with 3 players, A at 2 and B at 1: allowed, even with Ares and Pegasus for B. A at 2 and B at 0, with
   Pegasus accessible to B (who has troops): refusal.
3. **Rule 1**: track with neither Pegasus nor Chimera, neither Zeus nor Ares in R: allowed.
4. **Chimera**: Chimera on the track, Pegasus in the discard pile, B (Poseidon, troops) afterwards: refusal.
   Pegasus in the draw pile, not in the discard pile: allowed.
5. **Zeus**: Zeus afterwards, non-empty track, Zeus has troops: refusal. Zeus without troops: allowed. Zeus
   before an Ares: Ares has all the creatures, hence Zephyr: refusal if Ares has fleets.
6. **Obligation**: same position as 5, with enough gold to empty the track: allowed. Then
   `EndTurn` refused as long as the track is not empty, and `ReplaceCreature` refused. With one gold less
   than the cost: refusal. With a Temple on the captured island that just makes the difference: allowed.
7. **Ares**: chain of X's fleets to one of our Metropolises: refusal; broken chain: allowed; X
   already has a Metropolis (their capture makes them win): allowed.
8. **5 players**: two threatening players in a row retaking Metropolises from each other and ending at 1-1-1-1:
   refusal. Same position where the second one already has one: allowed.
9. **Owed Metropolis on a Temple**: only placements that keep the obligation affordable are accepted.
10. **Eliminated player on Apollo**: their `EndTurn` is accepted and the round ends with the victory.
11. **salle42** (`nn/data/logs/salle42-1.0.3.jsonl`, not versioned because of the nicknames: derive
    an anonymous position from it):
    - seq 237: purple has 1 Metropolis, Pegasus to yellow's island 11: **refusal** (P0);
    - seq 240: purple has 2 Metropolises (Satyr), same Pegasus. R = [green Poseidon, yellow Apollo], empty
      track (the Graeae, Pan, Pegasus bought): Take empty for everyone, **allowed** without obligation;
    - after round 9: the game ends, purple wins.
12. **Polyphemus on the board** (§5.2.1). With 3 players, A takes B's last island with Pegasus and has
    2 Metropolises; R = [Z Apollo, X Ares]; the Chimera is on the track, with no Pegasus, Siren, Zephyr
    or Polyphemus elsewhere; X's fleets reach none of A's Metropolises; a Polyphemus of Z,
    placed in the previous round, is on the board.
    - Release: Z's first turn of the round is in R, before X: **refusal**. Same position
      where the Polyphemus was placed by Z during this round, in a turn before the attacker's (their first
      turn is over, it stays until the next round): **allowed**. R = [X Ares, Z Apollo]
      (return after X's turn): **allowed**.
    - The Polyphemus belongs to X: it returns at the start of X's turn: **refusal**.
    - Cancellation: the Polyphemus placed this round (the "allowed" case above), but a Minotaur is on
      the track: **refusal** (X or a player before
      them cancels the Polyphemus). The same Minotaur, with the variant where both figurines stay:
      **allowed**.
    - Monotonicity: Polyphemus on the track, Y on Poseidon before X: **refusal**, through Acc(X) alone.
13. **Sea retreats** (§5.3.1). With 3 players, A has 2 Metropolises after the conquest; R = [p Poseidon,
    X Ares]; track without a movement creature; X has a ship k steps from a hex that would connect their
    island to one of A's Metropolises; p has n fleets.
    - k ≤ n + 3: **refusal**. k = n + 4: **allowed**. No cap: p with 6 fleets gives 9 steps.
    - X has two ships on the same hex: the budget goes up to n + 4 (F − 1 = 1).
    - R = [X Ares, p Poseidon] (p plays after): **allowed**, no retreat before X.
    - p eliminated, keeping their fleets: **refusal** as above.
14. **Fixed set** (§5.3), function test: Ares's Take(X) contains X's islands in
    the post-conquest state; Pegasus's Take(X) contains all islands.
15. **Mandatory effects** (§6.3), outside the last island:
    - Dryad with no opponent owning a Priest: purchase with no effect accepted; with an opponent who has
      one: purchase with no effect refused.
    - Harpy with no enemy troop, with one troop of one's own: it must remove one's own.
    - Giant on one of one's own buildings: accepted.
    - Sphinx with 0 units and Zephyr with 0 steps: accepted.
    - Chimera choosing an impossible card when another would be possible: accepted.
    - 1.0.3 rules: previous behaviour (purchase refused without a target), to replay old games.
16. **Purchase plan** (§6.4): obligation with a Polyphemus that has to push fleets: allowed if
    there is a placement that keeps the proof, refused otherwise. In the forced state, a mandatory Giant on one's
    own Temple that would make the rest unaffordable: refused as long as another order or another target
    exists. No forced state without a remaining plan.

On the bots side (my session), a **refutation by search**: in self-play, every time a
last island conquest is allowed, the bots look for a sequence for the remaining players that
prevents the end of the game. A success is a hole in the proof, which I report with the position.

## 12. 1.0.3 and 1.0.4 rule changes that affect the proof

Points raised by the "Assets IA et captures Iraklia" session, at the user's request.
The final decisions are the user's, coded on `dev`.
- **Temples**: see §6.1. **User's decision: no variant on creature
  prices**, a single reduction rule for every number of players: **once per Temple
  and per round** (rulebook), like Priests. With 2 players, the same Temple therefore does not reduce the
  purchases of both gods of the round: its reduction is used only once. This is an engine change
  (which used to reset it on each action turn): the `temple_discount_used` counter moves from
  `TurnState` to the player and is reset at the start of the round. The earlier rules (presets
  1.0.0 to 1.0.3) replay with the old behaviour, as for figurines. The proof goes through
  `creature_cost` (§6.1) and follows automatically.
  **Counter decided by the user**, per player: x reductions used this round, y Temples
  owned (Metropolises included), available reductions = max(y − x, 0).
  - using a reduction: x + 1;
  - taking a Temple: y + 1 (recharge);
  - losing a Temple: y − 1 **and** x = max(x − 1, 0). The lost Temple is assumed to be one of
    those already used: the remaining reductions do not change.
  - conversion into a Metropolis (4 buildings): the removed Temple is replaced by the Metropolis, y and x
    do not change, so no recharge. The "losing a Temple" rule does **not** apply here,
    otherwise the conversion would recharge.
  - start of round: x = 0.

  Consequences: a player who has 2 Temples, uses one and loses the other keeps 1 reduction. With 2
  players, a Temple taken and then retaken gives its reduction again to each new owner, the former one
  included. Losing a Temple never gains a reduction (y − x stays the same while x > 0).

  Also decided by the user, everything counts "as if it had been stolen":
  - Temple **destroyed by the Giant**, **overwritten** by placing a Metropolis (slots 1 and 2),
    or **transformed by the Cyclops** into another building: loss rule (y − 1, x = max(x − 1, 0)).
  - Building **transformed into a Temple by the Cyclops**: like building a Temple, y + 1.
  - The only exception, converting the 4 buildings into a Metropolis (`Build`, Cyclops or conquering the 4
    types): neither loss nor gain, as above.
- **Island figurines** (`Rules::figurines_until_first_turn`): a figurine stays until its owner's first
  turn in the **next** round. The one the attacker places during their turn therefore stays
  until the end of the round, which makes the "Chiron or Polyphemus on our
  Metropolises" refinement (§9) useful. It is still subject to cancellation by another figurine.
- **Polyphemus** (`Rules::polyphemus_blocks_passage`, by default): its shore can no longer be crossed,
  neither with Poseidon nor with the Zephyr. No effect on version 1 (Ares's paths there are those of the
  fleets in place). The "real Zephyr paths" refinement (§9) will have to account for it, as well as
  for the variant disabled in the 1.0.0 and 1.0.2 presets.
- **Zephyr** (10 one-hex steps, a battle only on the last step): version 1 assumes
  it opens every path for Ares, so nothing to change. For the empty effect of §6.3, "0 steps" must
  be accepted by the new `SylphEffect` format.
- **Uncapped bids** (1.0.3): no effect on the proof, which only looks at the current round,
  after the offerings.
- **Mandatory effects and purchase with no effect** (§6.3): 1.0.4 rule fix, set by the
  rules version (presets 1.0.0 to 1.0.3: previous behaviour). It affects every purchase,
  not only the obligation. It includes the Harpy on one's own troops.
- **Last island** (`Rules::last_island_proof`, already on `dev`, commit `f98e0e2`): P0 (§4); the
  certificate, the obligation and the invariant will come under the same fix.

The proof does not depend on the preset, with one exception: the check must read the game's
rules (`Rules`), not constants, for the refinements that depend on them (Polyphemus,
figurines).

## 13. To update

- `docs/rules.md` §5 "Last island": point to this document, and §7: replace the open point
  with the decision (reading "the game ends", no variant).
- `docs/protocol.md`: `pending_clear_track` in the view.
- Client: banner « achète les créatures restantes » (buy the remaining creatures), display of the refusal reason; purchase with no
  effect when no target exists; Harpy: one's own troops offered only if no
  enemy troop is targetable.
- `docs/rules.md` §6 (creatures): mandatory effects, purchase with no effect, Harpy and Giant on oneself.
- Bots: `state_from_view` reads `pending_clear_track`; `legal_actions` already filters the moves.
