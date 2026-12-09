# Journal des parties

Le serveur enregistre chaque partie dans `logs/games/<date UTC>-<salon>.jsonl` (un objet JSON par
ligne ; dossier ignoré par git). Désactivable avec `--no-game-logs`, dossier réglable avec
`--game-logs DIR`. Le but à terme : apprendre des parties de vrais joueurs pour fabriquer de
meilleurs bots.

Champs communs : `seq` (1, 2, 3…), `t` (secondes epoch), `room`, `kind`.

| `kind` | Champs en plus |
|---|---|
| `start` | `players`, `names` (par siège), `bots` (par siège), `seed`, `events` |
| `action` | `player`, `action` (même JSON que sur le réseau), `events` produits |
| `rejected` | `player`, `action`, `reason` : coups refusés par le moteur |

`bots[i]` est vrai si le nom du siège commence par `robot` (convention des bots de test) : on
peut ainsi ne garder que les coups des humains.

## Rejouer une partie

La graine et les actions acceptées suffisent, dés compris :

```python
rng = random.Random(start["seed"])
state, _ = new_game(load_map(start["players"]), rng)
for e in entries:
    if e["kind"] == "action":
        state, _ = apply(state, decode_action(e["action"]), rng)
```

Un coup refusé ne consomme jamais de dés (le générateur est restauré), donc `rejected` peut être
ignoré pour rejouer. Il reste utile : il montre ce que les joueurs essaient de faire et que la
règle interdit (bon indicateur de confusion d'interface).

`test_recorded_game_can_be_replayed_exactly` (tests/test_lobby.py) garantit cette propriété.

## Pour entraîner des bots

Chaque `action` avec `bots[player-1] == false` est un exemple « état → coup » : l'état s'obtient en
rejouant le journal jusque-là. Les coups refusés sont des contre-exemples.
