# ADR 0001 — Architecture générale

**Statut** : accepté

- **Serveur Python** : le jeu est au tour par tour, plateau ≤ 16×16 ; Python suffit, y compris le pathfinding.
- **Logique pure** : `apply(state, action) -> (state, events)`, sans I/O, testée par pytest ; le réseau est une couche mince.
- **Serveur autoritaire** : le client envoie des intentions, jamais d'état.
- **Client C++20** : SFML 3 (plateau) + Dear ImGui via imgui-sfml (interface, debug).
- **WebSocket + MessagePack** : même modèle que JSON, plus compact, géré nativement par nlohmann/json ; format documenté dans `docs/protocol.md`.
- **TLS** : délégué à un reverse proxy (`wss://`), le client est compilé sans TLS pour l'instant (IXWebSocket `USE_TLS=OFF`).
- **Assets** : tous originaux ou sous licence libre ; aucun asset d'un éditeur dans le dépôt. Nom du projet distinct de la marque du jeu inspirateur.
