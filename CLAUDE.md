# Iraklia — notes pour l'agent

- Serveur : `cd server && .venv\Scripts\activate && pytest && mypy && ruff check .`
- Client : `cmake -S client -B build -G "Visual Studio 17 2022" && cmake --build build --config Release && ctest --test-dir build -C Release`
- Capture hors-ligne du plateau : `build\bin\Release\iraklia-client.exe --board server/src/iraklia/maps/5p.json --screenshot out.png`
- Capture d'une partie « avec un peu de tout » : `py tools/demo_state.py server/src/iraklia/maps/5p.json demo.json` puis `build\bin\Release\iraklia-client.exe --board server/src/iraklia/maps/5p.json --state demo.json --screenshot out.png` (à refaire après chaque changement visuel du plateau).
- Les tests C++ lisent la carte du serveur (`server/src/iraklia/maps/*.json`) : toute modification du format se fait des deux côtés + `docs/board.md`.
- La logique de jeu reste pure (pas d'I/O) ; tout nouveau message de protocole est ajouté des deux côtés + `docs/protocol.md` + un test.
- Ne jamais committer d'assets sous copyright (voir `docs/adr/0001-architecture.md`).
- Pas d'attribution Claude dans les commits (commits au nom de l'utilisateur uniquement).
- Moteur : `server/src/iraklia/engine.py` (`apply`), règles dans `docs/rules.md` ; toute règle ajoutée y est décrite et testée. Les références sous copyright vont dans `docs/private/` (ignoré par git).
