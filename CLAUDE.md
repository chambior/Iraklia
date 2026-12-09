# Iraklia — notes pour l'agent

- Serveur : `cd server && .venv\Scripts\activate && pytest && mypy && ruff check .`
- Client : `cmake -S client -B build -G "Visual Studio 17 2022" && cmake --build build --config Release && ctest --test-dir build -C Release`
- La logique de jeu reste pure (pas d'I/O) ; tout nouveau message de protocole est ajouté des deux côtés + `docs/protocol.md` + un test.
- Ne jamais committer d'assets sous copyright (voir `docs/adr/0001-architecture.md`).
