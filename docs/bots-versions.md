# Les versions des bots : où on en est

Résumé de tout ce qui existe côté bots, pour reprendre le travail sans relire l'historique. Le détail
des mesures est dans `docs/bots.md` ; les principes de jeu dans `docs/strategy.md`. Branche de travail :
`bots-replay` (contient `dev` jusqu'aux règles 1.0.4).

## Les bots (`make_bot`, bots/src/bots.cpp)

Nom : `bot[:paramètres]@poids.json#réseau.bin`.

| bot | principe |
|---|---|
| `random` | coup légal au hasard (passe dans 7 % des cas) |
| `heuristic` | un coup d'avance : le coup qui améliore le plus l'évaluation ; offrandes par `bid_score`, combats par règle |
| `beam[:L:P]` | recherche en faisceau sur son tour (6 positions × 6 coups), refaite à chaque action |
| `look[:L:P:F]` | `beam` + les 6 meilleures fins de tour jouées jusqu'à son tour suivant (adversaires joués par l'heuristique, sans réseau), jugées au même moment du jeu. **C'est le bot de référence.** |
| `plan[:BUDGET[:DRAPEAUX]]` | `look` qui pense plus (pour jouer contre des humains, 1 à 2 s par coup), budget compté en opérations (même coup sur toute machine). Drapeaux : 1 recherche élargie, 2 offrandes jugées par le tour simulé (+ pas d'Apollon tôt à 4-5 joueurs), 4 horizon de deux tours (n'aide pas), 8 risques par facteurs (armée reliée par des flottes, Pégase, défense de l'île). `plan` = `plan:100000:3`. Contre `look` à 2 joueurs : 65,5 % (3), 69 % (11). Voir docs/bots.md. |

Évaluation (`judge`) : le réseau s'il y en a un (`net_scale` × logit de la part de victoire), sinon
l'avantage de l'évaluation écrite à la main (`evaluation.hpp`, poids `Weights`). Les offrandes
utilisent toujours `bid_score` (offerings.cpp), qui lit les poids, jamais le réseau.

## Les poids (`bots/weights/tuned-*.json`, 29 champs depuis `veto`)

| fichier | origine | usage |
|---|---|---|
| tuned-v1 | 1er réglage par auto-jeu (`iraklia-tune`) | historique |
| tuned-v2 | réglé à 2 et 4 joueurs seulement : surajusté, perd à 3 | historique |
| tuned-v3 | réglé de 2 à 5 joueurs | **4 et 5 joueurs** |
| tuned-v5 | revenu et pénalité d'Apollon réglés, meilleur à 2 joueurs | remplacé par tuned-n2 |
| tuned-n2 | réglage de nuit à 2 joueurs (règles 1.0.1) : 62 % contre l'ancien | **2 joueurs** |
| tuned-n3 | réglage de nuit à 3 joueurs : 44,4 % (égalité 33,3 %) | **3 joueurs** |

Interrupteurs (fixes, non réglés) : `smart_bids`, `blocking`, `reserve`, `type_progress`,
`rotation` et `veto` (= 1 dans tous les fichiers en usage).
Les réglages de nuit à 4 et 5 joueurs n'ont pas battu tuned-v3 (26,5 % et 14,3 %).

## Les réseaux de valeur (`bots/weights/value-v*.bin`)

Perceptron sur 950 valeurs (`features.hpp`), entraîné par `nn/train.py` (PyTorch, GPU), évalué en C++.
Données : `iraklia-selfplay`, positions échantillonnées avec la part de victoire finale comme cible.

| réseau | données | taille | usage |
|---|---|---|---|
| v1 | 30 000 parties de heuristic v3 | 256-128 | historique |
| v2 | + 30 000 parties de look + v1 | 256-128 | historique |
| v3 | + 30 000 parties de look + v2 | 256-128 | **3, 4 et 5 joueurs** |
| v4 | réseau commun de la nuit 1.0.1 (~1,2 million de positions) | 256-128 | remplacé à 2 joueurs |
| v5 | parties 1.0.4 avec rotation (~950 000 positions) + nuit 1.0.1 | 64, dropout 0,5 | remplacé à 2 joueurs |
| v6 | nuit du 13/12 (bots avec veto, 48 400 parties) + parties de v5 (~2,6 millions de positions) | 64, dropout 0,5 | **2 joueurs** (56,0 % contre v5 sur 1600 parties) |

À savoir :
- Les données de v1 à v3 ont été produites avec un cœur qui avait le bug capture/Métropole (corrigé
  en 611efd9) et des règles plus anciennes.
- Garder les anciennes données aide (v2a, nouvelles données seules, ne battait pas v1).
- Le facteur limitant est le **nombre de parties différentes**, pas le nombre de positions : le
  256-128 apprend les parties par cœur dès la 2e époque. D'où le réseau plus petit en v5.
- `nn/train.py` prend maintenant la validation à la fin de **chaque** fichier ; avant, seulement à la
  fin du dernier fichier (donc des parties à 5 joueurs) : l'arrêt précoce de v4 a été choisi ainsi.
- Un réseau par nombre de joueurs fait moins bien qu'un réseau commun.

## Bot par défaut sur le serveur (`bots/tools/netbot.py`)

- 2 joueurs : `plan:100000:171@tuned-n2.json#value-v9.bin` depuis le 26/12/2026 (enchère cherchée, voir
  docs/bots-encheres.md ; 69,8 % sur 400 parties contre l'ancien défaut `plan:100000:43@tuned-n2.json#value-v7.bin`,
  gardé pour revenir en arrière avec `--bot`). Il faut un `iraklia-netbot` compilé après le 23/12/2026.
- 3 joueurs : `plan:100000:43@tuned-n3.json#value-v8.bin`
- 4 et 5 joueurs : `plan:100000:43@tuned-v3.json#value-v3.bin`

Depuis le 17/12 : poids `hostility` = 2 et `win_watch` = 1 dans tuned-n3 et tuned-v3, drapeau 32
(combats en moyenne, aussi à 2 joueurs depuis le 18/12) ; voir docs/bots.md, « Hostilité, combats en moyenne ».

Lancement (depuis la racine, Python du serveur) :
`server\.venv\Scripts\python.exe bots/tools/netbot.py --url ws://HÔTE:39039 --room SALON --players N --delay 1.5 --name robot-1`
(un processus par siège de bot). Le bot ne voit que la vue du joueur ; `state_from_view`
(bots/src/view.cpp) refait l'état : l'or des adversaires est compté exactement à partir des
événements publics (seul le prix d'avance du Kraken manque), les cartes cachées sont tirées au hasard.
Il lit les règles du salon (`joined.rules`) et le compteur de Temples 1.0.4 (`temples_used`).

## Fonctions ajoutées au fil des versions

- **Offrandes contextuelles** (`bid_score`) : valeur du dieu avec l'or restant, menace des
  adversaires (`threat_on` : seulement le dernier type de bâtiment et les Philosophes, pas les
  conquêtes), `hold` (chance de garder la mise), blocage à 2 joueurs.
- **Apollon** : pénalité `apollo_tempo` à 3 et 4 joueurs. Interdire Apollon au 1er cycle fait perdre
  (38 % à 2 joueurs, 17,7 % à 5).
- **Rotation de la piste par Zeus** (`rotation`) : arrêt optimal sur la pioche. Pour chaque case et
  chaque carte c, V(c) = meilleur tour si c apparaissait, δ = valeur de 1 PO,
  W(n) = E[max(V(c) − (n−1)δ, W(n+1))] ; on tourne si W(1) bat le tour sans rotation. Gains
  contre le même bot sans rotation : 61,8 % à 2, 46,9 % à 3, 33,4 % à 4, 25,8 % à 5.
  **Version élaguée** (seule gardée) : plancher = meilleur tour case vidée et 1 PO de moins ; cartes
  trop chères = plancher ; recherche courte (2×3) pour trier, recherche complète pour les 3 meilleures ;
  la question ne se pose qu'au moment d'acheter une créature ou de finir le tour. Deux fois plus
  rapide (2,6 parties/s en auto-jeu à 2 joueurs, contre 1,3 ; 5,2 sans rotation), sans perte
  mesurable (52,0 % et 31,3 % contre la version complète).
- **Polyphème** coince les flottes adverses ; un type de bâtiment vaut selon la Métropole qu'il
  rapproche (`type_progress`).
- **Veto** (`veto`, activé partout) : voir plus bas.
- **Victoire en cours de cycle** (`judge`) : si le cycle finissait maintenant, le vainqueur projeté vaut
  +500 et les autres −500 (partie finie : ±1000, réseau : ±138 au plus).

## Outils

- `iraklia-arena` : parties entre bots, sièges tournants, `--seed`, `--threads 16`.
- `iraklia-tune` : réglage des poids par stratégie d'évolution.
- `iraklia-selfplay` : données d'entraînement (`--sample`, `--bots`, `--weights`).
- `iraklia-review partie.jsonl --seats 1,2 --bot … --net … --out rapport.md` : rejoue un journal du
  serveur avec ses règles (ligne `start`, 1.0.2 si absentes), compare chaque coup et chaque tour au
  bot, suit la part de victoire estimée par cycle. Les journaux contiennent les pseudos : ils restent
  dans `nn/data/logs/` (ignoré par git), comme les rapports.
- `iraklia-netbot` + `bots/tools/netbot.py` : le bot sur le serveur.
- Python du cœur (`server/.venv`, `iraklia._core`) : `core.new_game(board, seed, rules_json)`,
  `state.apply(json)`, `state.gold(p)`, pratique pour lire l'or à chaque coup d'un journal.

## Leçons des parties contre des humains

- **Duel (2 joueurs, 1.0.x)** : corrections des mises et de la pioche cachée (voir docs/bots.md).
- **Partie à 5 humains (1.0.3)** : les bons joueurs font tourner la piste avec Zeus pour trouver la
  bonne créature ; le bot n'en faisait aucune, d'où la rotation.
- **Partie à 3 (1.0.4, un humain contre deux bots)** : le bot en tête (84 % estimés au cycle 9) ne
  bloque pas par le prix. Au cycle 9, avec 10 PO, il prend Apollon au lieu de surenchérir sur l'Arès de
  l'humain, qui prend deux îles. Au cycle 10, avec 15 PO, il lâche Poséidon à 7 (l'humain achète
  Harpie, Pégase et Kraken avec ce qui lui reste). Au dernier cycle, il n'a plus que 1 PO : rien à
  bloquer. L'humain juge sa cité indéfendable dès le cycle 9. Les enchères à trois sur Athéna au
  cycle 11 (jusqu'à 14) ont vidé tout le monde.

- **Parties test 1.0.6 (14/12, un humain contre 1 à 4 bots, 2 à 5 joueurs)** : l'humain gagne les quatre.
  Il ne joue le coup du bot que dans 21 à 31 % des cas (les bots entre eux : 55 à 84 %, bruit compris).
  Ce qui le fait gagner, d'après la relecture : des dieux pris à 1 ou 2 PO pendant que les bots filent sur
  Apollon ; Pégase (souvent par la Chimère) acheté dès qu'il sort, avec une grosse armée ; des attaques en
  chaîne (5 troupes, deux îles dans le tour) là où le bot recrute et bâtit ; une mise de 44 sur Arès pour
  finir à 3 joueurs. Les bots laissent leurs Métropoles sans garnison face à Pégase (3 et 5 joueurs), font
  Arès en boucle sans flottes (2 joueurs), jouent mal Kraken et Minotaure (4 joueurs). Le réseau juge
  parfois mal les grosses attaques de l'humain (−22 points au tour même, +11 au suivant).

## Veto (activé partout)

Critère de l'utilisateur : bloquer seulement si « laisser le joueur en tête sur son dieu » est pire
que « perdre toutes mes réserves pour l'en empêcher ». Une mise de blocage est un bluff : si
l'adversaire ne mord pas, on garde un dieu payé cher (dilemme du prisonnier : il faut que quelqu'un
bloque, personne ne veut que ce soit lui).

Implémentation (`veto_bid`, `veto_gap`, `play_turn` dans bots.cpp) : pour chaque dieu tenu par un
adversaire, surenchère minimale si
`min(nous à 0 PO et lui joue son meilleur autre dieu, nous à 0 PO et lui ne joue rien)` >
`lui joue son tour avec ce dieu` (tour joué par la recherche en faisceau, de son point de vue ; avec
`look`). Le joueur visé est celui pour qui bloquer vaut le plus : c'est lui qui bloque.

Mesures (veto contre le même bot sans veto) : sans « meilleur autre dieu », 39,7 % à 2 joueurs et
30,8 % à 3 (trop de blocages). Avec :

| joueurs | parties | veto | égalité |
|---|---|---|---|
| 2 | 600 + 800 (deux graines) | **53,7 % puis 53,4 %** | 50 % |
| 3 | 600 + 900 (deux graines) | 37,1 % puis 32,2 % (34,2 % en tout : neutre) | 33,3 % |
| 4 | 400 | 24,8 % (neutre) | 25 % |

Ensuite : veto ciblé sur le joueur en tête (ou sur qui gagnerait avec son tour), et étage « victoire en
cours de cycle » dans `judge`. Avec les deux : 51,8 % à 2 joueurs, 35,6 % à 3, 24,6 % à 4 (un veto contre
les autres). Une table de 3 bots avec veto laisse gagner 29,0 % un bot sans veto (24,2 % contre une table
sans veto) : le dilemme du prisonnier, celui qui ne bloque pas profite des autres. L'utilisateur a
tranché : le veto est activé à tous les nombres de joueurs, parce que contre un humain il faut que
quelqu'un bloque, et refuser le sacrifice parce que les autres en profitent, c'est de l'antijeu. Sur salle2, le bot surenchérit bien
sur l'Arès du cycle 9 (7 au lieu d'Apollon). Au cycle 10, une fois délogé de Poséidon, la règle lui
interdit d'y remiser : le blocage se joue à la première mise.

