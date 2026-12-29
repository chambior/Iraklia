# Bots : les mises dans la recherche et dans l'apprentissage

Chantier ouvert le 22/12/2026 après deux parties d'un joueur humain contre les réseaux v7 (2 joueurs) et v8
(3 joueurs), toutes deux perdues par les bots. Trois reproches : le second pion sur Apollon à 2 joueurs, l'or et
les cornes préférés aux vrais acquis, et un blocage à 12 PO sur Poséidon alors que l'adversaire gagnait par Zeus,
premier dieu de la file. Objectif : que les mises sortent de la recherche et de l'apprentissage, pas d'une formule.
Voir aussi [bots.md](bots.md).

## Positions de test

`bots/tests/data/positions/*.json` : douze positions de mises de ces deux parties (état complet, sans nom ni
jeton), écrites par `iraklia-bidlab --log partie.jsonl --steps N --export dossier`.

- `trio-64` : le 12 sur Poséidon. Zeus en tête de file, Chimère sur la piste, Pégase en défausse, l'adversaire a
  11 PO. Attendu : tenir Zeus. C'est un test (`[auction]` dans `bots/tests/test_bots.cpp`).
- `duel-3`, `duel-47` : le second pion sur Apollon. Attendu : un dieu.
- `duel-1`, `-11`, `-31`, `-46`, `-59`, `-74`, `-95`, `-116` : le premier pion, joué sur Apollon aux cycles 1 à 8.

## Ce que coûte une recherche à travers les mises

`iraklia-bidlab --measure` compare, sur des positions de mises tirées de parties du bot :

- A : pour chaque mise candidate, l'enchère est jouée jusqu'au bout par le bot, le réseau juge le début des actions ;
- B : comme A, puis tout le cycle d'actions est joué dans l'ordre de la file, le réseau juge le début du cycle suivant.

| joueurs | bot `plan:100000:43` | A | B |
|---|---|---|---|
| 2 | 0,26 s | 10,5 s | 23 s |
| 3 | 0,86 s | 7,3 s | 54 s |
| 5 | 4,1 s | 75 s | 248 s |

(32 positions par ligne, une simulation par candidate, 8 threads.) B partout mettrait une partie à 5 joueurs à
près de 5 heures : c'est un professeur, pas un joueur. Sur les positions de test, B va dans le sens du joueur
humain (Poséidon de 2 à 13 PO : 5 %, Zeus : 20 à 33 % ; un dieu plutôt que le second Apollon du cycle 1 ; un dieu
5 fois sur 8 au premier pion). A, le réseau seul, non : il garde son or (Apollon 22 fois sur 32 à 5 joueurs).

## L'enchère cherchée : `plan`, drapeau 128

