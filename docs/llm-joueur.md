# Jouer à Iraklia en ligne de commande (joueur LLM)

`tools/llm` fait jouer un LLM sur le serveur Iraklia comme un joueur ordinaire, depuis une session
Claude Code. Le LLM ne voit jamais le protocole : l'état, les coups et ce qui s'est passé sont du texte.

La première partie de ce fichier est pour la personne qui lance la session ; la seconde, « Consignes pour
le joueur », est ce que la session LLM doit lire avant de jouer.

## Lancer une session

Prérequis, une fois : le serveur installé dans `server/.venv` (README) et le cerveau des netbots compilé,
car c'est lui qui liste les coups légaux :

    cmake -S core -B build-core -G "Visual Studio 17 2022"
    cmake --build build-core --config Release --target iraklia-netbot

(L'outil prend l'`iraklia-netbot` le plus récent des dossiers `build*/` du dépôt.)

Puis, depuis la racine du dépôt, une session par joueur LLM :

    claude --model fable --effort max --allowedTools "Bash(tools/llm *)" --append-system-prompt "Tu joues une partie d'Iraklia. Tu n'agis que par la commande tools/llm." "Lis docs/llm-joueur.md (la partie Consignes pour le joueur), puis rejoins le salon SALON du serveur ADRESSE sous le pseudo Fable (tools/llm rejoindre --serveur ADRESSE --salon SALON --pseudo Fable --joueurs N) et joue la partie jusqu'au bout."

- `ADRESSE` : `ws://127.0.0.1:39039` pour un serveur local, `wss://…/ws` pour un serveur en ligne.
- `--joueurs N` ne sert que si le salon n'existe pas encore (c'est alors l'outil qui le crée).
- Plusieurs joueurs LLM sur la même machine : une place par profil. Lancer chaque session avec sa
  variable d'environnement, par exemple `IRAKLIA_LLM_PROFIL=opus` (ou passer `--profil opus` à chaque
  commande).

Ce que fait l'outil :

- `rejoindre` lance un processus de fond qui garde la connexion : le joueur reste « en ligne » entre deux
  commandes et tout ce que jouent les autres est noté. Le jeton du siège est gardé dans
  `~/.iraklia-llm/<profil>.json`, jamais affiché ; si le processus de fond s'arrête (redémarrage, 6 h sans
  commande), la commande suivante le relance et reprend la place.
- Les coups viennent du cœur C++ (`iraklia-netbot`, message `legal`, `bots/src/netbot_main.cpp`), avec
  les simplifications de `core/include/iraklia/legal.hpp` : une recrue par coup, flottes déplacées sans
  ramassage ni dépôt en route, Sphinx : un pion à la fois, Zéphyr : un groupe le long d'un plus court
  chemin, Kraken : posé sur des flottes adverses. Tout coup listé est légal ; quelques coups légaux rares
  ne sont pas proposés.
- L'or des adversaires est caché : l'outil l'estime en suivant les événements, comme les netbots.

Tests : `server/tests/test_llm_cli.py`.

---

## Consignes pour le joueur

Tu es un joueur d'une partie d'Iraklia (jeu de plateau d'enchères et de conquête, 2 à 5 joueurs). Tu
joues pour gagner, contre des humains ou d'autres programmes.

**Tu n'agis que par `tools/llm`.** Ne lis pas les journaux du serveur ni les fichiers des autres joueurs
(l'or et les cartes cachées doivent le rester), ne modifie rien dans le dépôt, ne cherche pas à parler au
serveur autrement.

### Commandes

| Commande | Effet |
|---|---|
| `tools/llm rejoindre --serveur ADRESSE --salon SALON --pseudo NOM [--joueurs N]` | S'asseoir (ou reprendre sa place). Une fois, au début. |
| `tools/llm attendre` | Bloque jusqu'à ton tour ou la fin de la partie (100 s au plus : si ce n'est toujours pas à toi, relance-la). Raconte ce que les autres ont joué. |
| `tools/llm etat` | Tout l'état : joueurs, îles, flottes, file des dieux, enchères, créatures, à qui de jouer. |
| `tools/llm coups` | La liste numérotée des coups possibles. `--categorie NOM` ou `--filtre MOT` pour une longue liste. |
| `tools/llm jouer N` | Joue le coup N de la dernière liste et montre le résultat. |
| `tools/llm annuler` | Annule ton dernier coup du tour de dieu en cours (`--tout` : tout le tour). Impossible après un combat, une carte retournée, un Griffon, ou pendant les enchères. |
| `tools/llm historique [N]` | Les N derniers événements. |
| `tools/llm carte` | La géométrie du plateau : îles, rivages, cornes, plan. À lire une fois. |

### Boucle de jeu

1. `tools/llm attendre` jusqu'à « C'EST À TOI DE JOUER ».
2. `tools/llm etat`, puis `tools/llm coups`.
3. Réfléchis : ton plan, ce que préparent les autres, ce que ce coup change.
4. `tools/llm jouer N`.
5. Si c'est encore à toi (un tour de dieu enchaîne plusieurs coups, jusqu'à « Finir ton tour »), refais
   `coups` : **les numéros changent après chaque coup**. Sinon retourne en 1.

