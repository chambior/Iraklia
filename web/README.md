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

## Rendu (identique au client C++)

Même écran que le client C++ : fenêtres Connexion, Actions et Partie à gauche, piste des dieux et des
créatures au centre (on mise en cliquant une case), plateau à droite avec infobulle d'île, journal en
bas. Polices Cinzel et Marcellus (OFL, `src/fonts/`, licences jointes).

Les **illustrations** (dieux, créatures, îles, mer, bâtiments, pions) sont celles du client C++.
Elles **ne sont pas dans ce dépôt public** : elles vivent dans un dépôt à part (privé pour l'instant,
avec leur README de provenance). `npm run build` les copie d'abord dans `public/art/` (ignoré par
git) avec un index, puis dans `dist/art/`, en les cherchant dans l'ordre : l'argument de
`npm run art -- /chemin/vers/art`, `$IRAKLIA_ART`, `client/assets/art/`, puis
`../Iraklia-assets/art` (clone voisin du dépôt des illustrations). Sans elles, le client dessine des
formes (même repli que le client C++). **Ne jamais commiter d'image dans ce dépôt.**

## Mise en ligne

Build statique derrière un reverse proxy HTTPS, WebSocket en `wss://…/ws` : voir
[`deploy/README.md`](deploy/README.md) (unité systemd, Caddy, nginx, Apache, réseau). L'exemple
Apache et l'unité systemd ont été vérifiés (`apache2 -t`, `systemd-analyze verify`) ; Caddy et nginx
ne l'ont pas été.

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
| `src/actions.ts` | Classement des actions légales reçues (`legal`) : offrandes, recrutements, déplacements, constructions, créatures |
| `src/interaction.ts` | Contrôleur des actions : modes, surbrillance et clics sur le plateau, panneau « Vos actions » |
| `src/journal.ts` | Journal : événements du serveur mis en phrases (repli générique pour un type inconnu) |
| `src/storage.ts` | Jeton de siège par salon dans `localStorage` |
| `src/app.ts`, `src/main.ts` | Interface, reconnexion, lien d'invitation (`?salon=…&joueurs=…`) |

## État

- Jalon a : connexion, salon, carte (2 à 5 joueurs). Fait.
- Jalon b : affichage d'une partie (flottes, troupes, bâtiments, Kraken, figurines, offrandes, créatures). Fait.
- Jalon c : toutes les actions. Le client ne connaît aucune règle : il demande au serveur ses actions
  légales (`legal_actions` → `legal`, voir `docs/protocol.md`) et propose uniquement celles-là ; le
  serveur revérifie. Limites de la liste légale (ramassage et dépôt de flottes en route, Sphinx,
  Polyphème, Kraken réduits) : voir `core/include/iraklia/legal.hpp`.
- Jalon d : reconnexion et finitions.
  - Le jeton de siège est gardé par serveur et par salon. Après une coupure, le client réessaie
    (1, 2, 4, 8 puis 15 s) et reprend sa place ; le serveur renvoie l'état. « Quitter » garde la
    place, le bouton devient « Reprendre ma place ». Un jeton refusé (serveur redémarré) est oublié.
  - Journal lisible, titre de l'onglet « ● À vous » quand c'est son tour, barre du salon avec un
    lien d'invitation à copier.

## Limites connues

- Les parties ne survivent pas à un redémarrage du serveur (voir `docs/todo.md`) : les jetons sont
  alors refusés et les joueurs doivent recréer le salon.
- Déplacements de flottes sans ramassage ni dépôt en route, effets de créatures choisis dans une
  liste textuelle : ce sont les limites de la liste légale du cœur (`legal.hpp`).
- Pas d'authentification : qui connaît le nom du salon peut s'y asseoir tant qu'il reste une place.

`test/fixtures/legal.json` : listes d'actions légales réelles par situation, générées par `make_legal_fixtures.py` (venv du serveur).
`test/fixtures/demo5.json` : état « avec un peu de tout », généré par `tools/demo_state.py` sur la carte à 5 joueurs.