`plan:100000:171` (43 + 128). À son tour de miser, le bot explore l'arbre de l'enchère jusqu'au début des
actions : sa mise, puis celles des autres dans l'ordre réel, délogements compris. Chaque joueur choisit la mise
qui maximise sa propre part de victoire (max-n), jugée par le réseau à la feuille. Mises explorées par dieu : la
moins chère, la mise « imprenable » (qu'aucun adversaire ne peut couvrir), les deux suivantes à la racine, et
Apollon ; sous la racine, les trois meilleures à un coup. Ni `bid_score`, ni `hold_chance`, ni `apollo_gift`, ni
`win_block_bid`, ni veto.

Victoire dans le cycle : à une feuille, si un joueur gagne à son tour (recherche `wins_from`, dans l'ordre de la
file), il prend tout, sauf si un joueur qui passe avant lui peut l'en empêcher en achetant une créature de la
piste. Au début de son tour, le bot fait cet achat s'il arrête la victoire d'un joueur qui passe après lui
(`deny_win`).

Résultats avec les réseaux actuels :

- `trio-64` : Zeus à 12 PO, en 0,07 s (le bot en service : Poséidon à 12).
- duel : Apollon 5 fois sur 10 au lieu de 10, mais les deux seconds pions restent sur Apollon.
- match à 2 joueurs contre `plan:100000:43`, même réseau v7 : **28,5 % sur 400 parties**. Sans la prolongation
  des victoires : 28,0 % sur 200. La perte ne vient donc pas de la détection des victoires mais du réseau, qui
  n'a jamais appris à juger le résultat d'une enchère : en auto-jeu tous les bots misaient avec la même formule.

L'enchère cherchée n'est donc pas un progrès tant que le réseau n'a pas été entraîné pour elle.

## Ce qui change pour l'apprentissage

- **Encodage version 2** (`features.hpp`) : la version 1, suivie de la défausse et, par joueur, du second pion à
  2 joueurs, des pions à poser, du joueur délogé, du rang sur Apollon, du second dieu joué et des Temples. Un
  réseau de version 1 lit le début du vecteur et reste utilisable ; `nn/train.py --init` l'élargit (entrées en
  plus à zéro : il calcule d'abord comme avant).
- **Auto-jeu** (`iraklia-selfplay`) : `--explore-bids P` tire une mise sur P parmi les moins chères ; `--net`
  écrit une cible à court terme (part de victoire estimée au début du cycle suivant) ; `--teach P` essaie, à une
  mise sur P, chaque candidate par la recherche complète B et écrit la position d'après la mise avec cette valeur.
- **Entraînement** (`nn/train.py`) : fichiers des deux versions mélangés, perte = cible finale + `--soon` × cible à
  court terme ; la validation reste sur la cible finale.
- **Générations** (`nn/generations.py`) : `--short-target`, `--explore-bids`, `--sample-auction`, `--teach`,
  `--teach-rollouts`, `--bin` (dossier des exécutables). Sans ces options, la commande d'auto-jeu est inchangée.

Aucune génération n'a encore tourné avec ces options.

## Positions à 4 joueurs (parties du 22/12/2026 contre trois LLM) et fin de l'enchère

Six positions de plus dans `bots/tests/data/positions/` :

| fichier | cycle, siège | ce qu'elle montre |
|---|---|---|
| `llm4-109.json` | 7, joueur 1 | raid : il gagne dans le cycle (Chimère ou Pégase sur une Métropole vide, puis la sienne par quatre bâtiments), par Arès repris au joueur 4 ou par Zeus. Testée. |
| `llm4-105.json`, `llm4-106.json` | 7, joueurs 3 et 4 | les mêmes mises vues par ceux qui passent avant : aucune mise ne l'arrête (il couvre tout). |
| `llm4b-129.json` | 8, joueur 4 | bâtisseur : Athéna (deux Universités, le Cyclope en change une) ou Zeus (deux Temples et le Cyclope) donnent la seconde Métropole. Testée. |
| `llm4b-131.json` | 8, joueur 1 délogé | reprendre Athéna ne suffit pas : délogé, le joueur 4 gagne par Zeus. |
| `llm4b-105.json` | 7, joueur 4 (29 PO) | raid préparé : Arès en tête de file et Pégase sur une Métropole gardée par une troupe. Pas une victoire dans le cycle : c'est au réseau de la voir. |

Ces positions ont montré un défaut de l'enchère cherchée : passé `kAuctionPlies` coups, le réseau jugeait l'enchère
inachevée. Les adversaires d'un joueur qui gagne dans le cycle « choisissaient » donc de se déloger en rond jusqu'à
cette profondeur, et la victoire disparaissait (la mise gagnante valait autant qu'Apollon). Désormais l'enchère est
toujours menée à son terme : au-delà de `kAuctionPlies` une seule mise par nœud (la meilleure à un coup), au-delà de
`kAuctionEnd` chacun se replie sur Apollon. `iraklia-bidlab --trace` écrit la valeur de chaque mise candidate et les
victoires dans le cycle trouvées.

## Encodage version 3 : entrées de menace

Les deux parties à 4 se sont décidées un cycle avant la victoire (personne ne pouvait plus l'empêcher par les mises
au cycle où elle tombe) : c'est donc au réseau de voir la menace. Il voyait déjà les troupes et les bâtiments île par
île, la piste et l'or de chacun, mais pas leurs croisements. La version 3 ajoute, en fin de vecteur :

- globales : Pégase à portée, Cyclope à portée (sur la piste, ou en défausse avec la Chimère sur la piste) ;
- par joueur : la plus faible garnison sur une de ses Métropoles, une Métropole gardée par une troupe au plus, sa
  part de l'or en jeu, peut-il miser plus que tous les autres (or plus Prêtres), et l'écart.

Comme pour la version 2, les réseaux antérieurs restent lus (ils lisent le début du vecteur), `nn/train.py --init`
élargit le réseau de départ par des colonnes nulles, et les données des versions 1 à 3 se mélangent.

## Mesures du 23/12/2026

- À 4 joueurs, match de référence (200 parties, même réseau `net-4` des générations à 4 joueurs pour tous) : un
  `plan:100000:171` contre trois `plan:100000:43` gagne 39,5 % des parties, les anciens 20,2 % chacun (égalité
  25 %). À réseau égal, l'enchère cherchée paie donc à 4 joueurs, alors qu'elle perdait à 2 joueurs avec `value-v7`
  (28,5 %).
- À 2 joueurs, première génération apprise avec l'enchère cherchée (auto-jeu de 4 h, mises explorées, cible à court
  terme) : 88,0 % sur 400 parties contre `value-v7`, les deux avec `plan:100000:171`. Sur les dix positions `duel-*`,
  le bot ouvre par un dieu au cycle 1 (Zeus à 3, puis Athéna à 1) là où `value-v7` jouait deux fois Apollon ; il joue
  encore Apollon sur quatre positions.
- Génération 2 (58,5 % contre la première, 88,5 % contre `value-v7`) : contre le bot en service (`plan:100000:43` +
  `value-v7`), `plan:100000:171` avec ce réseau gagne 60,0 % sur 400 parties, là où il perdait à 28,5 % avec
  `value-v7`. Apollon n'est plus joué que sur deux des dix positions `duel-*`. Génération 3 : 64,0 % contre la
  deuxième.
- À 4 joueurs, première génération avec l'enchère cherchée et l'encodage version 3 : 37,9 % sur 400 contre `net-4`
  (égalité 25 %). La position témoin du raid (`llm4b-105`, un Arès cher attendu) n'est pas encore vue (Zeus à 2).

## `value-v9.bin` : réseau à 2 joueurs de l'enchère cherchée (26/12/2026)

- `bots/weights/value-v9.bin` est le réseau de la génération 9 de la boucle `gen2p-encheres` (encodage version 2,
  à utiliser avec `plan:100000:171@bots/weights/tuned-n2.json`). Générations gardées : 1, 2, 3, 4, 5 (54,4 % sur
  800), puis trois rejets (6 identique, 7 à 48,2 %, 8 à 49,5 %) et la 9 à 62,8 % sur 400 contre la cinquième.
- Contre le réseau de départ `value-v7`, les deux avec `plan:100000:171` : 91,0 %.
- Contre le bot en service (`plan:100000:43` + `value-v7`) : **69,8 %** sur 400 parties (279 à 121, graine 2171,
  aucune partie en erreur). La génération 2 faisait 60,0 % dans le même match.
- Positions `duel-*` : Apollon sur deux des dix (duel-1 et duel-31).
- Depuis le 26/12/2026 c'est le bot par défaut à 2 joueurs de `bots/tools/netbot.py` (avant : `plan:100000:43` +
  `value-v7`, toujours disponible avec `--bot`). Il lui faut un `iraklia-netbot` compilé après le 23/12/2026 : celui
  du 18/12 s'arrête à la lecture de ce bot. Vérifié par des parties netbot contre netbot sur un serveur local
  (aucun coup refusé), et les bots à 3 et 4 joueurs jouent les mêmes parties avec l'ancien et le nouveau code
  (mêmes graines, mêmes résultats). Toutes ces mesures sont entre bots ; rien n'est mesuré contre un humain.

