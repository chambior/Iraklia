# Board and maps — format v1

A map file (`server/src/iraklia/maps/<n>p.json`) is also the content of the `board` field
of the protocol's `board` message.

## Hex grid

Integer coordinates `(x, y)`. The six neighbors of `(x, y)` are:

    (x+1, y)  (x-1, y)  (x, y+1)  (x, y-1)  (x+1, y+1)  (x-1, y-1)

This is a standard axial grid with the `r` axis flipped (`r = -y`). Distance between two hexes
with `dx = x1-x2`, `dy = y1-y2`: `max(|dx|, |dy|)` if `dx·dy > 0`, otherwise `|dx| + |dy|`.

Screen position ("pointy-top" hexagons, `s` = radius):

    px = √3 · s · (x − y/2)        py = 1.5 · s · y        (y pointing down)

Then the board is **rotated 60° counterclockwise** on screen, to match the orientation of the
physical board (setup diagrams in the rulebook): `px' = px/2 + py·√3/2`, `py' = −px·√3/2 + py/2`.

## Fields

| Field     | Content |
|-----------|---------|
| `version` | `1` |
| `players` | number of players (2–5) |
| `tiles`   | `{x, y, kind: "sea", horn: bool}` or `{x, y, kind: "land", island: id}`; hexes off the board are absent |
| `islands` | `{id, tiles: [[x, y], …], horns, owner}`; `horns` = cornucopias, `owner` = starting player (0 = neutral) |
| `fleets`  | `{player, x, y}`: starting fleets (on sea hexes) |
| `armies`  | `{player, island}`: starting armies |

Players: 1 purple, 2 yellow, 3 blue, 4 red, 5 green.

## Available maps

![5-player map](img/map5.png)

(Screenshot: `iraklia-client --board server/src/iraklia/maps/5p.json --screenshot docs/img/map5.png`)

- **5 players**: 91 hexes (hexagon of radius 5), 13 islands, 2 fleets per player. Converted from the old
  `.pcm` format with `tools/convert_pcm.py`.
- **4 players**: irregular hexagon of 69 hexes (sides of 4 and 6 hexes, 11 rows), 10 islands
  (8 for players, 2 neutral), 6 cornucopias at sea in the six corners.

  ![4-player map](img/map4.png)

- **3 players** and **2 players**: "almond" board of 47 hexes (11 rows of 2 to 7 hexes), 4 cornucopias
  at sea in the corners, 8 islands. With 2 players, the rulebook's islands differ from the 3-player ones: black
  keeps its small island and gets the chain island at the bottom, the third player disappears and their islands
  become neutral.

  ![3-player map](img/map3.png) ![2-player map](img/map2.png)

The 2-, 3- and 4-player maps **reproduce the setup diagrams of the rulebook**
(pp. 7-8): the skeleton (board hexes and corner cornucopias) comes from the old `.pcm` files, whose outline
is exact (47 and 69 hexes); the starting islands, fleets and armies were read hex by hex
from the diagrams (grid detected on the image, checked against the 5-player map: 30 island hexes out of
30 identical). They are described in `tools/make_maps.py`, which generates them
(`py tools/make_maps.py`) and checks each time: 2 islands, 2 fleets (at sea, next to their
islands), 2 armies and 2 gold of income per player (cornucopias on their islands + sea cornucopia under their fleets);
islands that do not touch; a single connected sea. The islands' cornucopias, hidden under the
pieces on the diagrams, follow a rule: a 1-hex island = 2 cornucopias, 2 hexes = 1 cornucopia, 3 hexes
or more = none (which works out to 2 gold per player).

The rulebooks are kept locally in `docs/private/regles/` (ignored by git).
