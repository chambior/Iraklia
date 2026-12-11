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
  Les offrandes (voir plus bas) et les combats (tenir bon, ou battre en retraite quand on est en
  infériorité) ont leur règle propre.

- `beam` (ou `beam:LARGEUR:PROFONDEUR`, 6 et 6 par défaut) : recherche en faisceau sur le tour. Il
  explore des séquences de ses propres actions (au plus PROFONDEUR, en gardant les LARGEUR meilleures
  positions distinctes à chaque étape), juge chaque position par `advantage` et joue la première
  action de la meilleure séquence ; la recherche est refaite à chaque action. Les dés sont tirés avec
  la même graine pour tous les coups comparés. Les offrandes et les combats suivent la règle de
  `heuristic`. Il ne regarde pas encore les tours des adversaires.

## Réglage des poids (`iraklia-tune`)

    build-core\bin\Release\iraklia-tune.exe --generations 120 --population 32 --games 500 --out poids.json
    build-core\bin\Release\iraklia-arena.exe --bots heuristic@poids.json,heuristic

Stratégie d'évolution : à chaque génération, `population` variantes des poids moyens (mutation
multiplicative, `sigma` qui décroît) jouent chacune `games` parties (2 à 5 joueurs en alternance,
sièges tournants) contre des copies des poids moyens ; les meilleurs quarts forment la nouvelle
moyenne. Toutes les variantes d'une génération jouent les mêmes graines. À la fin, la moyenne est
validée sur d'autres graines contre les poids d'origine. `--start` reprend d'un fichier,
`--beam-depth P` règle pour le bot de recherche en faisceau plutôt que pour le bot à un coup. La
Métropole (100) fixe l'échelle et n'est pas réglée.

Un bot prend ses poids d'un fichier avec `@` : `heuristic@fichier.json`, `beam:6:6@fichier.json`.
`bots/weights/tuned-v1.json` est le résultat d'une session (120 générations de 32 variantes, 500
parties : 408 s sur 16 threads).

- `look` (ou `beam:LARGEUR:PROFONDEUR:FINALISTES`, 6, 6 et 6) : comme `beam`, mais les FINALISTES
  meilleures fins de séquence sont jouées jusqu'à son prochain tour : il termine son tour, les
  adversaires jouent avec l'heuristique (offrandes comprises, les siennes aussi), puis il juge la
  position à ce moment-là. Toutes les fins sont comparées au même point du jeu, ce qui règle aussi
  l'écart de comparaison entre « finir son tour » (qui change de cycle) et les autres coups.

## Offrandes (`offerings.hpp`)

Chaque mise est notée : **chance de garder le dieu × valeur du dieu − PO payés**. La valeur d'un dieu
est ce qu'il permet ce cycle :

- une **Métropole** (le 4e type de bâtiment manquant, le 4e Philosophe avec Athéna), et beaucoup
  plus si elle fait gagner ;
- un type de bâtiment qui manque, des recrues (flottes pour Poséidon, troupes pour Arès, Prêtre pour
  Zeus, Philosophe pour Athéna), le revenu d'Apollon (4 PO si on n'a qu'une île, la prospérité pour
  le premier) ;
- Zeus : une **créature clé** de la piste (Pégase, Cyclope, Pan, Chimère) à portée de nos PO ;
- **la phase de partie** : Poséidon et Arès valent plus tôt, Zeus et Athéna plus tard (`early`,
  `late`), Poséidon moins à fort revenu (`rich`) ;
- **la privation** : ce que le dieu permettrait à un adversaire (une Métropole, la victoire) compte
  pour une part `denial` de sa valeur.

Ces critères viennent des principes de jeu donnés par l'utilisateur (voir la mémoire du projet) :
le meilleur dieu équilibre son coût, les opportunités qu'il crée et ce qu'il évite aux autres.
`smart_bids = 0` restaure l'ancienne règle (valeur fixe par dieu) pour comparer.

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

### Poids réglés (`tuned-v1.json`) contre les poids d'origine (4000 parties)

