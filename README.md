# Iraklia

Jeu de plateau en ligne, inspiré des règles de *Cyclades* (mer Égée, dieux, flottes, armées).
Les règles sont réimplémentées à partir de zéro ; **les assets sont originaux**. Ce projet n'est
affilié à aucun éditeur.

- `server/` : serveur autoritaire en Python (logique de jeu pure + couche réseau asyncio)
- `client/` : client C++20 (SFML pour le plateau, Dear ImGui pour l'interface)
- `docs/`   : protocole, règles, décisions d'architecture (ADR)

## Démarrage rapide

Serveur :

    cd server
    py -m venv .venv && .venv\Scripts\activate
    pip install -e ".[dev]"
    pytest
    python -m iraklia.server

Client (Windows, VS 2022 / Build Tools, CMake ≥ 3.24) :

    cmake -S client -B build -G "Visual Studio 17 2022"
    cmake --build build --config Release
    build\bin\Release\iraklia-client.exe

## État

- M0 : squelette, protocole WebSocket + MessagePack, CI.
- M1 : plateau hexagonal, carte à 5 joueurs (3 et 4 : à refaire), pathfinding des flottes (A*) et
  accessibilité des armées, affichage de la carte dans le client. Voir `docs/board.md`.

- M2 (en cours) : moteur de jeu pur et testé : cycle, piste des créatures, ordre des dieux, revenus,
  offrandes, Apollon, victoire, recruter, construire, Métropoles, déplacements,
  combats, les 17 créatures (`docs/rules.md`, `docs/adr/0002-moteur-de-jeu.md`). À venir : mise en place, fin de partie, réseau.

## Principes

1. La logique de jeu est pure (`apply(state, action) -> (state, events)`), sans I/O, et testée.
2. Le serveur est autoritaire ; le client affiche l'état et envoie des intentions.
3. Le protocole est documenté dans `docs/protocol.md` et versionné.

## Windows / PowerShell

`python` peut pointer vers l'alias du Microsoft Store. Utilisez `py`, ou directement le venv :
`server\.venv\Scripts\python -m iraklia.server`.
