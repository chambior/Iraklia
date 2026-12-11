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

La graine et les actions acceptées suffisent, dés compris (`rng` vaut `"pcg32"` : le hasard du cœur
C++ ; les journaux plus anciens, sans ce champ, viennent du moteur Python et ne se rejouent plus) :

```python
game = core.new_game(load_board(start["players"]), start["seed"])
for e in entries:
    if e["kind"] == "action":
        game.apply(json.dumps(e["action"]))
```

Un coup refusé ne consomme jamais de dés, donc `rejected` peut être ignoré pour rejouer. Il reste utile : il montre ce que les joueurs essaient de faire et que la
règle interdit (bon indicateur de confusion d'interface).

`test_recorded_game_can_be_replayed_exactly` (tests/test_lobby.py) garantit cette propriété.

## Pour entraîner des bots

Chaque `action` avec `bots[player-1] == false` est un exemple « état → coup » : l'état s'obtient en
rejouant le journal jusque-là. Les coups refusés sont des contre-exemples.
