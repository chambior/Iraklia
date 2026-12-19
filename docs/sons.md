# Iraklia sounds (1.0.6)

## In the code (14/12/2026)

- **Catalog and rules**: `client/src/sound_plan.hpp`, pure logic tested by `client/tests/sound_tests.cpp`.
  Each sound has an identifier, a category, a starting volume, a pitch variation and a number of
  variants picked at random (coins 3, dice 2, cards 4). `event_sounds` says which sounds each
  server event plays.
- **Playback**: `client/src/audio.cpp` (SFML audio module). The sounds of one batch of events
  play in sequence: each one after the previous one ends ("the coins, then the troop"), bursts paced.
- **Real sounds** ("Sounds in Iraklia" session, 14/12/2026): `client/assets/sounds/*.ogg`, under their
  original names; `client/assets/sounds/sounds.json` says which files each identifier plays and with
  what randomness (pitch in ± semitones, volume from 0 to −2.5 dB, never the same variant twice);
  `"files": []` mutes a sound (Griffin and Kraken cries, Minotaur death, Polyphemus's rock).
  Origin and licenses: `client/assets/sounds/CREDITS.md` (CC0, MIT for MuseScore_General).
- **Gameboy sounds** (user's decision, 14/12/2026): the first sounds, synthetic
  (`tools/make_placeholder_sounds.py`, which reads the catalog), kept long-term in
  `client/assets/sounds/gameboy/`. `Sons Gameboy` checkbox in the F1 › `Son` menu for the whole game; without it, they
  stand in for the missing real sounds.
- **Hover**: the button hover sound starts at 5% volume (its own slider and checkbox in F1 › `Son`).
- **Restore defaults** (button at the bottom of F1 › `Son`): volumes, sounds on or muted, and Gameboy
  sounds as on first launch.
- **Per-sound settings** (F1 › `Son`): each sound has its checkbox (on or muted), its volume and a play button,
  grouped by category and subcategory. **Muted by default** (user feedback after a game,
  "too many sounds"): the gods' signatures, the priest and the philosopher; on purchase, only the coins.
  The dislodged pawn too ("serves no purpose").
- **Order**: the sounds of a batch of events play in sequence, and a batch only starts after the last
  sound of the previous batch has started (before, an update arriving during a burst played its sounds right away,
  before the previous one was over). Button sounds play right away.
- **Sounds follow the action, the display follows the sounds** (user's request, 14/12/2026): a battle
  plays the move, then at each assault the dice and then the clash (shattered hulls, shields);
  the roll and the assault's result only show with the clash, and retreat is only offered after that.
  Sounds that show a result (`Cue::reveal`: a unit appearing, a building, a clash, a creature cry...)
  drive the board and the track: they keep the previous state until the last of these sounds starts (the
  server only sends the final state; the controls, on the other hand, follow the real state).
- **Animations timed to their sounds**: the card reshuffle starts with the first card sound, the area
  of a battle lights up with the dice, a summoned creature's card with its cry (the Chimera tears apart
  with the cry of the replayed creature), and the toasts of an action (account of a purchase...) arrive with its
  result, not before.
- **Gradual moves** (user's request, 14/12/2026): a fleet glides hex by hex along
  the path given by the server (`FleetsMoved.path`, 0.3 s per hex), a troop arcs from island to island
  (0.8 s); they leave their starting hex and stay at the destination until the result. The rest of the batch (a
  battle's dice...) waits for them to arrive: chains of battles are readable.
- **Categories and volumes** (F1 › `Son` menu, saved in the preferences): general, Interface,
  Notifications, Game, Toasts (muted by default).
- **Coins**: one clink per coin (`piece_1`, ±1 semitone). **Bursts** (coins and reshuffle): one sound
  every 100 ms up to 10, then a gap that drops linearly to 66 ms at 30 sounds, 66 ms beyond (the
  burst then exceeds 2 s); the files' peaks are aligned (coin at 50 ms, cards at 68 ms).
- **Purchases**: the coins (1 to 4), then the sound of what appears. **Reshuffle**: a card sound
  (6 slides, never the same twice in a row) once per card. **Discard**: one card placed
  per card, every 180 ms. **Chimera**: its cry, then that of the replayed creature.
- **End of bidding**: god by god, in track order, the coins of each offering jump
  out of the pawn, rise while slowing down, grow and fade out, each with its clink (2 s at most
  per player). Display only: the server has already taken the gold. The veil and the "your turn" sound
  come after.
- **Turns**: the god's signature at the start of its turn (once for several Apollo players),
  "your turn", then a single reminder after 20 s without a click or key press, which one time in 100 plays
  `turn_reminder_special` (the user's recording).
- **Who hears what**: everyone hears everything, except the start-of-round income (each player hears their own).
- **Browser**: the same `audio.cpp`, on top of `client/web/sfml/Audio.cpp` (sf::SoundBuffer and sf::Sound
  over Web Audio, WAV and OGG Vorbis, decoded on load); no sound before the first click or key press.

## Decisions (working document of the sounds session)

Last updated: 13 December 2026, 8:45 pm.

### Where we are (8:45 pm)

The whole list has an art direction. The 17 creatures, the figurines that cancel each other, the priest, the philosopher and all the additions are done.

Next step: the shortlist of 3 or 4 CC0 candidates per sound, so that you listen to everything and decide by ear. Still to decide by listening: the dislodge sound, the card replaced on Zeus, the wooden pawn versus the chess sound, and the "training" variant for troops.

Statuses: **Decided** (approved by you), **Proposed** (Claude's idea, not approved yet), **To define** (on the list, direction not discussed yet).

### Method

1. We decide the art direction sound by sound.
2. Only then, a shortlist of 3 or 4 candidates per sound, sorted on title, description, keywords, length, license and popularity (Claude cannot listen).
3. You listen to everything at home and decide by ear.

### Sources

- Kenney: interface and game packs, all CC0.
- Freesound: very large, mixed licenses, filter on CC0.
- OpenGameArt: filter on CC0.
- Sonniss (GDC packs): pro quality, royalty-free, but with its own license, not CC0.

Target license: CC0, so there is no attribution to manage.

### General direction

- Proposed: board game materials (wood, stone, bronze, coins, sea), with the lyre reserved for notifications.
- Considered by you: volume sliders in the game, so that each player can adjust volumes if they want. The relative volumes chosen here are therefore starting values, to be adjusted with use. Proposed: at least a separate slider for interface sounds.
- Technical reminder: the web client needs an SFML audio part to be written, so tell the web session beforehand.

### Interface

| Sound | Status | Direction |
|---|---|---|
| Hovering a button | Decided in principle, material to test | Very light. Proposed: very short and very quiet, a kind of stone rub, only on real buttons (not the board), with a minimum delay between two triggers. |
| Clicking a button | Decided in principle, material to test | More marked than hover. Proposed: a wooden pawn being set down. |
| Refusal (impossible action) | Decided | No buzzer. A sound that starts high and slides down low, like a wrong note: a plucked string going out of tune, a lyre missing its note. Short (about a third of a second), not too loud since it is frequent. Proposed: keep a small falling horn for a rarer, more marked case. |
| Toast appearing | Decided, off by default | Almost neutral: a small rustle of a parchment being unrolled, very brief. You are not sure toasts should make noise: the toast sound (appearing and closing) is therefore off by default, can be turned on in the options. |
| Closing a toast (right click) | Decided, off by default | The same parchment, but being rolled up, even more discreet. Reason for off by default: a toast always comes with an event that already has its own sound. |
| Opening and closing the history | Decided | Treated like any button: the basic interface sounds (hover and click). The book being opened and closed, with a rustle of pages, stays an idea in reserve. |
| A player connecting and disconnecting | Decided | A wooden door opening on arrival, and the same one closing on departure. (Related display: see `decisions-1.0.5.md`.) |
| Game start | Decided | When the game starts: a short opening theme, a few notes of cithara and brass, like a curtain rising. |

### Turn signals

Rule: two signals at most, never more.

| Sound | Status | Direction |
|---|---|---|
| "Your turn" (start of the turn) | Decided | Discreet, not unbearable: two or three soft rising lyre notes. |
| Reminder after 20 seconds of inactivity | Decided | More insistent, it must be heard clearly: a single strike of a big bronze bell, deep, resonating. |

Easter egg, decided: on the reminder after 20 seconds of inactivity (not on the first signal), a 1% chance of hearing instead a recording of your voice saying "À toi de jouer, bouge tes fesses !" ("Your move, get off your backside!"). Recording to be made by you.

### Bidding and gold

| Sound | Status | Direction |
|---|---|---|
| Coins spent on a god (bidding) | Decided | A "cling cling cling" whose length depends on the number of coins. Lots of coins = a huge cling, and that is the point: if someone spends 25 coins, everyone must hear the 25 coins go. |
| When the bidding coins are heard | Decided | Not when the bid is placed. At the end of the bidding phase, a short animation phase: god by god, in god order, you hear each player's coins being spent, two seconds at most per player. Everyone hears everything. It is a small deliberate pause between bidding and the gods' turns. |
| Game accuracy | Must be respected | The coins must really leave the players as soon as bidding ends (important for example for the Griffin, which steals gold). Proposed: the gold is taken right away in the game state, and the animation phase is only display and sound. |
| Coins gained | Decided | Same principle, proportional to the number of coins gained. |
| Cling technique | Proposed | Three or four isolated coin sounds, replayed in a burst with slight pitch variations, speeding up for large amounts so as not to exceed two seconds. |
| Hearing other players' coins | Decided | Yes, everyone hears everyone's coins, thanks to the end-of-bidding animation phase. Same volume for everyone: the sounds come one by one, god by god, and all players watch the same animation. |
| Coins spent outside bidding (purchases) | Decided | Two sounds in a row: first the coins, then the sound of what appears (troop, ship, etc.). These purchases cost one, two, three or four coins, never more, so the coin sound stays short. It still varies with the number of coins, and keeps a little randomness (possibly prerecorded versions for 1 to 4 coins, but not always identical). |
| Who hears what during a player's turn | Decided | The other players hear everything, the coins and the main sound, for purchases as for moves: during someone's turn, they have nothing else to do than listen to the sounds and watch the animations. |
| Purchases: coin volume | Decided | Same volume as the sound of what appears: the two sounds follow each other, they do not overlap. |
| Buying a creature | Decided | Like other purchases: first the coins ("gling gling gling"), then the creature's sound. Still proposed: no extra card sound. |
| Placing one's pawn on a god | Decided, to confirm by ear | A wooden pawn set down on the track, crisp and short. Fallback if it is worse: the classic sound of a chess move. |
| Being dislodged from a god | To decide by ear | In the game, nobody is pushed: the other player puts their pawn in front, then you take yours back to play it elsewhere. Look for both: the same sound as the placed pawn, and a distinct variant (small knock followed by a slide). |

### Coin animation, to be done together with these sounds

Decided, at least for the bidding phase:

- Coins jump out of the pawn of the player placed on the god.
- They rise fast, then the movement slows down toward the top.
- They fade out while rising, growing a little, as if being spent.
- Each coin is synchronized with a coin sound.

### Cards and creatures

| Sound | Status | Direction |
|---|---|---|
| Shuffling cards | Decided | A real sound of a deck of cards being shuffled, short, under one second. |
| Card played | Removed | It was actually the card rotation, covered by the next line. |
| Discarding creature cards | Decided | When the creatures bought the previous turn go to the discard pile, as their buyer plays their next turn: a card tossed onto a pile, a small dry slide, more discreet than the draw. One sound per card, chained quickly if there are several. |
| Card replaced on Zeus | Decided on the idea, to compare by ear | A card slid and turned over on the table: a rub followed by a small snap. Also look for ready-made card draw sounds, to compare. |
| Creatures | Decided in principle | A sound heard by everyone. Ideally one per creature; at a minimum one per type: nasty, seductive, useful. |

### Creature action sounds

Decided: a creature's cry plays when its purchase is confirmed. For single-use creatures, that is enough. Some creatures also need a sound for their actions.

Clarification from you: whether an action sound is needed does not depend on whether the creature is a figurine or not; it is to be seen creature by creature.

To add, decided: when two figurines cancel each other, a dull clash, like two forces colliding, followed by a breath that fades into silence.

List of the 17 creatures, given from memory based on Cyclades, to check in Iraklia's code:

| Creature | Kind | Action sound | Status |
|---|---|---|---|
| Griffin | Single use | Coin sounds for the stolen gold. | Decided |
| Kraken | Figurine | Moving without eating anyone: ship sounds. When it eats ships: a big monster sound. | Decided |
| Minotaur | Figurine | A bull's bellow. Replayed at the start of a battle where the Minotaur is present, and again if it is killed. Proposed for its death: a variant, a bellow that chokes and falls off. | Decided |
| Chiron | Figurine | A gallop of hooves stopping dead, followed by a vibrating bowstring (the archer centaur protecting his island). | Decided |
| Medusa | Figurine | Several overlapping snake hisses. No action sound: she simply forbids movement, troops cannot even try to leave her island. | Decided |
| Polyphemus | Figurine | On purchase: a giant's growl, deep and cavernous. When he pushes back the fleets around his island: a big rock falling into the water. Constraint: he must be clearly distinguishable by ear from the Giant and the Cyclops. Details to refine later. | Decided on the idea |
| Siren | Single use | A woman singing: a short bewitching vocalise over waves. She is the "seductive creature". | Decided |
| Pegasus | Single use | A neigh followed by great wingbeats fading away (he carries troops from one island to another). | Decided |
| Giant | Single use | Very heavy footsteps, then a crash of collapsing stone (he destroys a building). No voice, to tell him apart from Polyphemus. | Decided |
| Chimera | Single use | A lion's roar mixed with a snake's hiss, two beasts in one. | Decided |
| Cyclops | Single use | A blacksmith: a hammer on the anvil (he transforms a building). No voice either. | Decided |
| Sphinx | Single use | A deep, mysterious breath, like a riddle whispered in the desert, then the clink of coins gained (it sells units for gold). | Decided |
| Zephyr (Sylph in the original) | Single use | It moves ships, all at once: a single sound for the whole move, a light breath of wind plus the sound of waves, since ships are moving. Much airier than Pegasus. | Decided |
| Harpy | Single use | A bird of prey's cry, shrill and aggressive, with a sharp wingbeat (she destroys an enemy troop). She is the "nasty creature". | Decided |
| Graeae (Moirai in my list, to check) | Single use | The three old gray sisters who share a single eye and a single tooth. Sound decided: three old women's voices cackling and whispering, cutting each other off, then the coins. Maybe hard to find as is; fallback: overlay three separate cackles. Action decided: they give back the player's income, so the same sound as income, a burst of coins proportional to the amount. The cut thread and abandoned spinning wheel idea was dropped (that was the Moirai, and the sound would be hard to find). | Decided |
| Satyr | Single use | A few mischievous pan flute notes; a little goat laugh on top if one can be found, otherwise the notes alone are enough. Idea on your side: play a short pan flute piece yourself in MuseScore or a synthesizer. (From memory, he steals a philosopher from an opponent, to check.) | Decided |
| Dryad | Single use | A rustle of foliage with a creak of living wood, like a tree awakening. (From memory, she steals a priest, to check.) | Decided |

### Board

| Sound | Status | Direction |
|---|---|---|
| Troops: appearing | Decided for now, small reservation | A brief horn call, like a levy of soldiers. Your reservation: in that era, it is more like training. We keep it; you will decide later if it does not work. "Training" variants in reserve: (1) your idea: a fairly deep male choir singing three notes, as a nod to the start of the chorus of "I'll Make a Man Out of You" in Mulan, which also works without knowing the reference; rights to check before publishing, and it would have to be recorded or generated by us, not taken from the film. Chosen method: start from a basic male choir sound (rather a chanted syllable with a sharp attack, to sound military and not religious), derive three notes from it by shifting the pitch, by no more than three or four semitones, and overlay two or three slightly detuned copies to thicken it; Audacity is enough. You provide the right notes. Another idea on your side: a synthesizer choir, for example in MuseScore; (2) proposed: wooden weapons clacking together. |
| Troops: moving (peaceful) | Decided | A brief sound of an army marching. |
| Troops: battle | Decided | Clash of shields and spears, with a few shouts. |
| Ships: appearing | Decided | A sail snapping as it unfurls. |
| Ships: moving (peaceful) | Decided | Just a wave sound. |
| Ships: battle | Decided | Crack of a rammed hull and a big splash. |
| Metropolis | Decided | A high, bright choir singing praises, in the spirit of the wonders sound in Civilization 5. A royalty-free sound in that spirit, not the game's. |
| Constructing a building | Decided | A hammer on stone. |
| Dice roll | Decided | Dice on wood. |
| Retreat | Decided | The falling horn. |
| Recruiting a priest | Decided | A short deep liturgical chant: a note held by a man's voice, like a prayer in the temple (recruited with Zeus). |
| Recruiting a philosopher | Decided for now | A quill scratching on parchment, followed by a small thoughtful "hmm" (recruited with Athena). |

### Parallel idea: quotes read by a narrator

Your idea, in the spirit of the quotes read for each technology discovered in Civilization 5:

- when buying a priest: a narrator's voice reads a short excerpt of Greek mythology;
- when buying a philosopher: a quote from a philosopher of ancient Greece.

To do on your side: look for open-source voice models good enough, since the voice-over must be really decent.

Decided:

- one quote per purchase: there are only 18 priests and 17 philosophers in the game (more philosophers can go through, but in practice there are few per game), so it will not get tiresome;
- each quote fits in one sentence.

Proposed:

- choose public-domain texts in translations that are also free, for example old translations of Homer, Hesiod or Plato, since a recent translation may be protected;
- plan at least as many quotes as pawns (18 and 17), drawn without repetition within a game;
- play them after the priest or philosopher sound, and make them possible to turn off in the options.

Method rule: we decide domain by domain (appearing, moving and battle together), not sound by sound in sequence.

### Additions proposed by Claude

| Sound | Status | Direction |
|---|---|---|
| Income at the start of the round | Decided | Covered by the burst of coins gained. Each player only hears their own coins, not the others'. |
| Start of a new round and bidding opening | Decided: no dedicated sound | The coins gained then the turn notification are enough. The gong is dropped. |
| Screen dimming when it is your turn | Decided: no dedicated sound | It comes with the turn notification, which sounds at the same moment. |
| Rewind (turn undo) | Decided | An hourglass being turned over: a short slide of sand in reverse. |
| Victory and end of game | Decided | A short triumphant brass fanfare, the same for the winner and for everyone. |
| Signature of each god at the start of its turn | Decided | A short motif of two or three seconds per god: thunder for Zeus, a wave for Poseidon, a war cry for Ares, an owl for Athena. Apollo (god of abundance in this game: he gives gold and cornucopias): a short joyful and bright cithara arpeggio with a few small bells, festive, followed by the coins gained. Same instrument family as the lyre of the turn notifications, but with other notes and the bells, it stays quite distinct. |
