# Expansions: ideas for later

None of this is implemented. A scoping document, written from the player aids and rulebooks
(local references under `docs/private/` or ignored by git, never committed). No rule text
is copied here: only the inventory and what it implies for the engine.

## Hades

- **God**: Hades (recruit undead, build a Necropolis, move troops and/or fleets).
- **Priestesses** (a new resource, tied to hero upkeep and to lasting creatures).
- **Divine favors**: 9 (Artemis, Aphrodite, Dionysus, Demeter, Hestia, Hera, Hephaestus,
  Hermes, Hecate); they take part in updating the god track.
- **Heroes**: 6 (Achilles, Odysseus, Hector, Perseus, Midas, Penthesilea) with a military power and a
  sacrificial power; recruited like creatures, but they are not creatures.
- **Magic items**: 10 cards playable at specific moments of the turn.
- **Creatures**: 4 new ones (Cerberus, Charon, Erinyes, Empusa), plus Manticore; a new Chiron
  card replaces the base game's, and its protection extends to the new creatures.
- **Buildings**: Necropolis, Theater (wildcard for building a Metropolis).
- **Round**: a hero upkeep phase during income; the "Hades threat" advances round after round.

## Titans

- **God**: Kronos (recruit a Titan, build a Titan or a building of a god placed above him).
- **Players**: up to 6, with an extra board.
- **Divine artifacts**: 5 (Winged Sandals, Caduceus, Kunee, Zeus's Thunderbolt, Great
  Cornucopia), each gives 1 gold of income; owning all 5 is an immediate win.
- **Specialized Metropolises**: 5 (military, maritime, religious, cultural, commercial); the first two
  players to build one choose among those still available.
- **Team play**: specific rules for team games.

## Another card set found in the compiled aids

Part of the compilation mentions "Egyptians" (Phoenix, Mummy, Sphinx, Scarab, Scorpion,
Wyvern, Elephant) with a "special attack". I found no official rulebook: to be
confirmed (expansion, promo or fan creation) before using it.

## Monuments

Rulebook not read (the site hosting the PDF refused the connection). Fetch it by hand if needed.

## What this implies for the engine

Expansions plug into these points of the round; the current engine must leave them open:

1. **Creature track**: cards of a different kind (heroes, creatures with figurines, "Special attack").
2. **God track**: extra gods (Hades, Kronos), divine favors, reordering (Palace of Olympus).
3. **Income**: extra income sources (artifacts, Necropolis, commercial Metropolis, hero upkeep).
4. **Offerings**: effects that disrupt them (Zeus's Thunderbolt, Aphrodite's Girdle).
5. **God actions**: new unit types (undead, Titans) and new buildings.
6. **Battle**: dice modifiers, rerolls, heroes' military powers, items played mid-assault.
7. **Victory**: alternative conditions (5 artifacts), variable number of Metropolises, 6-player and team games.

Chosen principle: cards, gods and buildings are **data**, and each effect is
a registered function, with no `if` on names in the round.
