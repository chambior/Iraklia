# Client sounds

- **Real sounds**: here, `client/assets/sounds/<id>.wav` (or `.ogg`, `.flac`; the browser client plays WAV
  and OGG), and `<id>_1`, `<id>_2`... for sounds with variants, picked at random. Identifiers: catalog in
  `client/src/sound_plan.hpp`. Target license: CC0 (see `docs/sons.md`).
- **Gameboy sounds**: `gameboy/`, the game's first sounds, synthetic (`tools/make_placeholder_sounds.py`,
  no outside source). Kept long-term as a separate sound set (F1 menu › `Son`, `Sons
  Gameboy`); with the box unchecked, they stand in for the real sounds still missing.

The real sounds use the names from the "Sounds in Iraklia" session (`Cyclades-sounds/montage`):
`sounds.json` says which files each catalog identifier plays, with their randomness rules
(pitch in semitones, volume, never the same variant twice). An entry `"files": []` mutes a sound;
with no entry, the Gameboy sound plays. Origin and license of each file: `CREDITS.md` (CC0, and MIT
for the MuseScore_General renders, whose copyright notices must be kept).

The browser client also plays OGG (libvorbis, Emscripten port): same sounds as native.
