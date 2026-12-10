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

Joueurs : 1 violet, 2 jaune, 3 bleu, 4 rouge, 5 vert.

## Cartes disponibles

![Carte à 5 joueurs](img/map5.png)

(Capture : `iraklia-client --board server/src/iraklia/maps/5p.json --screenshot docs/img/map5.png`)

- **5 joueurs** : 91 cases (hexagone de rayon 5), 13 îles, 2 flottes par joueur. Issue de l'ancien
  format `.pcm` via `tools/convert_pcm.py`.
- **4 joueurs** : hexagone de rayon 4 (61 cases), 10 îles (8 de joueurs, 2 neutres à 2 cornes),
  symétrie centrale.

  ![Carte à 4 joueurs](img/map4.png)

- **3 joueurs** et **2 joueurs** : plateau en « amande » (51 cases), 8 îles. À 2 joueurs ce sont
  les mêmes îles : les places 1 et 2 sont les anciens joueurs 1 et 3 ; les îles du joueur du milieu
  deviennent neutres.

  ![Carte à 3 joueurs](img/map3.png) ![Carte à 2 joueurs](img/map2.png)

Les cartes à 2, 3 et 4 joueurs sont des **mises en place originales** d'Iraklia, inspirées des
schémas du livret (p. 7-8) : les anciens fichiers `.pcm` à 3 et 4 joueurs étaient irrécupérables
(numéros d'îles décalés entre la grille et la table, tailles incohérentes). Elles sont décrites
dans `tools/make_maps.py`, qui les génère (`py tools/make_maps.py`) et vérifie à chaque fois :
2 îles, 2 flottes (en mer, voisines de leurs îles), 2 armées et 2 PO de revenu par joueur ; des
îles qui ne se touchent pas ; une mer d'un seul tenant. Îles de 1 case = 2 cornes, de 2 cases =
1 corne, de 3 cases ou plus = aucune.
