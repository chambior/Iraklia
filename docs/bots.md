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

1. **Menaces militaires** : premier essai sur la branche `bots-menaces` (gain incertain, voir la
   fin de `docs/bots.md` sur cette branche). Défendre ses cornes en mer (les bots ne les quittent
   presque jamais d'eux-mêmes, mais se les font prendre) et prendre celles des autres avec
   Poséidon en début de partie (classique).
2. **Voies de victoire multiples** : récompenser le fait d'en avoir plusieurs ouvertes, et la
   menace de victoire en un tour d'un adversaire (Athéna : 2 Philosophes + 3 bâtiments).
3. **Jouer contre un bot** avec le client existant (aucun bot n'est encore branché au serveur ;
   `server/src/iraklia/bot.py` est l'ancien robot Python).
4. **Évaluation par réseau de neurones**, entraînée sur le GPU à partir de parties de l'arène
   (le C++ joue et enregistre, PyTorch entraîne, le C++ évalue le réseau exporté). À faire une fois
   que les parties d'entraînement ressemblent à de vraies parties.
5. Recommencer le réglage (`iraklia-tune`) après chaque changement de l'évaluation, sur les 4
   formats (2 à 5 joueurs), et vérifier contre les versions précédentes (`tuned-v1/2/3`).

## Réseau de valeur (branche `bots-reseau`, expérimental)

Un petit réseau (perceptron 950 → 256 → 128 → 1) estime la part de victoire d'un joueur à partir
de la position, vue par lui (`features.hpp` : joueurs dans l'ordre relatif, îles, mers, piste des
créatures, phase). Il est entraîné sur le GPU, puis évalué en C++ sur le CPU.

    :: une fois : l'environnement d'entraînement (PyTorch avec CUDA)
    py -m venv nn\.venv
    nn\.venv\Scripts\python -m pip install numpy
    nn\.venv\Scripts\python -m pip install torch --index-url https://download.pytorch.org/whl/cu130
    :: données : 30 000 parties de v3 (≈ 3 Go, régénérables, ignorées par git)
    build-core\bin\Release\iraklia-selfplay.exe --games 30000 --sample 0.03 --bots heuristic@bots/weights/tuned-v3.json --weights bots/weights/tuned-v3.json --out nn/data/v1.bin
    :: entraînement (quelques secondes sur une RTX 4070 Ti Super) et export
    nn\.venv\Scripts\python nn/train.py nn/data/v1.bin --out bots/weights/value-v1.bin
    :: jouer avec : nom@poids.json#réseau.bin (les offrandes gardent leurs poids)
    build-core\bin\Release\iraklia-arena.exe --players 2 --bots look@bots/weights/tuned-v3.json#bots/weights/value-v1.bin,look@bots/weights/tuned-v3.json

`iraklia-selfplay` joue des parties (2 à 5 joueurs, 3 % de coups au hasard pour varier), garde 3 %
des positions, une fois par joueur, avec sa part de victoire finale comme cible. Il enregistre aussi
l'avantage selon l'évaluation écrite à la main, pour comparer.

**Qualité de prédiction** (validation, perte logistique) : prédiction constante 1/joueurs 0,562 ;
évaluation écrite à la main (v3, régression logistique) 0,484 ; **réseau 0,467**. Le réseau prédit
mieux le vainqueur, mais surapprend vite (meilleure époque : la 3e) : les positions d'une même partie
sont corrélées.

**En jeu** (`value-v1.bin`) :

| bot | contre | joueurs | résultat | parties |
|---|---|---|---|---|
| `heuristic` + réseau | `heuristic` v3 | 2 | 45,9 % | 1000 |
| `heuristic` + réseau + 0,3 à 3 x main | `heuristic` v3 | 2 | 46 à 49 % | 600 |
| `look` + réseau | `look` v3 | 2 | **56,8 %** | 1500 |
| `look` + réseau | `look` v3 | 4 | 24,2 % contre 25,8 % par siège | 800 |

Le réseau aide quand il juge toujours au même moment du jeu (`look` : au début de son tour suivant),
pas quand il doit départager deux coups voisins au milieu d'un tour (`heuristic`). Le gain se voit à
2 joueurs, pas à 4. Avec le réseau, `look` tourne à ≈ 10 parties/s (16 threads) ; l'inférence ne
parcourt que les entrées non nulles de la première couche.

**Prédiction par nombre de joueurs** (validation, perte logistique : réseau / évaluation à la main /
constante) : 2 joueurs 0,563 / 0,579 / 0,693 ; 3 joueurs 0,500 / 0,518 / 0,637 ; 4 joueurs 0,470 /
0,487 / 0,562 ; 5 joueurs 0,428 / 0,445 / 0,500. Le réseau prédit mieux partout, avec le même écart :
l'absence de gain à 4 joueurs en jeu ne vient pas de la qualité de prédiction, mais de l'usage qu'en
fait la recherche.

**Essai : positions de début de tour seulement** (`--when turns`, 25 000 parties, 1,47 million de
positions) : même qualité de prédiction (0,467) ; en jeu, 51,4 % contre le réseau v1 à 2 joueurs
(1200 parties, égalité) et 22,3 % contre 27,7 % par siège pour `look` v3 à 4 joueurs (800 parties) :
pas retenu.

### Itération 1 : `value-v2.bin`

Le bot au réseau génère ses propres parties, puis un nouveau réseau apprend sur les anciennes et les
nouvelles données :

    build-core\bin\Release\iraklia-selfplay.exe --games 30000 --sample 0.03 --seed 3 --bots look@bots/weights/tuned-v3.json#bots/weights/value-v1.bin --weights bots/weights/tuned-v3.json --out nn/data/iter1.bin
    nn\.venv\Scripts\python nn/train.py nn/data/iter1.bin nn/data/v1.bin --out bots/weights/value-v2.bin --epochs 8

La génération prend ≈ 90 minutes (≈ 6 parties/s) pour 807 000 positions ; l'entraînement prend
quelques secondes.

Prédiction (validation, réseau / évaluation à la main / constante) :

| joueurs | réseau | évaluation à la main | constante |
|---|---|---|---|
| 2 | 0,548 | 0,565 | 0,693 |
| 3 | 0,502 | 0,522 | 0,637 |
| 4 | 0,466 | 0,486 | 0,562 |
| 5 | 0,425 | 0,442 | 0,500 |

En jeu (`look` + réseau, poids v3) :

| réseau | contre | joueurs | résultat | parties |
|---|---|---|---|---|
| v2 (iter1 + v1) | v1 | 2 | **55,8 %** | 1200 |
| v2a (iter1 seul) | v1 | 2 | 49,2 % | 1200 |
| v2 | `look` v3 sans réseau | 4 | **27,6 %** contre 24,1 % par siège | 800 |
| v2a | `look` v3 sans réseau | 4 | 24,2 % contre 25,3 % par siège | 800 |
| v2 | `look` v3 sans réseau | 2 | 55,0 % | 1000 |
| v2 | `look` v3 sans réseau | 3 | **40,8 %** contre 29,6 % par siège | 900 |

Garder les anciennes données compte : v2a, qui n'apprend que sur les nouvelles parties, n'est pas
meilleur que v1. v2 progresse contre v1, et c'est le premier réseau qui gagne aussi à 4 joueurs.
### Itération 2 : `value-v3.bin`

Même recette : 30 000 parties de `look` + v2 (`--seed 4`, `nn/data/iter2.bin`), puis un entraînement
sur les trois jeux de données :

    nn\.venv\Scripts\python nn/train.py nn/data/iter2.bin nn/data/iter1.bin nn/data/v1.bin --out bots/weights/value-v3.bin --epochs 8

Prédiction (validation, réseau / évaluation à la main / constante) :

| joueurs | réseau | évaluation à la main | constante |
|---|---|---|---|
| 2 | 0,538 | 0,562 | 0,693 |
| 3 | 0,499 | 0,522 | 0,637 |
| 4 | 0,461 | 0,484 | 0,562 |
| 5 | 0,425 | 0,442 | 0,500 |

En jeu (`look` + réseau, poids v3) :

| réseau | contre | joueurs | résultat | parties |
|---|---|---|---|---|
| v3 | v2 | 2 | **53,6 %** | 1200 |
| v3 | v2 (×3) | 4 | **29,7 %** contre 23,4 % par siège | 800 |
| v3 | `look` v3 sans réseau | 4 | **31,5 %** contre 22,8 % par siège | 800 |

Chaque itération gagne contre la précédente. **`look@bots/weights/tuned-v3.json#bots/weights/value-v3.bin`
est le meilleur bot à ce jour.**

### Itération 3 : arrêt

v4 (30 000 parties de `look` + v3, entraîné sur les quatre jeux de données) prédit un peu mieux
(validation 0,457) mais ne gagne plus nettement : 52,1 % contre v3 à 2 joueurs (1200 parties) et
25,8 % contre 24,8 % par siège à 4 joueurs (800 parties), dans le bruit. Pas retenu : la boucle
plafonne avec cet encodage et cette recherche (gains successifs 55,8 %, 53,6 %, 52,1 %).

Pistes : une recherche plus profonde ou mieux guidée par le réseau ; un réseau par nombre de
joueurs, ou un encodage moins lié à la carte (les cases de mer et les îles sont rangées par
identifiant).

## Relire une partie humaine (`iraklia-review`, branche `bots-replay`)

Le serveur enregistre chaque partie avec sa graine (docs/game-logs.md). `iraklia-review` la rejoue
avec le cœur C++, en vérifiant que le moteur produit exactement les événements du journal, puis
compare les joueurs au bot :

    build-core\bin\Release\iraklia-review.exe partie.jsonl --seats 1,3 --out rapport.md

- **Accord coup par coup :** dans la position exacte, le bot aurait-il joué la même action ? (sévère :
  le même tour joué dans un autre ordre compte comme un désaccord).
- **Tours :** pour chaque tour d'un siège étudié, le bot rejoue le tour depuis la même position, avec
  les mêmes dés. Le réseau de valeur (`--net`, v3 par défaut) estime la part de victoire du joueur à la
  fin du tour humain et à la fin du tour du bot. Le rapport liste les plus gros écarts dans les deux
  sens, puis tous les tours.
- **Suivi :** la part de victoire estimée de chaque joueur au début de chaque cycle, ainsi que les
  coups refusés par le moteur.
- **Réseau du bot rejoué :** `--bot look@poids.json` sans `#réseau` jugeait à la main jusqu'au 15/12, alors
  que le bot de la partie jugeait avec son réseau : sur la partie test du 15/12 à 4 joueurs, il ne
  retrouvait que 25 % des mises des bots (3 Apollon au lieu de 16). Depuis, un bot `look`, `beam` ou
  `plan` sans `#` prend le réseau de `--net` (70 % des mises, les 16 Apollon). Les relectures des
  parties tests 1.0.6 et 1.0.7 faites avant ont été faites sans réseau.

Les journaux contiennent les pseudonymes des joueurs : ils restent hors du dépôt (`nn/data/`, ignoré
par git), comme les rapports.

**Première partie relue** (4 joueurs humains, dont 2 bons joueurs étudiés) :
- **Accord :** 20 à 25 % des coups.
- **Ouverture :** aux cycles 1 et 2, le bot mise toujours 0 sur Apollon. Les bons joueurs, eux, prennent
  Poséidon ou Arès, comme le dit docs/strategy.md. Le réseau, appris sur des parties de bots, juge
  Apollon meilleur. C'est probablement un biais de ses données, pas un vrai défaut des joueurs.
- **Grands écarts :** les plus gros sont des tours où le bot construit une métropole (ou une deuxième)
  que le joueur n'a pas faite. Cela reste à confirmer avec les joueurs : erreur du réseau, coup manqué,
  ou action difficile à trouver dans le client.

## Jouer contre un bot sur le serveur (`iraklia-netbot`, branche `bots-replay`)

Le bot rejoint un salon comme un joueur ordinaire. `bots/tools/netbot.py` fait la connexion (protocole
du serveur) et confie chaque décision à `iraklia-netbot` (C++), par des lignes JSON sur l'entrée et la
sortie standard :

    server\.venv\Scripts\python.exe bots/tools/netbot.py --url ws://127.0.0.1:39039 --room duel1 --players 2

Le bot ne voit que la vue du joueur (docs/protocol.md) ; `state_from_view` (bots/src/view.cpp) en
refait un état jouable :
- **Or des adversaires :** suivi à partir des événements, tous publics. Un déplacement payé (Poséidon,
  Arès : 1 PO) se reconnaît à ce qu'aucune créature n'a été achetée dans la même action. Seul le prix
  d'avance du Kraken manque aux événements. Notre propre or, connu, sert de vérification.
- **Cartes cachées :** l'ordre de la pioche des créatures et des dieux cachés est tiré au hasard parmi
  les cartes qui ne sont pas visibles.

Le test « bot réseau » le vérifie sur des parties à 2, 3 et 5 joueurs : pour chaque siège et chaque
position, l'état reconstruit est identique à l'état réel, sauf l'ordre des cartes cachées. Bot par
défaut : poids `tuned-n2` et réseau v4 à 2 joueurs, `tuned-n3` à 3, v3 au-delà, avec le réseau v3
(voir « Entraînement par nombre de joueurs »).

**Un joueur qui décide lui-même (LLM en ligne de commande).** `tools/llm` (`tools/iraklia_llm.py`,
consignes et lancement : [llm-joueur.md](llm-joueur.md)) réutilise ce cerveau sans le laisser choisir :
un état envoyé avec `"observe": true` est seulement suivi (or des adversaires compris), et `{"legal": true}`
renvoie les coups du joueur qui doit décider (`bot_actions`) avec l'or suivi de chaque joueur. L'outil
les montre en texte, numérotés ; le joueur ne voit jamais le protocole.

## Mises : le tour perdu sur Apollon, et les cornes à prendre

La relecture de la partie humaine montre que le bot mise 0 sur Apollon dès le début, quand les bons
joueurs prennent Poséidon ou Arès. Il visait la première place, qui pose une corne gratuitement ; mais
Apollon ne fait avancer ni le contrôle de la carte, ni les conditions de victoire, et il sert surtout à
préparer un gros tour au cycle suivant. Deux poids nouveaux dans `offerings.cpp` :

- `apollo_tempo` (4 par défaut) : Apollon coûte le tour d'action perdu. **Appliqué à 3 et 4 joueurs.**
- `grab` (0 par défaut, désactivé) : Poséidon compte les cornes en mer atteignables dans le tour (3 au
  plus, en se battant si notre flotte est plus forte) ; Arès compte les îles à corne qu'on peut prendre
  par nos chaînes de flottes (2 au plus).

Mesures : un bot modifié contre des bots inchangés (poids v3 ; égalité : 1/joueurs).

| bot | réglage | 2 j. | 3 j. | 4 j. | 5 j. |
|---|---|---|---|---|---|
| `heuristic` (4000 à 6000 parties) | `grab` 1, `apollo_tempo` 4 | 14 % | 43 % | 24 % | 9 % |
| `heuristic` | `apollo_tempo` -2 (plus d'Apollon) | 57 % | | 19 % | 18 % |
| `look` + réseau v3 (500 à 600 parties) | `grab` 1 | | 36 % | 21 % | |
| `look` + réseau v3 | `apollo_tempo` 4 | | **50 %** | 25 % | 17 % |
| `look` + réseau v3 | les deux | | 36 % | 23 % | |

- **À 2 joueurs, Apollon reste bon.** Chacun a deux pions, et chaque pion sur Apollon rapporte son revenu.
  Le bot à 2 joueurs est donc inchangé.
- **La pénalité d'Apollon** gagne nettement à 3 joueurs, est neutre à 4 et fait perdre à 5. On la garde
  à 3 et 4 joueurs.
- **L'estimation des prises est trop optimiste**, même pour `look`, qui joue bien la phase d'action. Elle
  ne compte ni l'or des déplacements et des recrues, ni les adversaires qui misent sur le même dieu, ni
  les cornes reprises au tour suivant.

Note : à 2 joueurs, les mises entre bots sont très sensibles (14 % contre 86 % pour un seul poids
changé). Contre un humain, le bot à 2 joueurs reste à tester.

### Poids v5 (`tuned-v5.json`) : meilleurs à 2 joueurs seulement

`iraklia-tune` relancé depuis v3, avec `apollo_tempo` libre (120 générations, 32 variantes, 500
parties, ≈ 10 minutes) :

    build-core\bin\Release\iraklia-tune.exe --generations 120 --population 32 --games 500 --seed 7 --start bots/weights/tuned-v3.json --out bots/weights/tuned-v5.json

Le réglage monte la valeur du revenu (`income` : 10,3 → 16,2, les cornes d'abondance valent plus) et
la pénalité d'Apollon (4 → 10,7). Remis à la main : `net_scale` à 10 (le réglage se fait sans réseau,
ce poids y dérivait au hasard), `grab` et `hand_mix` à 0.

Avec `heuristic`, contre les poids de départ, la validation donne 1,006 (égalité). Avec `look` + réseau
v3, un bot v5 contre des bots v3 (2000 à 2400 parties au total) :

| joueurs | résultat | égalité |
|---|---|---|
| 2 | **61,1 %** | 50 % |
| 3 | 31,5 % | 33 % |
| 4 | 20,1 % | 25 % |
| 5 | 12,1 % | 20 % |

**Recommandé :** `look@bots/weights/tuned-v5.json#bots/weights/value-v3.bin` à 2 joueurs ;
`look@bots/weights/tuned-v3.json#bots/weights/value-v3.bin` à 3, 4 et 5 joueurs. Un seul jeu de poids
ne convient pas à tous les nombres de joueurs. La suite logique : des poids par nombre de joueurs,
réglés séparément.

## Corrections après un duel contre un humain (mises, pioche cachée)

Une partie à 2 joueurs contre l'auteur (gagnée largement par l'humain) a montré des fautes que
l'auto-jeu ne voyait pas, puisque les bots ont tous les mêmes :
- **Victoire adverse laissée :** il manquait 2 bâtiments à l'humain, donc 2 dieux, et le bot les lui a
  laissés tous les deux. La menace (`threat_on`) compte maintenant, à 2 joueurs, les paires de dieux
  (chaque joueur a deux pions). Une mise sur un dieu qui fait gagner l'adversaire ne compte que s'il
  ne peut plus la dépasser et jouer son coup avec l'or qui lui reste (poids `blocking`).
- **Or du coup décisif misé :** le bot a payé Poséidon 6 et n'avait plus de quoi construire son Port.
  Un dieu est maintenant jugé avec l'or qui reste après la mise (poids `reserve`).
- **Surenchère sur soi-même :** avec un pion libre, c'est le même résultat qu'une mise directe
  ailleurs, en plus cher : interdit. Avec le pion qu'on vient de déloger, c'est une vraie technique
  (l'autre pion, délogé à son tour, peut revenir sur le dieu) : permis.
- **Créatures remplacées sur un seul tirage :** le bot croyait connaître la carte suivante (dans
  l'arène, il voyait même l'ordre réel de la pioche). Il mélange maintenant la pioche et les dieux
  cachés avant de chercher, et juge un remplacement en moyenne sur 8 ordres possibles, sans prolonger
  la séquence après le remplacement.

Mesures (nouveau bot seul contre les anciens ; `look` + réseau v3, poids v5 à 2 joueurs, v3 au-delà) :

| joueurs | parties | nouveau | égalité |
|---|---|---|---|
| 2 | 800 | **53,9 %** | 50 % |
| 3 | 600 | **36,3 %** | 33 % |
| 4 | 600 | **30,9 %** | 25 % |

Avec les poids par défaut, garder l'or fait gagner l'heuristique à 74 % contre elle-même sans cette
règle (4000 parties). L'heuristique mise si bien mieux que l'écart avec la recherche en faisceau tombe
de 57 % à 51 %.

Ensuite, deux autres remarques de la même partie :
- **Polyphème :** le générateur du cœur repousse chaque flotte vers la première case libre. Les bots
  (`bot_actions`, bots/src/moves.cpp) ajoutent pour chaque île les poussées qui coincent le plus de
  flottes adverses (nos flottes d'abord, pour boucher les sorties), vérifiées par `apply`.
- **Bâtiments sans pouvoir trop tôt :** avec `type_progress`, un type de bâtiment ne vaut que par la
  Métropole qu'il rapproche (¼ au premier, tout au 4e), plus son pouvoir, que l'Université n'a pas.
  `look` + réseau, nouveau seul contre les anciens, 800 parties : 52,8 % à 2 joueurs, 24,9 % à 4
  (égalité 25 %), mais **23,6 % à 3** (égalité 33 %). Activé dans tuned-v5 (2 joueurs) seulement.

La rotation des créatures reste au jugement de la recherche : avec assez d'or pour une chance
raisonnable de trouver une carte précise, ou un ou deux essais opportunistes, la règle est trop fine
pour être écrite à la main.
- **Règles du cœur à corriger, puis tout réentraîner :** capture qui complète les 4 bâtiments
  (corrigée en 1.0.1), durée des figurines à 2 joueurs (attendue avec la 1.0.3).

## Entraînement par nombre de joueurs (règles 1.0.1)

Une nuit (`nn/data/night/run.ps1`, données non versionnées), avec `look` partout :
1. **Réglage** (`iraklia-tune --players N`), départ tuned-v5 à 2 joueurs, tuned-v3 au-delà, puis
   arène de 600 parties, un réglé contre les anciens. Retenu seulement s'il dépasse l'égalité de 1,5 point.
2. **Auto-jeu** avec les poids retenus, ~55 min par nombre de joueurs (19 338 parties à 2 joueurs,
   15 807 à 3, 12 738 à 4, 10 857 à 5 ; 3 % des positions gardées).
3. **Réseaux** : un par nombre de joueurs, plus un commun sur les quatre fichiers (8 époques).
4. **Arène** de 800 parties : chaque réseau, seul, contre le réseau v3, avec les poids retenus.

| joueurs | poids réglés contre actuels | réseau du nombre | réseau commun | égalité |
|---|---|---|---|---|
| 2 | **62,0 %** | 47,6 % | **54,6 %** | 50 % |
| 3 | **44,4 %** | 30,9 % | 31,0 % | 33,3 % |
| 4 | 26,5 % | 20,6 % | 23,0 % | 25 % |
| 5 | 14,3 % | 14,3 % | 15,3 % | 20 % |

Réseau commun à 2 joueurs, revérifié avec une autre graine sur 1600 parties : **53,1 %**.
Ensemble, `tuned-n2` + réseau v4 contre l'ancien bot à 2 joueurs (tuned-v5 + réseau v3), 800 parties : **71,4 %**.

Retenus (`bots/weights/`) :
- **2 joueurs :** `tuned-n2.json` et `value-v4.bin` (le réseau commun ; remplacé depuis par v5, voir plus bas).
- **3 joueurs :** `tuned-n3.json`, réseau v3.
- **4 et 5 joueurs :** inchangé (tuned-v3, réseau v3).

Les réseaux d'une seule nuit font moins bien que v3, sauf le commun à 2 joueurs. Leur validation
se dégrade dès la 3e époque : ~300 000 positions par nombre de joueurs, c'est trop peu. Le prochain
réentraînement (après la 1.0.3) devra garder plus de positions (`--sample` plus haut) ou repartir
des données de v3.

## Rotation de la piste par Zeus (`rotation`)

Relecture de salle42 (partie humaine à 5 joueurs, 1.0.3) : le vainqueur fait tourner la piste 12 fois
au dernier cycle pour trouver Pan puis Pégase, vole un philosophe (2e Métropole) et prend la dernière
île d'un joueur. Le bot n'aurait fait aucune des 15 rotations de la partie : la recherche s'arrêtait
après un remplacement, jugé en moyenne sur la pioche, et ne voyait donc jamais « tourner jusqu'à la
bonne carte, puis la jouer ».

Avec `rotation` = 1, la rotation se décide à part (`rotation_slot`, bots/src/bots.cpp) :
- pour chaque case de la piste et chaque carte c de la pioche, V(c) = le meilleur tour (même recherche
  en faisceau) si c apparaissait dans la case ;
- δ = ce que vaut 1 PO pour l'évaluation ; on peut tourner tant que la case reste achetable ;
- arrêt optimal, tirages supposés indépendants : W(n) = E[max(V(c) − (n−1)δ, W(n+1))] ;
- on tourne si W(1) bat le meilleur tour sans rotation, et on recommence après chaque carte tirée.

Rien n'est écrit à la main sur les cartes : la recherche juge ce que chaque carte permet, combos
compris (une carte qui en complète une autre déjà sur la piste).

`look` + réseau, la rotation seule contre les mêmes poids sans rotation :

| joueurs | parties | avec rotation | égalité |
|---|---|---|---|
| 2 | 600 | 54,8 % | 50 % |
| 2 | 800 | **61,8 %** | 50 % |
| 3 | 600 | **46,9 %** | 33,3 % |
| 4 | 600 | **33,4 %** | 25 % |
| 5 | 600 | **25,8 %** | 20 % |

Coût : environ 1,5 fois le temps de jeu quand un seul bot tourne, 4 fois en auto-jeu (5,2 parties/s
sans rotation, 1,3 avec, à 2 joueurs). Activé dans tuned-n2, tuned-n3 et tuned-v3 (tous les bots par
défaut).

**Élagage.** Une carte dont on ne veut pas vaut le « plancher », le meilleur tour avec la case vidée
et 1 PO de moins : rien n'oblige à l'acheter. Le bot ne fait plus la recherche complète pour chaque
carte :
- une carte trop chère pour l'or restant vaut le plancher ;
- les autres sont triées par une recherche courte (2 positions, 3 coups) ; seules les 3 meilleures
  qui battent le plancher court ont la recherche complète, les autres valent le plancher ;
- sans carte prometteuse, la case est écartée sans aucune recherche complète ;
- la question de tourner ne se pose qu'au moment d'acheter une créature ou de finir le tour, plus
  à chaque coup du tour.

Vitesse en auto-jeu à 2 joueurs : 2,6 parties/s (1,3 avant). Élaguée contre complète, mêmes poids :
**52,0 %** à 2 joueurs (800 parties, égalité 50 %), **31,3 %** à 3 (600 parties, égalité 33,3 %) : pas
de perte mesurable. La version élaguée remplace la complète.

Mises du premier cycle : dans salle42, les cinq joueurs misent sur des dieux au premier cycle, le bot
toujours sur Apollon gratuit. Essai d'un bot à qui Apollon est interdit au premier cycle, contre le bot
actuel : **38,0 %** à 2 joueurs (600 parties, égalité 50 %), **17,7 %** à 5 (égalité 20 %). Entre bots,
Apollon au premier cycle reste le meilleur choix ; l'essai n'est pas gardé dans le code.

## Réseau v5 (règles 1.0.4, bots avec rotation)

Auto-jeu avec les bots par défaut (rotation complète), règles 1.0.4, `--sample 0.2` : 2550 parties à
2 joueurs, 1680 à 3, 1080 à 4, 945 à 5 (~950 000 positions), plus les données de la nuit 1.0.1
(~1,2 million). Un réseau commun.

Correction de `nn/train.py` : la validation prenait les derniers 10 % de la concaténation, donc
seulement le dernier fichier (les parties à 5 joueurs) ; l'arrêt précoce de v4 a été choisi ainsi.
Elle prend maintenant les derniers 10 % de chaque fichier.

Avec la validation corrigée, le réseau 256-128 apprend les parties par cœur dès la 2e époque
(entraînement 0,43, validation 0,55 à la 8e). Un réseau plus petit valide mieux : une couche de 64,
dropout 0,5, weight decay 0,01, validation 0,511 (0,517 pour 256-128). C'est `value-v5.bin`. Contre le
réseau en place, mêmes poids :

| joueurs | parties | v5 (256-128, ancienne validation) | v5 retenu (64) | égalité |
|---|---|---|---|---|
| 2 (contre v4) | 800 | 57,4 % | **58,6 %** | 50 % |
| 3 (contre v3) | 600 | 35,3 % | 31,1 % | 33,3 % |
| 4 (contre v3) | 400 | 19,9 % | | 25 % |

Retenu à 2 joueurs seulement (`tuned-n2` + `value-v5.bin`) ; v3 reste à 3, 4 et 5 joueurs. Le
facteur limitant est le nombre de parties différentes, pas de positions : il faudra des nuits
entières d'auto-jeu, que l'élagage de la rotation rend deux fois plus productives.

## Réseau v6 (nuit du 13/12, bots avec veto)

Sept heures d'auto-jeu avec les bots par défaut (rotation élaguée, veto, victoire en cours de cycle),
règles 1.0.4, `--sample 0.05`, tranches de 400 parties : 22 000 parties à 2 joueurs, 14 800 à 3,
7 600 à 4, 4 000 à 5. Avec les données de v5, 2,6 millions de positions. Trois tailles de réseau,
dropout 0,5, weight decay 0,01, 10 époques (validation 0,522 pour 64, 0,523 pour 128, 0,524 pour
256-128 ; plus haute que pour v5 car il y a plus de parties à 2 et 3 joueurs, plus dures à prédire).
Contre le réseau en place, mêmes poids :

| joueurs | parties | 64 | 128 | 256-128 | égalité |
|---|---|---|---|---|---|
| 2 (contre v5) | 800 | **58,2 %** | 52,4 % | 52,8 % | 50 % |
| 3 (contre v3) | 600 | 32,5 % | 34,3 % | 33,8 % | 33,3 % |
| 4 (contre v3) | 400 | 20,4 % | 19,8 % | 20,5 % | 25 % |
| 5 (contre v3) | 400 | 13,9 % | 17,5 % | 15,8 % | 20 % |

Contre-épreuves sur une autre graine : 64 à 2 joueurs, 53,7 % (800 parties, donc 56,0 % sur 1600) ;
128 à 3 joueurs, 33,7 % (900 parties) : pas de gain. Le 64 devient `value-v6.bin` à 2 joueurs ; v3
reste à 3, 4 et 5 joueurs, où aucun réseau commun récent ne le bat.

La profondeur de recherche change-t-elle l'écart ? v6 contre le réseau en place, même recherche des
deux côtés (graine 9300) :

| recherche | 2 joueurs (contre v5, 800) | 3 joueurs (contre v3, 600) | 4 joueurs (contre v3, 400) |
|---|---|---|---|
| `beam:3:3:3` | 56,0 % | 32,4 % | 23,1 % |
| `look` (6:6:6) | 56,0 % | 32,5 % | 20,4 % |
| `beam:12:10:6` | 54,6 % | 31,5 % | 25,5 % |

Rien au-delà du bruit (écart type 1,8 à 2,2 points) : la profondeur avantage les réseaux autant l'un
que l'autre. À 4 joueurs, la pente (20,4 → 25,5 %) reste sous deux écarts types.

Réfléchir plus rend-il plus fort ? Même réseau, mêmes poids, un bot contre des `look` (ou des `beam`) :

| bot testé | contre | 2 joueurs | 3 joueurs | 4 joueurs |
|---|---|---|---|---|
| `heuristic` | look | 26,2 % | | |
| `beam:3:3:3` | look | 46,9 % | | |
| `beam:12:10:6` | look | **56,0 %** | 32,5 % | 26,0 % |
| `beam:12:10` | beam | | 33,4 % | |
| `look` | beam | | **37,3 %** | |

À 2 joueurs, chaque cran de recherche paie. À 3 et 4, chercher plus loin dans son propre tour ne paie
plus (33,4 %), alors que simuler les tours adverses jusqu'au tour suivant paie encore (+4 points).
L'évaluation ne distingue pas assez bien les fins de tour à plusieurs joueurs : à 4 et 5 joueurs le
réseau valide à peine mieux que l'évaluation à la main (0,507 contre 0,513, 0,466 contre 0,468).

Réseau entraîné sur les seules parties à 3 joueurs (night3 + night2, contre v3, 900 parties) : 64,
validation 0,557 (le réseau commun : 0,548), 22,9 % ; 128, validation 0,550, 33,2 %. Pas mieux que
le réseau commun : à 3 joueurs les autres nombres de joueurs aident l'apprentissage.

Mieux simuler les tours adverses de `look` ? Option `beam:L:P:F:RL:RP:S` : les adversaires jouent leur
tour par une recherche RL × RP jugée par le réseau de leur point de vue (0 : l'heuristique, comme
`look`), et chaque fin de tour est jugée en moyenne sur S simulations (autres dés, autres choix).
À 3 joueurs (v3, tuned-n3), contre deux `look` :

| bot | parties | victoires | temps (8 threads) |
|---|---|---|---|
| `beam:6:6:6:3:3` | 600 | 34,5 % | 1130 s |
| `beam:6:6:6:6:4` | 600 | 33,3 % | 1951 s |
| `beam:6:6:6:0:0:4` | 600 + 900 | 35,3 %, 34,7 % (34,9 % sur 1500) | 535 s, 794 s |
| `beam:6:6:6:0:0:8` | 900 | 34,8 % | 860 s |

Un adversaire simulé plus fort n'aide pas ; la moyenne sur plusieurs simulations donne au mieux 1,5
point (un écart type et demi), sans effet de 4 à 8. Rien n'est adopté : à 3 joueurs et plus, la limite
est l'évaluation des positions, pas la recherche.

Séance du 14/12 (2 h, 8 threads) : 1 600 parties de plus à 4 joueurs et 1 000 à 5, réseaux communs
sur night4 + night3 + night2. Validation à 4 joueurs 0,507 (main : 0,514), à 5 joueurs 0,463 (0,467) :
inchangée. Contre v3 (400 parties) : 64 → 23,9 % à 4 joueurs, 15,6 % à 5 ; 128 → 23,1 % et 16,1 %.
v3 reste meilleur, surtout à 5 joueurs (écart de 2 écarts types). v3 avait vu environ 30 000 parties
par jeu de données, nous en avons ~6 000 à 5 joueurs : il faudrait de l'ordre de dix séances comme
celle-ci pour l'égaler sur ce point.

Séance du 15/12 (7 h 30, 12 threads) : `look` (v3) en auto-jeu, règles actuelles, 8 400 parties à 3 joueurs,
6 800 à 4, 4 400 à 5 ; réseaux communs sur ces parties + night2, night3, night4 (validation 0,510 pour 64,
0,508 pour 128). Contre v3 (graine 40000 ; 600, 400, 400 parties) :

| réseau | 3 joueurs | 4 joueurs | 5 joueurs |
|---|---|---|---|
| 64 | 24,8 % | 19,8 % | 16,0 % |
| 128 | 31,8 % | 23,5 % | 21,8 % (puis 14,4 % sur la graine 41000) |
| égalité | 33,3 % | 25 % | 20 % |

Quatrième séance sans gain à plusieurs joueurs : plus de parties de `look` n'apprennent rien de nouveau au réseau,
parce que `look` ne joue pas mieux que ce que le réseau sait déjà évaluer. La suite proposée : des générations dont
les parties sont jouées par un bot plus fort que le réseau seul (`plan` avec risques, qui bat `look` à 2 et
3 joueurs), chaque réseau gardé seulement s'il bat le précédent.

Génération 1 (16/12, 7 h, 8 threads) : professeur `plan:100000:11` (réseau v3) en auto-jeu, 960 parties
(480 à 3 joueurs, 480 à 4, dix fois plus lent que `look`) ; réseaux entraînés sur ces parties comptées trois fois
+ night2 à night5 (validation 0,522 pour 64 et 128). Contre v3 (graine 40000) :

| réseau | 3 joueurs, `look` (600) | 4 joueurs, `look` (400) | 3 joueurs, `plan:100000:11` (150) |
|---|---|---|---|
| 64 | 26,7 % | 19,5 % | |
| 128 | 30,8 % | 21,8 % | 29,3 % |
| égalité | 33,3 % | 25 % | 33,3 % |

Pas d'adoption. 960 parties pèsent peu face aux ~20 000 de `look` qui les entourent, et un professeur
qui juge avec v3 apprend surtout au réseau à imiter v3. Pistes : plus de parties de `plan` sur plusieurs séances
(gungnir, 2 threads, ou nuits), réseau affiné à partir de v3 plutôt que réentraîné de zéro, ou cibles
de la recherche (valeur trouvée par `plan`) au lieu du seul résultat de la partie.

## Bot « plan » : penser plus, sans réentraîner (14/12)

Contre des humains, un bot peut prendre 2 à 4 s par coup ; un coup de `look` coûte environ 0,03 s. Le bot
`plan:BUDGET[:DRAPEAUX]` (`plan` seul : `plan:100000:3`) part de `look` et dépense un budget compté en
**opérations** (coups appliqués dans les recherches), pas en temps : même budget, même coup, quelle que
soit la machine (la difficulté ne dépend pas de l'ordinateur). Drapeaux :
- 1, **recherche élargie** : 6×6 puis 8×8, 12×10, 16×12, 24×14… tant que la suivante, estimée d'après le
  coût de la précédente, tient dans le budget ;
- 2, **offrandes simulées** : la valeur propre d'un dieu (`god_value`) est remplacée par le gain du tour
  qu'on jouerait avec lui (même recherche, réseau), en PO : (jugement après le tour − jugement sans rien
  jouer) / valeur d'une PO, un tour simulé par (dieu, prix) pour la plus petite mise et les deux suivantes.
  On garde la part `denial` de `god_value`, le coût de la mise de `bid_score`, et la probabilité de garder
  la mise vient des adversaires : chacun qui a encore un pion et l'or surenchérit si, à ses yeux
  (`bid_score`), c'est mieux que sa meilleure autre mise (comparaison adoucie). Apollon garde `bid_score`,
  moins un « cadeau » à 4 et 5 joueurs : 2 PO par adversaire au-delà du premier qui mise encore après nous
  (chacun aura un dieu moins disputé) ; réglé à la main, l'arène ne voit pas ce coût ;
- 4, **horizon de deux tours** : les fins de tour finalistes sont jugées après les tours adverses *et*
  notre tour suivant.

Contre `look` (mêmes poids et réseau), budget 100 000 :

| bot | joueurs | parties | victoires | égalité |
|---|---|---|---|---|
| `plan:100000:2` (offrandes) | 2 | 200 + 200 | 60,5 %, 62,0 % | 50 % |
| `plan:100000:2` | 3 | 300 | 34,0 % | 33,3 % |
| `plan:100000:2` | 4 | 200 | 27,0 % | 25 % |
| `plan:100000:3` (+ recherche élargie) | 2 | 200 | **65,5 %** | 50 % |
| `plan:100000:6` (+ horizon de deux tours) | 2 | 200 | 58,0 % | 50 % |

Premières versions écartées : juger la position après le tour simulé directement (17,7 % : position
artificielle, un seul joueur a joué) ; simuler une fois par dieu puis retirer l'or (le tour dépense déjà
tout : une grosse mise paraissait gratuite) ; garder `hold_base`/`hold_slope` (0,95 : toujours la mise
minimale, délogée). L'horizon de deux tours n'aide pas entre bots.

### Après la partie test 1.0.7 à 4 joueurs (15/12)

L'humain gagne en prenant deux Métropoles sans garnison, fondées à côté de ses troupes ; les bots partent sur
Apollon avant qu'un dieu soit disputé et posent Minotaure et Chiron chez les autres. Corrections :
- **Figurines** (`bot_actions`) : plus de Minotaure ni de Chiron chez un adversaire, sauf pour annuler sa figurine
  (sans `figurines_coexist`) ; les achats forcés de la dernière île ne sont pas filtrés.
- **Apollon** (bot plan, 4 et 5 joueurs) : pas d'Apollon tant qu'un dieu libre, à 1 PO, apporte quelque chose à
  notre tour simulé, sauf avec une seule île. À 2 joueurs la même règle faisait tomber le bot de 65,5 % à 42 %
  (chaque pion Apollon rapporte) : elle n'y s'applique pas.
- **Risques** (drapeau 8), par facteurs, sans simuler les adversaires (idée de l'humain : chercher les risques,
  les estimer, les pondérer). Pour chacune de nos îles, défense (troupes, Minotaure, +1 par Forteresse ou
  Métropole) contre l'attaque la plus forte de chaque adversaire : armée reliée par ses flottes
  (`reachable_islands`, dont le navire entre son île et la nôtre) s'il obtient Arès (1/2 avec de quoi miser,
  1/4 sinon), plus 2 recrues au plus ; ou sa plus grosse armée par Pégase visible et payable (0,7), ou bientôt
  en pioche (2 / cartes en pioche), sauf Chiron. Chance de prise : logistique de (attaque − défense − 0,5). Perte :
  notre jugement si l'île passe à cet adversaire. Le risque (somme des pertes pondérées) est retranché de la
  valeur de chaque fin de tour finaliste.

Contre `look` (même réseau v3, poids du nombre de joueurs) :

| joueurs | parties | `plan:100000:3` | `plan:100000:11` (+ risques) | égalité |
|---|---|---|---|---|
| 2 | 200 + 200 (graines d'avant, 37000) | 66,0 %, 62,0 % | **69,0 %, 71,5 %** | 50 % |
| 3 | 300 + 300 (graines 36000, 37000) | 32,7 % | **39,3 %, 41,7 %** | 33,3 % |
| 4 | 200 + 200 (graines 36000, 37000) | 27,8 % | 27,0 %, 25,0 % | 25 % |
| 5 | 150 | 22,0 % | 22,7 % | 20 % |

Premier changement qui fait gagner à 3 joueurs, où chercher plus loin ou mieux simuler les adversaires ne donnait
rien : les bots perdaient surtout des îles qu'ils ne voyaient pas menacées. À 4 et 5 joueurs, pas de différence
mesurable (cause non établie ; les poids du risque n'ont été réglés qu'à l'œil).

Drapeau 16 (`kPlanBidRisk`) : dans les offrandes simulées, le gain du tour retranche aussi le risque de la position
avant et après le tour (un dieu qui met une garnison ou coupe un pont vaut le risque qu'il évite).
Mesuré à 3 joueurs (300 parties, graine 36000) : `plan:100000:27` 33,3 %, contre 39,3 % pour `plan:100000:11` ;
le risque, déjà retranché des fins de tour, compte deux fois et pousse vers les dieux défensifs. Option laissée
désactivée.

Poids du risque (essai hors dépôt, 3 joueurs, graine 36000, 300 parties) : × 0,5 → 38,0 %, × 1 → 39,3 %, × 2 → 39,3 % ;
peu sensible, le poids 1 reste. À 4 joueurs (200 parties, même graine), × 2 → 28,5 % : dans le bruit, comme × 1.

`iraklia-netbot` (parties contre des humains) joue désormais `plan:100000:11` à tous les nombres de joueurs.

## Annulation du tour (1.0.5)

Un joueur peut reprendre ses coups réversibles pendant son tour de dieu. Côté bots :
- `GoldTracker` garde l'or d'avant chaque update porteur d'événements (le serveur envoie un update par
  coup, jamais vide pour un coup annulable) ; sur `TurnRewound` il revient `undone` updates en
  arrière, sans compter l'update de l'annulation elle-même.
- `parse_game_log` lit les lignes `undo` ; `replay_game` reprend l'état d'avant le premier coup annulé
  sans remettre le hasard en arrière, vérifie que ce sont les derniers coups joués et les retire des
  positions (`Replay::undone` les compte). Les bots n'annulent jamais.

## Veto : bloquer le joueur en tête (`veto`)

Partie à 3 joueurs (1.0.4, un humain contre deux bots) : le bot en tête ne bloquait pas par le prix
(Apollon au lieu de surenchérir sur l'Arès de l'humain au cycle 9, avec 10 PO). Critère retenu, celui
de l'utilisateur : bloquer seulement si laisser l'adversaire jouer son dieu est pire que perdre toutes
nos PO pour l'en empêcher. Une mise de blocage est un bluff qui coûte cher si l'adversaire ne mord pas.

Avec `veto` = 1, pour chaque dieu tenu par un adversaire (`veto_bid`, `veto_gap`, bots/src/bots.cpp) :
- bloqué : nous à 0 PO, et lui joue le dieu qui nous fait le plus mal parmi les autres (ou rien) ;
- laissé : il joue son tour avec ce dieu (payé), joué par la même recherche en faisceau, de son point
  de vue ; elle voit les conquêtes, Pégase, les créatures ;
- si bloqué vaut mieux que laissé, surenchère minimale sur ce dieu.

Celui que le tour adverse vise le plus est celui pour qui bloquer vaut le plus : c'est lui qui bloque.

| joueurs | parties | veto contre le même bot sans veto | égalité |
|---|---|---|---|
| 2 | 600 + 800 | **53,7 %, 53,4 %** | 50 % |
| 3 | 600 + 900 | 37,1 %, 32,2 % (34,2 % en tout) | 33,3 % |
| 4 | 400 | 24,8 % | 25 % |

Sans le « meilleur autre dieu » dans le cas bloqué, le bot bloquait beaucoup trop (39,7 % à 2 joueurs).
Activé dans tuned-n2 et tuned-n3 ; pas dans tuned-v3 (4 et 5 joueurs). Résumé de toutes les versions
des bots : `docs/bots-versions.md`.

**Victoire en cours de cycle, veto ciblé sur le leader.** La victoire ne se décide qu'à la fin du
cycle (règle du moteur). `judge` ajoute un étage : si le cycle finissait maintenant, qui gagnerait
(Métropoles, puis or) ? Ces positions valent ±kWinScore / 2 (500), au-delà de toute position sans
vainqueur (le réseau ne dépasse pas ±138), en deçà d'une partie finie (±1000) : gagner est
strictement meilleur que tout le reste, perdre strictement pire. Le veto ne vise plus que le joueur
en tête (le meilleur aux yeux du réseau), ou n'importe qui dont le tour le ferait gagner.

| mesure (avec ces deux changements) | résultat | égalité |
|---|---|---|
| 2 joueurs, veto contre sans veto (600) | 51,8 % | 50 % |
| 3 joueurs, 1 veto contre 2 sans (600) | **35,6 %** | 33,3 % |
| 4 joueurs, 1 veto contre 3 sans (400) | 24,6 % | 25 % |
| 4 joueurs, un bot sans veto contre 3 avec (400) | 29,0 % pour celui sans veto (24,2 % contre 3 sans veto) | 25 % |

La dernière ligne est le dilemme du prisonnier : celui qui ne bloque jamais profite des blocages des
autres. Entre bots, ça ne se tranche pas ; contre un humain qui attend son coup sûr, il faut que
quelqu'un bloque. Décision de l'utilisateur : le veto est activé à tous les nombres de joueurs
(tuned-n2, tuned-n3, tuned-v3).

## Hostilité, combats en moyenne (17/12)

Après les parties tests 1.0.7, le reproche principal : les bots laissaient passer les coups gagnants
d'un adversaire (deux Métropoles en un tour, conquête d'une ville non défendue), et ne voyaient pas
qui était vraiment devant. Ce qu'il faut punir, ce sont les saisies d'opportunités, pas un joueur
particulier : rien ici ne distingue un humain d'un bot.

- **`hostility`** (poids, 0 = désactivé ; avec un réseau, 3 joueurs et plus) : la baisse de la part de
  victoire du joueur en tête (s'il nous devance) compte en plus de ce qu'elle nous rapporte
  (`hostility` fois en plus ; le leader est fixé au début de la décision). Mesuré à 0,5, 1, 2 et 4 ;
  2 retenu.
- **`win_watch`** (poids, 0 ou 1 ; 3 joueurs et plus) : aux offrandes, le bot cherche si un adversaire
  gagnerait dans son tour avec le dieu qu'il tient (combats supposés heureux) et, si oui, bloque ce dieu.
- **Garde des flottes** (moteur des bots) : une flotte déplacée ne repart pas dans le même tour (la
  recherche faisait des allers-retours inutiles).

| mesure (`look`, `tuned-*` + h2 + win_watch contre sans) | parties | résultat | égalité |
|---|---|---|---|
| 3 joueurs | 600 | 34,5 % | 33,3 % |
| 4 joueurs | 400 | 27,9 % | 25 % |
| 5 joueurs | 400 | 19,2 % | 20 % |

Entre bots, c'est dans le bruit (aucun bot ne joue les coups que ça punit) ; l'intérêt est contre les
joueurs qui les cherchent. Les poids sont dans tuned-n3 et tuned-v3 depuis le 17/12.

**Drapeaux de plan 32 et 64** (`plan:N:F`, F jusqu'à 127) :
- **32, combats en moyenne** : un coup qui lance des dés (déplacement de troupes ou de flottes, achat
  d'une créature qui attaque) est jugé sur la moyenne de six tirages, au lieu d'un seul ; le faisceau
  garde le tirage le plus proche de la moyenne. Avant, un coup pouvait être choisi pour un tirage
  chanceux.
- **64, Apollon dès 3 joueurs** : la restriction d'Apollon (Apollon seulement si aucun dieu ne vaut
  mieux que son don) s'applique dès 3 joueurs au lieu de 4.

| mesure (`plan:100000`, un bot contre `:11`) | parties | résultat | égalité |
|---|---|---|---|
| 43 (32), 3 joueurs | 150 + 150 | 35,3 %, 34,0 % (34,7 %) | 33,3 % |
| 43 (32), 4 joueurs | 100 | 29,5 % | 25 % |
| 75 (64), 3 joueurs | 150 | 30,0 % | 33,3 % |

Le drapeau 32 est adopté à 3, 4 et 5 joueurs (`plan:100000:43`). Le 64 n'est pas adopté : neutre ou
négatif entre bots, alors que la relecture d'une partie humaine à 3 joueurs (`iraklia-review --bids`)
montre qu'un humain qui prend un dieu là où le bot prend Apollon gagne en moyenne 5 points de valeur
(15 cas) ; à revoir avec une partie test. Même partie : le bot joue le coup de l'humain gagnant 43 %
du temps ; le réseau donnait un autre joueur gagnant (58 %) au cycle 16, celui de la victoire.

**Reprise d'une partie par le serveur** : `netbot.py --token` reprend un siège. Après une reprise, le
compteur d'or d'un adversaire repart de 5 PO ; pendant les offrandes, son or est désormais au moins le
coût de ses offrandes en cours (sinon le bot simulait des offrandes impayables et le moteur s'arrêtait).

## Un bot très fort à 2 joueurs (18/12)

Le profil à 2 joueurs (tuned-n2 + réseau v6), joué à 2 contre les autres profils, `plan:100000` des deux
côtés (100 parties chacun) : **67 %** contre celui à 3 joueurs (tuned-n3 + v3), **61 %** contre celui
à 4-5 (tuned-v3 + v3). Ses poids et son réseau valent vraiment quelque chose à 2.

Ce qui n'aide pas, le profil à 2 contre lui-même (`plan:100000:11`) :

| bot testé | parties | victoires | égalité |
|---|---|---|---|
| `plan:300000:11` (3 fois plus de budget) | 120 | 44,2 % | 50 % |
| `plan:100000:11:3:3` (tours adverses joués par une recherche 3 x 3 jugée par le réseau) | 150 | 46,0 % | 50 % |
| `plan:100000:11:0:0:4` (fins de tour jugées en moyenne sur 4 simulations des tours adverses) | 150 | 52,7 % | 50 % |

Ce qui aide : les combats jugés en moyenne (drapeau 32), **59,0 % puis 59,0 %** (2 x 200 parties,
graines 2301 et 2305). À 2 joueurs, un coup choisi pour un tirage chanceux coûte cher : l'adversaire
unique en profite toujours. Adopté : `plan:100000:43` à 2 joueurs aussi.

Le budget et la qualité de l'adversaire simulé ne limitent plus le bot à 2 joueurs : c'est
l'évaluation (le réseau v6). La suite : un réseau appris sur des parties de `plan:100000:43` (générations,
chaque réseau gardé seulement s'il bat le précédent), et les mises de tuned-n2 réglées avec `plan`
plutôt qu'avec `look`.

## Générations du réseau (19-20/12, `nn/generations.py`)

Boucle : auto-jeu de `plan:100000:43` avec le meilleur réseau (règles 1.0.9), affinage de ce réseau
(`train.py --init`, lr 3e-4, 6 époques) sur les parties des trois dernières générations plus 20 fichiers
anciens, puis match candidat contre meilleur, mêmes bot et poids ; gardé à 55 % sur 400 parties, ou
53,5 % sur 800 quand la première série tombe entre 51 et 55 %. Une génération à 2 joueurs : 2 h 30 d'auto-jeu
(≈ 3 000 parties sur 12 threads) et 20 à 40 min de match.

| génération | 2 joueurs, contre le meilleur | gardé |
|---|---|---|
| 1 | 55,1 % (800, contre v6) | oui |
| 2 | 50,0 % (400) | non |
| 3 | 57,2 % (400) ; 59,4 % contre v6 | oui |
| 4 | 56,2 % (400) | oui |
| 5, 6, 7 | 50,1 %, 51,0 %, 50,0 % (800, 800, 400) | non |

Le meilleur, net-4, devient `value-v7.bin` (profil à 2 joueurs). La boucle plafonne après trois rejets.
À 3 joueurs (départ v3, `tuned-n3`, 4 puis 8 threads), la génération 1 bat v3 : **41,8 %** sur 400 parties
(égalité 33,3 %), premier gain à 3 joueurs depuis v3. Les générations 2, 3 et 4 sont rejetées
(34,0 %, 30,5 %, puis 33,8 % sur 800) : la boucle plafonne et net-1 devient `value-v8.bin`, réseau du
profil à 3 joueurs.

À 4 joueurs (départ v3, `tuned-v3`), la génération 1 bat v3 : **29,8 %** sur 400 parties (égalité 25 %).
Les deux suivantes n'apprennent rien : le réseau v3 (256-128) sur-apprend dès la première époque, et le
candidat reste identique au meilleur (rejeté sans match). Affinage adouci ensuite (lr 1e-4, 4 époques).
