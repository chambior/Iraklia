# ADR 0002 — Game engine

**Status**: accepted

- **API**: `apply(state, action, rng) -> (state, events)`. Pure, no I/O. An illegal action raises
  `IllegalAction` without changing anything; the server turns it into an `error` message.
- **Immutable state**: `GameState` (frozen dataclass), never mutated; each action produces a new
  state. Internal dictionaries are not mutated after construction.
- **Injected randomness**: every draw (draw pile, gods, initial order) goes through a `random.Random`
  supplied by the caller. With the same seed, the game replays identically (tests, replays, bots).
- **Events**: the engine returns the list of what happened (`CycleStarted`, `BidPlaced`,
  `BidDisplaced`, `OfferingsPaid`, `ApolloIncome`, `GameWon`...). Clients do not have to infer it.
- **The round chains on its own**: the last `EndTurn` of a round checks for victory, then
  opens the next round (creatures, gods, income), events included.
- **Current scope**: recruiting (fleets, troops, Priests, Philosophers) and building, with automatic
  creation of the Metropolis (`moves.py`, `slots.py`: numbered slots per island, the Metropolis
  overwrites slots 0 and 1); round, creature track, god order (3 to 5 players), income,
  offerings (outbidding and chain of displacements), Apollo, victory. Movement (`movement.py`: `MoveFleets` with
  pick-up and drop-off along the way, `MoveTroops` through a chain of fleets, last island rule); a
  move that enters an opponent's position records a `Battle` in `state.battle` and blocks any
  other action. Battles (`combat.py`) are resolved assault by assault with `Retreat`/`Stand` decisions. All 17 creatures can be bought and played (`creatures.py` for instant effects, `figurines.py` for Minotaur, Medusa, Chiron, Polyphemus and Kraken); until then a god's action turn
  ends with `EndTurn`. The 2-player game raises `NotImplementedError`.
- **Rules**: `docs/rules.md` is the reference; every rule in it has a test.
