# ADR 0001 — Overall architecture

**Status**: accepted

- **Python server**: the game is turn-based, board ≤ 16×16; Python is enough, pathfinding included.
- **Pure logic**: `apply(state, action) -> (state, events)`, no I/O, tested with pytest; networking is a thin layer.
- **Authoritative server**: the client sends intentions, never state.
- **C++20 client**: SFML 3 (board) + Dear ImGui via imgui-sfml (interface, debug).
- **WebSocket + MessagePack**: same model as JSON, more compact, handled natively by nlohmann/json; format documented in `docs/protocol.md`.
- **TLS**: delegated to a reverse proxy (`wss://`); the client is built without TLS for now (IXWebSocket `USE_TLS=OFF`).
- **Assets**: all original or under a free license; no publisher assets in the repository. The project name differs from the trademark of the game that inspired it.
