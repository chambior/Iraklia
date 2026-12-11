# Principes de jeu (donnés par l'auteur du projet, joueur expérimenté)

Ces principes guident les bots (`docs/bots.md`) et servent à juger leur force : un taux de victoire
bots contre bots ne mesure pas la force réelle de jeu. Texte rédigé d'après les messages de l'auteur.

## Économie et blocage

- Un bon joueur commence par l'**économie** : l'essentiel du jeu est d'**empêcher les autres
  d'atteindre leurs conditions de victoire**, et une économie permet d'être un meilleur
  « empêcheur » ou d'être plus dur à empêcher.
- Les **cornes d'abondance** sont très importantes : il faut des pièces pour tout faire. Quitter
  une corne en mer avec la flotte qui la tient est une **perte sèche** d'une ressource convoitée
  (1 PO par tour) : mauvais dans 99 % des cas, et à ne faire que si cela permet ensuite un énorme
  gain. Les bots actuels bougent cette flotte sans raison.
- **Classique** : jouer Poséidon dès le début pour aller prendre les cornes d'abondance maritimes
  des autres, quitte à se battre pour elles.
- Les parties serrées se terminent quand un joueur **met 20 sur un dieu qui le fait gagner**,
  souvent Zeus.

## Dieux

- Le meilleur dieu à prendre est un équilibre entre son **coût**, les **opportunités** qu'il crée
  pour les tours suivants et sa capacité à **empêcher les autres** d'atteindre leur victoire. Un
  joueur bien défendu à qui il ne manque qu'un Port n'a rien à faire sur Athéna en fin de partie.
- Poséidon et Arès sont plus prisés en début de partie, Zeus et Athéna en fin. À un certain
  revenu, Poséidon devient bien moins utile : la victoire se décide sur la prochaine sortie de
  Pégase avec Arès, ou sur Zeus.
- Les 2/3 des parties se terminent avec **Zeus** qui fait tourner les créatures pour chercher
  Pégase, le Cyclope, Pan ou la Chimère.
- **L'ordre du tour** compte : le premier dieu est très avantagé en fin de partie, car il achète
  les créatures en premier. L'ordre est aléatoire au début, puis dépend de la partie : c'est une
  part de la stratégie.
- Le **placement de départ** donne un avantage (mesuré : voir « Sièges déséquilibrés » dans
  `docs/bots.md`) ; c'est une donnée normale du jeu.

## Armées et conquête

- Une **grosse armée** (4 ou 5 soldats) sur une même île ouvre des attaques contre de fortes
  positions ennemies.
- **Pégase** est l'action la plus forte du jeu, surtout avec une grosse armée. **Piquer une cité
  adverse avec Pégase + une grosse armée** est une stratégie très prisée.

## Voies de victoire

- **Multiplier les voies de victoire** (bâtiments + Philosophes + menace sur une cité adverse)
  est souvent la clé : il devient de plus en plus difficile de nous empêcher d'avoir les dieux
  voulus.
- On peut construire **deux cités en un tour** avec Athéna si on a deux Philosophes et les trois
  autres bâtiments : cela peut arriver dès le 5e tour, sans créature ni attaque.
