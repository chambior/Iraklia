# Protocole Iraklia — version 1

**Transport** : WebSocket, messages binaires (`ws://` en dev, `wss://` derrière un reverse proxy en prod).
**Encodage** : MessagePack. Chaque message est une map :

| Champ  | Type   | Description                      |
|--------|--------|----------------------------------|
| `v`    | int    | Version du protocole (actuel : 1) |
| `type` | string | Type de message                   |
| …      |        | Champs propres au type            |

Un message mal formé ou de version inconnue reçoit un `error` ; la connexion reste ouverte.

## Messages

| type    | Sens            | Champs        | Rôle                          |
|---------|-----------------|---------------|-------------------------------|
| `ping`  | client → serveur | `seq: int`    | Test de liaison               |
| `pong`  | serveur → client | `seq: int`    | Réponse à `ping` (même `seq`) |
| `error` | serveur → client | `reason: str` | Rejet d'un message            |
| `get_board` | client → serveur | `players: int` | Demande la carte de ce nombre de joueurs (`error` si indisponible) |
| `board` | serveur → client | `board: map` | Carte au format de `docs/board.md` |

## À venir

Authentification (clé Ed25519, défi/signature), lobby, snapshots d'état, actions de jeu.
Toute modification incompatible incrémente `v`.

Implémentations de référence : `server/src/iraklia/protocol.py`, `client/src/protocol.hpp`.
