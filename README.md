# Iraklia

Jeu de plateau en ligne, inspiré des règles de *Cyclades* (mer Égée, dieux, flottes, armées).
Les règles sont réimplémentées à partir de zéro ; **les assets sont originaux**. Ce projet n'est
affilié à aucun éditeur.

- `core/` + `bindings/` : cœur de règles en C++23 (état, actions, `apply`, coups légaux), et son module Python
- `bots/` : joueurs automatiques en C++ et l'arène qui les fait jouer (`iraklia-arena`)
- `server/` : serveur autoritaire en Python (réseau asyncio, salons) ; il joue les parties avec le cœur
- `client/` : client C++20 (SFML pour le plateau, Dear ImGui pour l'interface) ; le **même client** se
  compile pour le navigateur (WebAssembly, `client/web/`)
- `docs/`   : protocole, règles, décisions d'architecture (ADR)

## Démarrage rapide

Serveur (il faut d'abord compiler le module Python du cœur C++) :

    cd server
    py -m venv .venv && .venv\Scripts\activate
    pip install -e ".[dev]" nanobind
    cd ..
    cmake -S core -B build-core -G "Visual Studio 17 2022" -DIRAKLIA_BUILD_PYTHON=ON -DPython_EXECUTABLE=%CD%\server\.venv\Scripts\python.exe
    cmake --build build-core --config Release --target iraklia_core
    cd server
    pytest
    python -m iraklia.server

Client (Windows, VS 2022 / Build Tools, CMake ≥ 3.24) :

    cmake -S client -B build -G "Visual Studio 17 2022"
    cmake --build build --config Release
    build\bin\Release\iraklia-client.exe

Client natif sous Linux : le module audio de SFML (sons, 1.0.6) y cherche ogg, vorbis et flac sur le
système (sous Windows, SFML les fournit). Sans eux, la configuration CMake échoue (FindVorbis) :

    sudo apt install libogg-dev libvorbis-dev libflac-dev

Client dans le navigateur (le même code, compilé par Emscripten ; voir `client/web/README.md`) :

    emcmake cmake -S client -B build-web -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build-web          # build-web/bin : à servir en statique (WebSocket en wss://…/ws)

## Essayer le prototype

Après avoir installé le serveur et compilé le client (ci-dessus) :

    py tools/dev_game.py

Ce script Python (bibliothèque standard seule) lance le serveur, 4 robots et le client. Dans le
client : laissez le serveur et le salon (`salle`), entrez un nom, cliquez **Rejoindre** : vous êtes le 5ᵉ joueur et la partie démarre.
Les robots jouent des coups légaux au hasard avec une pause de 0,6 s (`--delay`). Fermer le client
arrête tout. Les robots se lancent aussi à la main :
`python -m iraklia.bot --url ws://hôte:39039 --room salle --count 4`.

Jeu : cliquez une case ou une île pour la sélectionner ; les boutons de la fenêtre « Actions »
dépendent de votre dieu. Pour déplacer, cliquez le départ puis l'arrivée. Les achats de créatures
passent pour l'instant par la zone « Action JSON » (voir `docs/protocol.md`).

## État

- M0 : squelette, protocole WebSocket + MessagePack, CI.
- M1 : plateau hexagonal, carte à 5 joueurs (3 et 4 : à refaire), pathfinding des flottes (A*) et
  accessibilité des armées, affichage de la carte dans le client. Voir `docs/board.md`.

- M2 (en cours) : moteur de jeu pur et testé : cycle, piste des créatures, ordre des dieux, revenus,
  offrandes, Apollon, victoire, recruter, construire, Métropoles, déplacements,
  combats, les 17 créatures (`docs/rules.md`, `docs/adr/0002-moteur-de-jeu.md`).
- M3 : réseau (salons, actions, état filtré par joueur, `docs/protocol.md`), interface du client,
  robots de test : **prototype jouable à 5 joueurs**. À venir : authentification, cartes 3/4/2 joueurs,
  interface des créatures, extensions.

## Revue de code (2026-12-10)

Revue des 5 derniers commits (rendu du plateau côté client) : aucun bug sérieux, aucune violation
des règles du projet (pas d'asset commité, format de carte et protocole inchangés). Points à
traiter, par ordre d'intérêt :

- `client/src/main.cpp`, `screenshot()` : `view.troops[arm.island] = {arm.player, 1}` écrase la
  valeur ; deux armées d'un même joueur sur une île afficheraient 1 (incrémenter, comme pour les
  flottes). Aucun effet sur les cartes actuelles.
- `client/src/main.cpp:44-45` : le dossier d'art est cherché relativement au répertoire courant ;
  hors de la racine du dépôt, la capture n'applique pas les textures, sans erreur.
- `client/src/track_view.cpp` : couleur du philosophe `{170,120,220}` proche du violet du joueur 1
  `{138,64,200}` (icônes confondables dans la réserve) ; sans `icon_priest.png` /
  `icon_philosopher.png`, le buste est un médaillon vide.
- `client/src/board_view.cpp` : bord dessiné avant les cases, un contour de case de mer voisine
  pourrait le recouvrir (à vérifier visuellement).
- `tools/prepare_art.py` : `x0` peut être négatif si l'image source est très étroite.
- Tests manquants : `player_color`, `emblem_back` (5 couleurs distinctes, fond lisible) et la
  capture hors-ligne.

## Crédits

- **Illustrations** (`client/assets/art/`) : générées localement avec Animagine XL 4.0, Illustrious XL v2.0 et Z-Image
  Turbo ; détourage SAM 2.1 et ViTMatte. Provenance de chaque série, licences et droits : `client/assets/art/README.md`.
- **Sons et voix** : `client/assets/sounds/CREDITS.md` (les voix des citations, XTTS-v2, sont sous licence Coqui CPML,
  non commerciale).

## Principes

1. La logique de jeu (le cœur C++, `core/`) est pure — `apply(state, action)` — sans I/O, et testée.
2. Le serveur est autoritaire ; le client affiche l'état et envoie des intentions.
3. Le protocole est documenté dans `docs/protocol.md` et versionné.

## Windows / PowerShell

`python` peut pointer vers l'alias du Microsoft Store. Utilisez `py`, ou directement le venv :
`server\.venv\Scripts\python -m iraklia.server`.
