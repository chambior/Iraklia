# Client web d'Iraklia

Client pour jouer dans un navigateur, sans installation. Même protocole que le client C++
(`docs/protocol.md`) : WebSocket binaire + MessagePack. Le serveur reste autoritaire ; le client
affiche ce qu'il reçoit et envoie des intentions, il ne recalcule jamais les règles. Les visuels
sont originaux (SVG et CSS), sans asset sous copyright.

TypeScript + Vite, sans framework d'interface. Node ≥ 22 (`.nvmrc`).

## Développement

    cd web
    npm install
    npm run dev          # http://localhost:5173, serveur attendu sur ws://<hôte>:39039
    npm test             # vitest ; le test d'intégration lance le vrai serveur (ignoré s'il manque)
    npm run build        # web/dist/ : fichiers statiques

Le serveur doit être démarré à part (voir le README racine : module `iraklia_core` compilé, puis
`python -m iraklia.server`). Le test d'intégration a besoin de `server/.venv` et de `build-core/`.

## Organisation

| Fichier | Rôle |
|---|---|
| `src/protocol.ts` | Types des messages, encodage et décodage validés (miroir de `server/src/iraklia/protocol.py`) |
| `src/connection.ts` | WebSocket (injectable pour les tests) |
| `src/board.ts` | Modèle de carte (`docs/board.md`), géométrie hexagonale, couleurs |
| `src/board_view.ts` | Rendu SVG du plateau (mise en page pure + élément SVG) |
| `src/state.ts` | État de partie (`update.state`) typé et validé, qui doit jouer |
| `src/names.ts` | Libellés français des dieux, créatures et bâtiments |
| `src/panels.ts` | Panneaux : tour, joueurs, offrandes, créatures, figurines |
| `src/storage.ts` | Jeton de siège par salon dans `localStorage` |
| `src/app.ts`, `src/main.ts` | Interface |

## État

- Jalon a : connexion, salon, carte (2 à 5 joueurs). Fait.
- Jalon b : affichage d'une partie (flottes, troupes, bâtiments, Kraken, figurines, offrandes, créatures). Fait.
- À venir : c) actions (avec des requêtes au serveur pour les coups
  légaux et les chemins, plutôt qu'une copie des règles), d) reconnexion, journal, finitions.

`test/fixtures/demo5.json` : état « avec un peu de tout », généré par `tools/demo_state.py` sur la carte à 5 joueurs.
