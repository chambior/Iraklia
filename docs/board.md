# Plateau et cartes — format v1

Un fichier de carte (`server/src/iraklia/maps/<n>p.json`) est aussi le contenu du champ `board`
du message `board` du protocole.

## Grille hexagonale

Coordonnées entières `(x, y)`. Les six voisins de `(x, y)` sont :

    (x+1, y)  (x-1, y)  (x, y+1)  (x, y-1)  (x+1, y+1)  (x-1, y-1)

C'est une grille axiale standard dont l'axe `r` est inversé (`r = -y`). Distance entre deux cases
avec `dx = x1-x2`, `dy = y1-y2` : `max(|dx|, |dy|)` si `dx·dy > 0`, sinon `|dx| + |dy|`.

Positionnement à l'écran (hexagones « pointe en haut », `s` = rayon) :

    px = √3 · s · (x − y/2)        py = 1,5 · s · y        (y vers le bas)

Puis le plateau est **tourné de 60° dans le sens anti-horaire** à l'écran, pour retrouver l'orientation du
plateau réel (schémas de mise en place du livret) : `px' = px/2 + py·√3/2`, `py' = −px·√3/2 + py/2`.

## Champs

| Champ     | Contenu |
|-----------|---------|
| `version` | `1` |
| `players` | nombre de joueurs (2–5) |
| `tiles`   | `{x, y, kind: "sea", horn: bool}` ou `{x, y, kind: "land", island: id}` ; les cases hors plateau sont absentes |
| `islands` | `{id, tiles: [[x, y], …], horns, owner}` ; `horns` = cornes d'abondance, `owner` = joueur de départ (0 = neutre) |
| `fleets`  | `{player, x, y}` : flottes de départ (sur des cases de mer) |
| `armies`  | `{player, island}` : armées de départ |

Joueurs : 1 noir, 2 jaune, 3 bleu, 4 rouge, 5 vert.

## Cartes disponibles

![Carte à 5 joueurs](img/map5.png)

(Capture : `iraklia-client --board server/src/iraklia/maps/5p.json --screenshot docs/img/map5.png`)

- **5 joueurs** : 91 cases (hexagone de rayon 5), 13 îles, 2 flottes par joueur.
- 3 et 4 joueurs : **à refaire**. Les anciens fichiers `.pcm` contenaient des incohérences (numéros
  d'îles décalés entre la grille et la table, coordonnées hors plateau) ;
  `tools/convert_pcm.py` les refuse.

La carte à 5 joueurs vient de l'ancien format `.pcm` via `tools/convert_pcm.py`.