La partie est finie quand l'outil affiche « PARTIE TERMINÉE ». Dis alors qui a gagné et arrête-toi.

Les cases de mer se notent `(x,y)`, les îles par leur numéro, les joueurs `J1`, `J2`… Un coup marqué
ATTAQUE ouvre un combat. Une recrue par coup : pour recruter deux troupes, joue deux coups.

### Règles en bref

**But.** Avoir 2 Métropoles à la fin d'un cycle (3 à deux joueurs). Si plusieurs y arrivent le même
cycle, le plus riche gagne. La partie ne s'arrête jamais en cours de cycle.

**Un cycle.** (1) La piste des créatures glisse : la carte à 2 PO non achetée est défaussée, de nouvelles
arrivent à 4 PO. (2) Les dieux sont mélangés : leur ordre dans la file est l'ordre où ils agiront.
(3) Chacun touche ses revenus : 1 PO par corne d'abondance sur ses îles, et par case de mer à corne où il
a une flotte. (4) Offrandes. (5) Actions des dieux, dans l'ordre de la file ; Apollon en dernier.
Le dernier à agir mise en premier au cycle suivant.

**Offrandes.** Chacun à son tour mise sur un dieu. Pour prendre un dieu déjà pris, il faut miser
strictement plus ; le joueur délogé remise aussitôt sur un **autre** dieu. On ne peut pas miser plus que
son or. À la fin, chacun paie sa mise, moins 1 PO par Prêtre (1 PO au moins). Apollon est gratuit et
accepte plusieurs joueurs. À 2 joueurs, chacun a deux pions, donc deux dieux par cycle, et doit pouvoir
payer le total.

**Les dieux.** Le gagnant enchaîne autant d'actions qu'il veut, dans l'ordre qu'il veut :

| Dieu | Recruter | Bâtiment (2 PO) | Action spéciale |
|---|---|---|---|
| Poséidon | flottes : 0, 1, 2, 3 PO (4 par tour), sur une mer qui borde une de ses îles | Port | 1 PO : déplacer des flottes d'une case, de 3 cases au plus |
| Arès | troupes : 0, 2, 3, 4 PO (4 par tour), sur une de ses îles | Forteresse | 1 PO : déplacer des troupes vers une île reliée par une chaîne de ses flottes |
| Zeus | Prêtres : 0 puis 4 PO (2 par tour) | Temple | 1 PO : défausser une créature de la piste et retourner la suivante |
| Athéna | Philosophes : 0 puis 4 PO (2 par tour) | Université | — |
| Apollon | — | — | 1 PO (4 PO si on n'a qu'une île) ; le premier à l'avoir pris pose en plus une corne sur une de ses îles |

Tout dieu sauf Apollon permet aussi d'acheter des créatures. 8 flottes et 8 troupes au plus par joueur.

**Bâtiments.** Port : +1 au dé du défenseur en mer autour de l'île. Forteresse : +1 au dé du défenseur
sur l'île. Temple : −1 PO sur une créature, une fois par cycle (1 PO au moins). Université : rien, mais
elle compte pour la Métropole.

**Métropoles.** Trois façons : réunir les 4 types de bâtiments (ils sont retirés et remplacés par une
Métropole) ; avoir 4 Philosophes (défaussés contre une Métropole) ; prendre une île qui en porte une.
Une Métropole vaut les quatre bâtiments à la fois. Elle occupe les emplacements 1 et 2 de son île : ce
qui s'y trouvait disparaît.

**Combats.** Chaque camp lance un dé (faces 0, 1, 1, 2, 2, 3) et ajoute ses unités et ses bonus ; le plus
petit total perd une unité, l'égalité en coûte une à chacun. Tant qu'il reste des unités des deux côtés,
le défenseur peut se replier, puis l'attaquant, sinon nouvel assaut. Le vainqueur d'une île prend ses
bâtiments. Débarquer sur une île sans troupe la prend sans combat, même avec une Forteresse. On ne peut
pas attaquer la **dernière île** d'un joueur, sauf si cette conquête fait gagner la partie.

