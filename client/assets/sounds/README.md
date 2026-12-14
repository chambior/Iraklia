# Sons du client

- **Vrais sons** : ici, `client/assets/sounds/<id>.wav` (ou `.ogg`, `.flac` ; le client navigateur lit le WAV
  et l'OGG), et `<id>_1`, `<id>_2`... pour les sons à variantes, tirées au hasard. Identifiants : catalogue de
  `client/src/sound_plan.hpp`. Licence visée : CC0 (voir `docs/sons.md`).
- **Sons Gameboy** : `gameboy/`, les premiers sons du jeu, synthétiques (`tools/make_placeholder_sounds.py`,
  aucune source extérieure). Gardés à long terme comme jeu de sons à part (menu F1 › Son, « Sons
  Gameboy ») ; sans la case, ils remplacent les vrais sons qui manquent encore.

Les vrais sons portent les noms de la session « Sons dans Iraklia » (`Cyclades-sounds/montage`) :
`sounds.json` dit quels fichiers joue chaque identifiant du catalogue, avec leurs règles d'aléatoire
(hauteur en demi-tons, volume, pas deux fois la même variante). Une entrée `"files": []` rend un son muet ;
sans entrée, c'est le son Gameboy. Provenance et licence de chaque fichier : `CREDITS.md` (CC0, et MIT
pour les rendus MuseScore_General, dont les mentions de copyright sont à garder).

Le client navigateur lit aussi l'OGG (libvorbis, port Emscripten) : mêmes sons qu'en natif.
