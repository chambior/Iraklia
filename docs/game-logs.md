# Journal des parties

Le serveur enregistre chaque partie dans `logs/games/<date UTC>-<salon>.jsonl` (un objet JSON par
ligne ; dossier ignoré par git). Désactivable avec `--no-game-logs`, dossier réglable avec
`--game-logs DIR`. Le but à terme : apprendre des parties de vrais joueurs pour fabriquer de
meilleurs bots.

Champs communs : `seq` (1, 2, 3…), `t` (secondes epoch), `room`, `kind`.

| `kind` | Champs en plus |
|---|---|
| `start` | `players`, `names` (par siège), `bots` (par siège), `seed`, `rules`, `events` |
| `join` | `players`, `seat`, `name`, `token`, `rules` (celles du salon) : un siège pris. **Le jeton est un secret** : le journal doit rester privé |
| `connect` / `disconnect` | `seat`, `reconnect` (connexion seulement) : arrivées et départs des joueurs |
| `invalid` | `seat`, `reason`, `size`, `head` (200 premiers octets en hexadécimal) : message réseau illisible d'un joueur assis |
| `action` | `player`, `action` (même JSON que sur le réseau), `events` produits |
| `rejected` | `player`, `action`, `reason` : coups refusés (par le moteur, ou avant lui : mal formés, pas le bon joueur) ; une annulation refusée a `action` = `{"_": "Undo"}` |
| `undo` | `player`, `all` (« Recommencer le tour »), `undone` (les coups annulés, du plus récent au plus ancien : `seq` de leur ligne `action` et `action`), `cycle`, `state` (l'état auquel on revient, complet : même format que `snapshot`), `events` (le `TurnRewound` envoyé aux joueurs). Voir `docs/annulation.md` |

`bots[i]` est vrai si le nom du siège commence par `robot` (convention des bots de test) : on
peut ainsi ne garder que les coups des humains.

## Rejouer une partie

La graine et les actions acceptées suffisent, dés compris (`rng` vaut `"pcg32"` : le hasard du cœur
C++ ; les journaux plus anciens, sans ce champ, viennent du moteur Python et ne se rejouent plus) :

```python
rules = start.get("rules") or first_join.get("rules") or {"version": "1.0.2"}  # journaux d'avant la 1.0.3
game = core.new_game(load_board(start["players"]), start["seed"], json.dumps(rules))
for e in entries:
    if e["kind"] == "action":
        game.apply(json.dumps(e["action"]))
```

**Annulations** (1.0.5) : les coups annulés **restent** dans le journal, suivis d'une ligne `undo`.
Le hasard a avancé pendant eux (un remélange de la Chimère, par exemple) et n'est pas remis en arrière :
pour retrouver la partie, on rejoue chaque `action`, puis à chaque `undo` on reprend l'état `state`
qu'il décrit (ou, comme le serveur, l'état d'avant les `len(undone)` derniers coups réversibles), sans
toucher au hasard (`State.restore`) :

```python
saved = []  # états d'avant chaque coup réversible du dieu en cours
for e in entries:
    if e["kind"] == "action":
        before = game.copy()
        _, step = game.apply_turn(json.dumps(e["action"]))
        saved = saved + [before] if step == "reversible" else []
    elif e["kind"] == "undo":
        n = len(e["undone"])
        game.restore(saved[-n])
        del saved[-n:]
```

Un coup refusé ne consomme jamais de dés, donc `rejected` peut être ignoré pour rejouer. Il reste utile : il montre ce que les joueurs essaient de faire et que la
règle interdit (bon indicateur de confusion d'interface).

`test_recorded_game_can_be_replayed_exactly` (tests/test_lobby.py) garantit cette propriété.

## Pour entraîner des bots

Chaque `action` avec `bots[player-1] == false` est un exemple « état → coup » : l'état s'obtient en
rejouant le journal jusque-là. Les coups refusés sont des contre-exemples.

## Reprise après un redémarrage

Au démarrage, le serveur relit le dossier des journaux (`--game-logs`) et **reprend** chaque salon
dont la partie n'est pas terminée : les sièges et jetons viennent des lignes `join`, la partie est
rejouée depuis `seed`, les `action` et les `undo` (chaque annulation doit redonner exactement son
`state`, sinon le salon n'est pas repris ; la pile d'annulation repart vide). Les joueurs se reconnectent avec leur jeton (le client le
garde) et retrouvent l'état exact. Le journal continue dans le même fichier. Ne sont pas repris :
les parties terminées (`GameWon`), les journaux sans `rng` (ancien moteur) ou sans lignes `join`
(d'avant les jetons), les salons jamais démarrés qui n'ont pas servi depuis 24 h et les parties
commencées sans activité depuis 72 h (abandonnées : sinon leur nom de salon resterait pris pour
toujours). Au plus `MAX_ROOMS` (200) salons sont repris, les plus récemment actifs d'abord ; en
marche, quand la limite est atteinte, le serveur oublie les salons terminés ou inactifs depuis ces
mêmes délais pour en ouvrir de nouveaux. Un journal illisible (octets abîmés, ligne qui n'est pas un
objet, salon sans nom) est ignoré avec un avertissement : il n'empêche jamais le serveur de démarrer.

Limite : la reprise rejoue les actions avec le code **actuel** du cœur C++. Si une correction change
une règle ou le hasard (`core/`), les anciennes parties peuvent ne plus se rejouer à l'identique ;
une correction du réseau ou des salons (`server/`) est sans risque. Garde-fou : chaque coup rejoué
doit redonner exactement les `events` notés dans le journal ; sinon le salon n'est **pas** repris
(avertissement « ne redonne pas les mêmes événements » dans les logs du serveur) plutôt que de
reprendre une partie faussée. La mise en place (événements de la ligne `start`) est vérifiée de même.

Limite connue : un coup est écrit au journal juste après avoir été joué. Après un arrêt brutal entre
les deux, la partie reprend sans ce dernier coup (le joueur le rejoue).

**Confidentialité** : les lignes `join` contiennent les **jetons de siège** (ils permettent de prendre
la place d'un joueur dans une partie en cours). Le serveur crée le dossier en 700 et les fichiers en
600 (Unix). Avant de partager un journal (analyse, bots), retirer les champs `token`.