## Idées notées pour plus tard

- **Risques à 4-5 joueurs** (15/12) : chaque adversaire relié compte 1/2 d'avoir Arès (0,7 pour un Pégase payable),
  quel que soit le nombre de joueurs ; un seul l'obtient par cycle. À 5 joueurs, quatre adversaires reliés donnent
  94 % de menace : le risque sature et ne distingue plus les îles exposées, ce qui pourrait expliquer l'absence de
  gain à 4-5 joueurs. Essai : chance d'Arès 1/(n−1) plafonnée à 1/2, Pégase partagé entre ceux qui peuvent le payer.
  Essai (chances × 2/(n−1)) : 4 joueurs 24,0 % (100 parties, graine 36000 ; chances actuelles : 27,0 %) et 27,0 % (200, graine
  37000 ; actuelles : 25,0 %), 5 joueurs 23,3 % (150 ; actuelles : 22,7 %) : aucun effet, non adopté.
- **Dieux pas chers à 5 joueurs** (parties tests 1.0.6-1.0.7, 15/12) : les humains obtiennent 69 % de leurs dieux
  à 1 PO ou moins, les bots 42 % ; les bots se délogent entre eux 72 fois, délogent un humain 2 fois (échantillon
  petit). Pénalité du prix (`bid_cost`) du bot plan × 1,5 → 17,3 %, × 0,67 → 16,7 % (150 parties, actuel : 22,7 %) :
  le réglage actuel reste ; le défaut tient plutôt à qui vise quel dieu qu'au prix accepté.
