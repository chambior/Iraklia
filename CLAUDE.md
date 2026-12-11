# Iraklia — notes pour l'agent

- Serveur : il joue ses parties avec le cœur C++ : compiler d'abord le module Python (voir la ligne suivante), puis `cd server && .venv\Scripts\activate && pytest && mypy && ruff check .`
- Cœur C++ (`core/`) : `cmake -S core -B build-core -G "Visual Studio 17 2022" && cmake --build build-core --config Release && ctest --test-dir build-core -C Release`. Module Python : ajouter `-DIRAKLIA_BUILD_PYTHON=ON -DPython_EXECUTABLE=<python du venv>` et construire la cible `iraklia_core`. Voir `docs/adr/0003-coeur-cpp.md`.
- Toute règle changée dans `server/src/iraklia` doit l'être aussi dans `core/` (jalons portés) ; régénérer les traces avec `cd server && python -m tests.core_trace`, puis relancer les tests du cœur.
- Client : `cmake -S client -B build -G "Visual Studio 17 2022" && cmake --build build --config Release && ctest --test-dir build -C Release`
- Capture hors-ligne du plateau : `build\bin\Release\iraklia-client.exe --board server/src/iraklia/maps/5p.json --screenshot out.png`
- Capture d'une partie « avec un peu de tout » : `py tools/demo_state.py server/src/iraklia/maps/5p.json demo.json` puis `build\bin\Release\iraklia-client.exe --board server/src/iraklia/maps/5p.json --state demo.json --screenshot out.png` (à refaire après chaque changement visuel du plateau).
- Les tests C++ lisent la carte du serveur (`server/src/iraklia/maps/*.json`) : toute modification du format se fait des deux côtés + `docs/board.md`.
- La logique de jeu reste pure (pas d'I/O) ; tout nouveau message de protocole est ajouté des deux côtés + `docs/protocol.md` + un test.
- Ne jamais committer d'assets sous copyright (voir `docs/adr/0001-architecture.md`).
- Pas d'attribution Claude dans les commits (commits au nom de l'utilisateur uniquement).
- Moteur : `server/src/iraklia/engine.py` (`apply`), règles dans `docs/rules.md` ; toute règle ajoutée y est décrite et testée. Les références sous copyright vont dans `docs/private/` (ignoré par git).