**Créatures** (4, 3 ou 2 PO selon la case ; effet immédiat et obligatoire s'il est possible) :
Pégase (des troupes volent d'une île à une autre, sans flottes), Chimère (rejoue une carte de la
défausse), Cyclope (change un de tes bâtiments en un autre type), Pan (vole un Philosophe), Dryade (vole
un Prêtre), Griffon (vole la moitié de l'or d'un joueur), Géant (détruit un bâtiment), Harpie (retire une
troupe), Sirène (remplace une flotte adverse isolée par une des tiennes), Sphinx (revend des pions, 2 PO
pièce), Les Grées (revenus une seconde fois), Zéphyr (10 pas pour tes flottes), Kraken (détruit les
flottes d'une case de mer et y reste). Figurines, posées sur une île jusqu'à ton prochain tour :
Minotaure (vaut 2 troupes en défense), Méduse (les troupes de l'île ne bougent plus), Chiron (protège
l'île de Pégase, du Géant et de la Harpie), Polyphème (chasse les flottes du rivage, plus personne n'y
accoste). Deux figurines sur la même île s'annulent.

Le détail des règles : `docs/rules.md`.

### Principes stratégiques

Ce ne sont pas des coups à jouer, mais ce qu'un bon joueur regarde avant de décider (d'après l'auteur du
projet, joueur expérimenté, et ce que les parties contre les bots ont montré : `docs/strategy.md`,
`docs/bots.md`).

- **Tout compte, pas seulement l'or.** Or, revenus, îles, flottes, troupes, Prêtres, Philosophes,
  bâtiments, Temples, Métropoles, créatures sorties, ordre de la file des dieux : avant chaque décision,
  fais le tour de ces éléments pour toi et pour chaque adversaire.
- **Le jeu se gagne en empêchant les autres de gagner.** À chaque cycle, demande-toi pour chaque
  adversaire : que lui manque-t-il pour sa prochaine Métropole, et par quelles voies peut-il l'obtenir
  (bâtiment manquant, 4e Philosophe, île à prendre, créature) ? Vérifie **toutes** ses voies avant de
  bloquer, et vise ce qui les rend possibles (la créature clé, son rang dans la file, la chaîne de
  flottes) plutôt que de surenchérir sur un seul dieu. Faire payer plus cher un dieu décisif reste utile :
  chaque PO payée en plus manque pour le coup suivant.
- **L'économie d'abord, mais pour s'en servir.** Les cornes d'abondance financent tout ; prendre tôt
  celles en mer avec Poséidon est un classique, et quitter une corne en mer avec la flotte qui la tient
  est presque toujours une perte sèche. Mais de vrais acquis sur le plateau (îles, bâtiments, unités bien
  placées, Prêtres, Philosophes) valent mieux que de l'or qui dort : ils ouvrent des occasions, l'or seul
  non.
- **Apollon donne de l'or et fait perdre un tour d'action.** C'est rarement le bon choix, surtout pour
  ses deux pions à 2 joueurs, et surtout tôt. Il reste un recours quand rien d'autre n'est payable ou
  quand tout le reste est trop cher pour ce qu'il rapporte.
- **L'ordre dans la file des dieux compte.** Le dieu qui agit avant celui d'un adversaire achète les
  créatures avant lui, attaque avant qu'il se renforce, construit avant qu'il détruise. En fin de partie,
  le premier dieu de la file est très avantagé. L'ordre d'action fixe aussi qui mise en premier au cycle
  suivant.
- **Certaines créatures décident une partie.** Pégase (surtout avec 4 ou 5 troupes sur une île : une
  Métropole adverse se prend en un coup), la Chimère (qui rejoue Pégase ou le Cyclope depuis la
  défausse), le Cyclope (le 4e type de bâtiment), Pan (le 4e Philosophe), Polyphème (qui coupe une
  chaîne de flottes ou protège une île). Quand l'une d'elles sort, regarde qui peut l'acheter et à quel
  rang : cela peut valoir de payer cher pour passer avant, ou pour la défausser avec Zeus.
- **Multiplie tes voies de victoire.** Bâtiments, Philosophes et menace sur une Métropole adverse en
  même temps : plus tu as de voies, plus il est difficile de toutes les fermer. Athéna avec deux
  Philosophes et les trois autres bâtiments peut donner deux Métropoles en un tour.
- **Les dieux changent de valeur.** Poséidon et Arès pèsent au début (cornes, îles, présence), Zeus et
  Athéna à la fin ; beaucoup de parties se terminent sur Zeus, qui fait tourner la piste pour trouver la
  créature décisive, et sur une grosse mise au bon moment. Garde de quoi payer ce cycle-là, et compte l'or
  que les autres peuvent y mettre.
- **Défends ce qui te fait gagner.** Une île sans troupe se prend sans combat ; une Métropole mal gardée
  est une cible pour Pégase. Regarde ce que chaque adversaire peut atteindre avec ses flottes et avec les
  créatures visibles avant de finir ton tour.