- **Générations jouées par `plan`** (15/12) : quatre séances d'auto-jeu de `look` n'ont rien appris à 3-5 joueurs ;
  `plan:100000:11` bat `look` (71,5 % à 2 joueurs, 41,7 % à 3) et peut servir de professeur. Coût mesuré : 48 parties
  à 3 joueurs en 307 s sur 16 threads, environ 560 parties à l'heure (10 fois moins que `look`), soit une nuit par
  génération d'environ 5 000 parties ; monter `--sample` (0,05 → 0,2) pour garder plus de positions par partie.
  Garder chaque réseau seulement s'il bat le précédent ; ajouter plus tard le coup choisi (tête de politique).
- **Deux réseaux, enchères et jeu** (idée d'un collègue, 15/12) : `plan` simule déjà la valeur en PO de chaque dieu ;
  un petit réseau apprendrait la chance qu'une mise tienne (à la place de `hold_chance`), et l'effet d'Apollon
  sur le prix des dieux pour toute la table.
- **Valeur d'un dieu par le tour qu'il permet** (partie test 1.0.6 à 2 joueurs, 14/12) : le bot reprend
  Arès à 1 en boucle sans flottes (aucune île adverse atteignable) pendant que l'humain prend six îles.
  Estimer chaque dieu aux offrandes par la recherche du tour joué avec lui (comme `play_turn` du veto),
  jugée par le réseau, au lieu de `bid_score` seul.
- **Blocage à deux pions, d'emblée** (même partie) : à une Métropole de la victoire, l'humain avait besoin de
  Zeus et Arès ; le bot ouvre Zeus à 1, est délogé et ne peut plus y revenir. Le veto ne fait que surenchérir
  d'un cran sur un dieu tenu. À 2 joueurs, chercher le couple de mises qui rend la victoire inabordable
  (or adverse compté, créatures de la piste comprises) et le jouer dès la première mise ; abandonner s'il
  n'existe pas (ici le Cyclope rendait le blocage impossible : 29 PO contre 30).
- **Ne pas lâcher la protection de la dernière île** (partie test 1.0.6 à 3 joueurs, 14/12) : un bot réduit à
  une île (1 troupe) prend une île adverse vide avec Pégase, puis fonde une Métropole (Satyre) sur l'île
  qu'il vient de vider. Deux îles : plus de protection ; l'humain (31 PO) la prend un cycle plus tard avec
  1 troupe dès que Pégase ressort. La recherche ne voyait pas de menace jusqu'à son tour suivant (piste
  vide) ; l'évaluation ne compte ni la protection de la dernière île ni une Métropole sans garnison face à
  un adversaire riche qui peut snipper Pégase.
- **Difficulté par le compte de l'or** : un bot facile estimerait mal l'or adverse (erreur qui grandit
  depuis le dernier revenu), dans `state_from_view`. Un très bon humain compte tout.
- Menace par conquête dans `threat_on` (le veto la voit par la recherche, `bid_score` non).
- À 3, 4 et 5 joueurs, v3 tient toujours (la nuit du 13/12 n'a rien donné, voir docs/bots.md) :
  essayer un réseau entraîné sur les seules parties à N joueurs, ou plus de parties à 4 et 5.
- Règle de la dernière île (spec `docs/derniere-ile.md`, branche `spec-derniere-ile`) : quand elle
  arrive sur `dev`, lire `pending_clear_track` dans `state_from_view`, gérer l'achat forcé, et
  chercher des failles de la preuve par auto-jeu adverse.
- Audit des fuites d'information du serveur (session serveur), Kraken (client).
