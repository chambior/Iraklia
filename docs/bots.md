# Bots et arène

Les bots vivent dans `bots/` (C++23, au-dessus du cœur de règles : `legal_actions`, `apply`) et ne
dépendent ni du réseau ni de Python. Plan et raisons : `docs/adr/0003-coeur-cpp.md`.

## L'arène

    cmake -S core -B build-core -G "Visual Studio 17 2022"
    cmake --build build-core --config Release --target iraklia-arena
    build-core\bin\Release\iraklia-arena.exe --games 2000 --players 4 --bots heuristic,random

Options : `--games`, `--players` (2 à 5), `--bots a,b,…`, `--seed`, `--threads`, `--max-actions`.
Les bots listés tournent d'une partie à l'autre sur les sièges (siège *i*, partie *g* : bot
*(i + g)* modulo la liste), pour que la place ne favorise personne. Une partie ne dépend que de sa
graine (`seed + numéro de partie`) : le résultat ne change pas avec le nombre de threads. Le hasard
du jeu (dés, pioche) et celui des bots sont deux flux séparés.

La sortie donne le taux de victoire par bot (une victoire à égalité est partagée) et par siège, la
vitesse (≈ 10 000 parties/s à 2–4 joueurs sur 16 threads) et le code de sortie vaut 1 si un bot a
joué un coup refusé.

## Bots

- `random` : un coup légal au hasard, en passant la main dans 7 % des cas seulement (sinon il
  termine presque toujours son tour sans rien faire).
- `heuristic` : pour chaque coup légal, joue-le sur une copie de l'état (dés tirés au hasard, les
  mêmes pour tous les coups comparés) et garde celui qui améliore le plus `advantage` (score du
  joueur moins moyenne des autres). Il termine son tour quand plus aucun coup n'améliore la position.
  Les offrandes et les combats ont leur règle propre (valeur de chaque dieu moins le prix de la mise ;
  battre en retraite quand on est en infériorité).

- `beam` (ou `beam:LARGEUR:PROFONDEUR`, 6 et 6 par défaut) : recherche en faisceau sur le tour. Il
  explore des séquences de ses propres actions (au plus PROFONDEUR, en gardant les LARGEUR meilleures
  positions distinctes à chaque étape), juge chaque position par `advantage` et joue la première
  action de la meilleure séquence ; la recherche est refaite à chaque action. Les dés sont tirés avec
  la même graine pour tous les coups comparés. Les offrandes et les combats suivent la règle de
  `heuristic`. Il ne regarde pas encore les tours des adversaires.

## Évaluation (`evaluation.hpp`)

Un score par joueur : Métropoles, types de bâtiments possédés (4 = une Métropole), Philosophes,
îles, revenu, PO (plafonnés), troupes, flottes, Prêtres ; une victoire ajoute 1000. Les poids sont
écrits à la main : l'étape suivante est de les régler par auto-jeu, puis de les remplacer par un
réseau entraîné sur les parties de l'arène.

## Premières mesures (graines 1 à 2000)

| joueurs | heuristic contre random | parties/s |
|---|---|---|
| 2 | 95,8 % (hasard 4,2 %) | ≈ 9 300 |
| 3 | 50,7 % (hasard 16 %) | ≈ 9 400 |
| 4 | 49,5 % (hasard 0,5 %) | ≈ 6 200 |
| 5 | 39,8 % (hasard 0,2 %) | ≈ 4 200 |

(Un seul heuristique contre 1, 2, 3 ou 4 hasards : le taux est celui de l'ensemble des sièges
heuristiques ; à 3 joueurs le siège heuristique gagne 50,7 % des parties sur 3 000 sièges.)

Une partie d'heuristiques dure ≈ 11 cycles contre ≈ 23 pour des bots au hasard. Entre heuristiques,
les sièges ne sont pas équilibrés à 4 joueurs (≈ 24 %, 20 %, 25 %, 31 %) : à vérifier plus tard,
avec plus de parties, avant de conclure à un biais du plateau ou de l'ordre des offrandes.

### La recherche en faisceau contre l'heuristique à un coup (2000 parties)

| bot | joueurs | victoires | parties/s |
|---|---|---|---|
| `beam:3:3` | 2 | 53,8 % | ≈ 2 150 |
| `beam` (6, 6) | 2 | 61,4 % | ≈ 720 |
| `beam:12:10` | 2 | 64,8 % | ≈ 310 |
| `beam` (2 sièges) contre `heuristic` (2 sièges) | 4 | 31,9 % contre 18,1 % par siège | ≈ 320 |

Chercher plus large et plus profond aide, avec des rendements décroissants : le plafond est surtout
celui de l'évaluation, que les prochaines étapes remplacent.