## `value-v10.bin` (2 joueurs) et `value-v11.bin` (4 joueurs) : fin des boucles (29/12/2026)

Meilleurs réseaux des deux boucles, mis dans git pour les garder. **Aucun des deux n'est en service** : les défauts de
`bots/tools/netbot.py` ne changent pas. Toutes les mesures sont entre bots, rien n'est mesuré contre un humain.

- `value-v10.bin` : génération 15 de `gen2p-encheres` (encodage version 2, avec
  `plan:100000:171@bots/weights/tuned-n2.json`). 53,8 % sur 800 parties contre `value-v9` (51,5 % puis 56,0 %), juste
  au-dessus du seuil de 53,5 % après cinq rejets : gain faible, à confirmer. Les neuf générations suivantes (16 à 24)
  n'ont rien amélioré : l'affinage dégrade la validation dès la première époque.
- `value-v11.bin` : génération 8 de `gen4p-encheres` (encodage version 3, avec
  `plan:100000:171@bots/weights/tuned-v3.json`). Générations gardées : 1 (37,9 % contre `net-4` de `gen4p`), 5 (31,8 %
  contre la 1, 37,6 % contre `net-4`) et 8 (29,8 % contre la 5), sur 400 parties, égalité 25 %. Position témoin du raid
  (`llm4b-105`) vue : Arès à 6. Générations 9 à 13 rejetées (19,8 à 24,8 %). Pas de match contre le bot en service à
  4 joueurs (`plan:100000:43` + `value-v3`).