| joueurs | `heuristic@tuned-v1` | `heuristic` (d'origine) |
|---|---|---|
| 2 | 61,3 % | 38,7 % |
| 3 | 40,5 % par siège | 26,1 % par siège |
| 4 | 31,6 % par siège | 18,4 % par siège |
| 5 | 25,5 % par siège | 14,5 % par siège |

L'entraînement n'a vu que 2 et 4 joueurs : le gain se retrouve à 3 et 5. Avec ces poids, la
recherche en faisceau bat encore l'heuristique à un coup (58 % à 2 joueurs, 2000 parties), mais de
moins que lorsque les poids étaient mauvais (61 %) : une partie de ce qu'elle apportait était un
rattrapage d'une mauvaise évaluation. Contre le hasard à 4 joueurs : 49,9 % des parties pour l'heuristique réglée (le hasard : 0,1 %).

Ce que les poids disent : les revenus et les bâtiments isolés comptent beaucoup moins qu'on ne
l'écrivait (revenu 5 → 2,6 ; bâtiment 3 → 0,6), les Philosophes (5 → 8,7), les troupes (2 → 5,2) et
les PO (1 → 1,8) comptent plus. À lire avec prudence : le réglage semble préférer les armées et les
Philosophes à l'économie, pour atteindre vite 2 Métropoles.

### Simulation des tours adverses (poids `tuned-v1`, parties à 2 joueurs, sièges alternés)

| bot | contre | victoires | parties/s |
|---|---|---|---|
| `look` (6, 6, 6) | `beam` | 52,8 % (1000 parties) | ≈ 300 |
| `look` (6, 6, 6) | `heuristic` | 59,6 % (1000 parties) | ≈ 300 |
| `beam:6:6:3` | `beam` | 50,7 % (1500) | ≈ 330 |
| `beam:6:6:15` | `beam` | 53,1 % (1500) | ≈ 250 |
| `beam:10:8:15` | `beam` | 52,4 % (1500) | ≈ 190 |

À 4 joueurs (2 `look`, 2 `beam`) : 26,9 % contre 23,1 % par siège. Le gain est faible (de l'ordre
de 3 points, juste au-dessus du bruit à 1000–1500 parties) : prévoir les réponses de l'heuristique
n'apprend pas grand-chose tant que l'évaluation de la position reste linéaire et peu informée. C'est
l'argument pour la suite : une évaluation apprise donne à la recherche quelque chose à exploiter.

## Offrandes contextuelles et poids v2, v3

Les mises contextuelles, avec les poids `tuned-v1` (4000 parties) : **68,7 %** contre les anciennes
mises à 2 joueurs, 27,9 % contre 22,1 % par siège à 4 joueurs ; les parties durent plus longtemps
(≈ 15 cycles au lieu de 11 à 2 joueurs). Les mises ont ensuite été réglées avec le reste :

- `tuned-v2.json` (100 générations, 2 et 4 joueurs seulement) : 87 % contre v1 à 2 joueurs, mais il
  **perd à 3 joueurs** (27 % contre 39 % par siège) : surajustement aux deux formats entraînés.
- `tuned-v3.json` (100 générations, 2 à 5 joueurs, départ de v2, 522 s) : le meilleur compromis.

| joueurs | v3 contre v1 | v3 contre v2 |
|---|---|---|
| 2 | 78,5 % | 30,0 % (v2 meilleur) |
| 3 | 33,2 % par siège (égalité) | 50,0 % par siège |
| 4 | 33,1 % par siège | 30,7 % par siège |
| 5 | 32,1 % par siège | 21,8 % par siège |

Ce que le réglage a changé : le **revenu pèse beaucoup plus** (2,6 → 10,3 ; 13,4 en v2), les
Philosophes un peu moins (8,7 → 3,4), la privation des adversaires est montée à 0,79 (v2 : 0,96). Ça
va dans le sens du principe « l'économie d'abord, empêcher les autres ensuite ». Les poids de
`Weights` par défaut restent ceux écrits à la main ; pour jouer le meilleur bot, utiliser
`heuristic@bots/weights/tuned-v3.json` (ou `look@…`).

### À surveiller

- **Sièges déséquilibrés : c'est la position de départ, pas l'ordre du tour.** Entre bots identiques
  (v3, 6000 parties à 4 joueurs), les victoires vont à 21 %, 16 %, 26 % et 37 % selon le siège. En
  permutant les sièges 1↔4 et 2↔3 dans une copie de la carte (îles, flottes et armées de départ),
  l'avantage suit la position : 37 %, 25 %, 17 % et 21 %. Le défaut n'est donc ni dans les règles
  ni dans l'ordre des offrandes (aléatoire au 1er cycle) : certaines positions de départ valent
  plus que d'autres. Les départs ont tous 2 PO de revenu, mais les uns les tirent des îles seules
  (corne de 2 sur une île d'une case), les autres d'une île et d'une corne en mer sous une flotte :
  ce dernier revenu est convoité. Mesuré sur 200 parties (v3, 4 joueurs) : les bots ne quittent
  eux-mêmes leur corne en mer que 93 fois ; les adversaires en prennent 1 769 (déplacements de
  flottes 451, Polyphème 302, flottes recrutées sur la case 289, Sirène 257, Kraken 251, Chimère
  129, Zéphyr 85). C'est le « classique » de `docs/strategy.md` : Poséidon tôt pour prendre les
  cornes en mer des autres. C'est cohérent avec le jeu
  physique, où le placement donne un avantage ; à 2, 3, 4 et 5 joueurs, les positions qui gagnent
  plus sont toujours celles dont tout le revenu vient des îles. Les taux par siège de l'arène sont
  donc des taux par position ; les comparaisons de bots, elles, sont faites sièges tournants.
- Le bot qui connaît la menace reste un bot : les mesures sont bots contre bots, pas contre un humain.

## Où on en est, et la suite

Fait : arène, bots `random` / `heuristic` / `beam` / `look`, évaluation réglée par auto-jeu
(`tuned-v3.json`), offrandes contextuelles. Les principes de jeu qui les guident sont dans
`docs/strategy.md`. Pas de test contre un humain à ce jour.

Reste à faire, dans l'ordre que je recommande :

1. **Menaces militaires** : grosse armée, Pégase et conquête d'une cité adverse (dans l'évaluation
   et dans le choix des coups) ; défendre ses cornes en mer (les bots ne les quittent presque
   jamais d'eux-mêmes, mais se les font prendre) et prendre celles des autres avec Poséidon en
   début de partie (classique).
2. **Voies de victoire multiples** : récompenser le fait d'en avoir plusieurs ouvertes, et la
   menace de victoire en un tour d'un adversaire (Athéna : 2 Philosophes + 3 bâtiments).
3. **Jouer contre un bot** avec le client existant (aucun bot n'est encore branché au serveur ;
   `server/src/iraklia/bot.py` est l'ancien robot Python).
4. **Évaluation par réseau de neurones**, entraînée sur le GPU à partir de parties de l'arène
   (le C++ joue et enregistre, PyTorch entraîne, le C++ évalue le réseau exporté). À faire une fois
   que les parties d'entraînement ressemblent à de vraies parties.
5. Recommencer le réglage (`iraklia-tune`) après chaque changement de l'évaluation, sur les 4
   formats (2 à 5 joueurs), et vérifier contre les versions précédentes (`tuned-v1/2/3`).

## Menaces militaires (branche `bots-menaces`, expérimental)

Critères ajoutés à l'évaluation (`Threat`, `conquest_threat`) : plus grosse armée (`big_army`),
cité adverse (Métropole) prenable par une armée plus forte que sa défense, atteinte par une chaîne
de flottes (Arès) ou par Pégase visible et payable (`conquest`, doublé si la prise fait gagner),
voies de victoire ouvertes au-delà de la première (`paths` : 3 types de bâtiments, 2 Philosophes, une
conquête possible). Les offrandes en tiennent compte : Arès quand la conquête passe par lui, Zeus pour
chercher Pégase avec une grosse armée face à une cité plus faible (`threat_bid`).

Fréquence (200 parties, v3) : une cité adverse plus faible que la plus grosse armée dans 17 à 24 %
des positions, atteignable par Arès dans 2 à 5 %, par Pégase dans 0,2 à 0,3 % ; 171 des 911
Métropoles gagnées à 2 joueurs sont prises à un adversaire.

Résultats : réglage `tuned-v4.json` (90 générations depuis v3, 876 s) : 0,996 contre v3, aucun
gain. Contre v3 privé de ces critères : `heuristic` 26,1 % contre 23,9 % par siège à 4 joueurs
(4000 parties) ; `look` 27,5 % contre 22,5 % à 4 joueurs mais 46,4 % à 2 joueurs (1200 parties).
Gain incertain, évaluation deux fois plus lente : laissé hors de `main`. Le bot à un coup ne sait
pas préparer une conquête (chaîne de flottes, puis Arès) ; une recherche sur plusieurs tours ou une
évaluation apprise en tireraient peut-être plus.
