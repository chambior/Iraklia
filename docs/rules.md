# Règles implémentées par Iraklia

Référence du moteur de jeu (jeu de base, 2 à 5 joueurs). Texte rédigé dans nos propres mots à partir
du livret et de la fiche récapitulative ; en cas de doute sur un point, c'est le jeu physique qui
fait foi. Les points à vérifier sont regroupés en fin de document (**Questions ouvertes**).
Les extensions (Hadès, Titans, Monuments) viendront dans des documents séparés.

Les noms ci-dessous (« PO », « troupe », « flotte »…) sont ceux utilisés dans le code.

## 1. But du jeu

Posséder **2 Métropoles à la fin d'un cycle** (3 à 2 joueurs). Si plusieurs joueurs y arrivent le
même cycle, celui qui a le plus de PO l'emporte. La partie n'est jamais arrêtée en milieu de cycle.

## 2. Éléments

- **PO** (pièces d'or) : secrètes ; chaque joueur en commence avec 5.
- Par joueur : 8 flottes, 8 troupes, 3 marqueurs territoire, 1 ou 2 pions Offrande.
- **Plateau** : cases de mer et îles. Une île compte comme **une seule case** quelle que soit sa
  taille : un Port agit sur toutes les mers qui la bordent, une troupe protège toute l'île.
  Chaque île a un emplacement de bâtiment par case, numérotés ; la Métropole écrase les emplacements
  1 et 2 (seulement le 1 sur une île d'une case).
- **Revenus** : marqueurs prospérité sur les îles (certaines en ont à l'origine, Apollon en
  ajoute) et sur certaines cases de mer « commerce maritime ».
- Cartes : 17 créatures (voir §6), 18 Prêtres, 17 Philosophes (édition de l'auteur ; la v1.0.0
  du moteur comptait 16 Prêtres et des Philosophes sans limite, voir `Material` dans
  `core/include/iraklia/board.hpp`). Plus de carte à prendre : « plus de Prêtres / Philosophes ».
  4 tuiles Dieux : Poséidon, Arès,
  Zeus, Athéna, plus Apollon qui a sa place fixe.
- Bâtiments : Port, Forteresse, Temple, Université (10 de chaque), 10 Métropoles.
- Dés spéciaux : un par combattant et par assaut (voir **Questions ouvertes**).

### Mise en place

Chaque joueur place 2 flottes et 2 troupes selon la carte (donc 2 îles de départ, 2 PO de revenu).
Depuis la 1.0.9, les départs de la carte sont tirés au sort entre les sièges (`shuffle_starts`) : le siège
ne fixe plus que la couleur et l'ordre d'arrivée dans le salon.
Les pions Offrande sont mélangés au hasard pour fixer l'ordre du premier cycle. Cartes créatures
mélangées en pioche.

## 3. Déroulement d'un cycle

1. **Piste des créatures** — 3 emplacements (coût 4, 3, 2 PO). La créature à 2 PO est défaussée si
   elle n'a pas servi. Les autres glissent vers la droite, on complète avec la pioche (qu'on remélange
   avec la défausse quand elle est vide), de la case libre la moins chère vers la plus chère : la
   dernière carte de la pioche va moins cher que la première tirée après le remélange (depuis la
   1.0.8 ; avant, on complétait depuis la case à 4 PO). Au 1er cycle on ne pose qu'une carte (à 4 PO) ; au 2e on
   pose une carte sur la case libérée si la première a été prise, sinon deux cartes (4 et 3 PO).
2. **Piste des dieux** — on mélange les 4 dieux et on les range. À 4 joueurs le 4e est face cachée
   et ouvrira le cycle suivant (les trois autres sont mélangés). À 3 joueurs les 2 premiers sont
   visibles et les 2 autres cachés, ils jouent le cycle suivant, puis on retire au sort deux paires.
3. **Revenus** — chaque joueur reçoit 1 PO par marqueur prospérité qu'il contrôle.
4. **Offrandes** (enchères) — voir §4.
5. **Actions** — les dieux agissent dans l'ordre de la piste (§5). Après avoir joué, le joueur place
   son pion Offrande sur la case de la piste du tour de jeu qui a le numéro le plus élevé encore libre.
   Le dernier joueur à agir ouvre donc les enchères au cycle suivant.
6. **Fin de cycle** — si au moins un joueur a 2 Métropoles, la partie est finie.

## 4. Offrandes

Dans l'ordre du tour, chaque joueur place son pion Offrande sur un dieu avec une mise. Un dieu
n'accorde ses faveurs qu'à la plus haute mise.

- Surenchérir sur un dieu pris exige une mise strictement supérieure. Le joueur délogé reprend son
  pion et doit **immédiatement** miser sur un **autre** dieu, ce qui peut en déloger un troisième,
  etc. Toute la chaîne se résout avant que le joueur suivant ne joue.
- Mise > 10 : marqueur territoire sur « +10 », le pion Offrande donne l'excédent (13 = +10 et 3).
  **Pas de mise maximale** (règle officielle, confirmée par l'auteur) : au-delà de 20, le marqueur
  compte autant de dizaines qu'il faut (35 = +30 et 5). Un plafond est une variante (§8).
- **Apollon est gratuit** et plusieurs joueurs peuvent le prendre (case 1, puis 2, etc.).
- Il est **interdit de miser plus que ce qu'on peut payer** (ce serait vérifiable à la fin).
- Quand tout le monde est placé, chacun paie sa mise, **diminuée de 1 PO par Prêtre**, sans jamais
  descendre sous 1 PO (sauf Apollon, gratuit).
- **À 2 joueurs** (livret p. 6) : chacun a 2 pions Offrande ; les 4 pions sont mélangés dans
  l'ordre du tour ; on joue comme à 4 joueurs (3 dieux visibles, le 4e face cachée et en tête au
  cycle suivant). Un joueur peut déloger son propre pion. Il doit pouvoir payer **la totalité** de
  ses offrandes ; chaque Prêtre économise 1 PO sur ce total, et chaque offrande coûte au moins 1 PO
  (deux offrandes : 2 PO au moins, même avec beaucoup de Prêtres). Sources (recherche du 14/12/2026) :
  règle française de 2009 p. 6 (« Un Prêtre permet d'économiser 1PO sur la totalité des offrandes »),
  FAQ de BoardGameGeek revue par l'auteur, lue dans sa traduction italienne (« si deve pagare almeno
  1 GP per offerta »). La règle anglaise (« save 1 GP on each offering ») est une traduction trompeuse. Chaque pion sur Apollon rapporte son revenu, mais seul le
  premier pion Apollon du cycle pose le marqueur de prospérité. La partie se termine à
  **3 Métropoles** au lieu de 2.

## 5. Actions des dieux

Le gagnant d'un dieu enchaîne ses actions **dans l'ordre qu'il veut**, en les alternant à volonté,
puis passe la main. Actions possibles : appeler des créatures, recruter, construire, action spéciale.

| Dieu | Recruter | Construire | Action spéciale |
|---|---|---|---|
| **Poséidon** | 1 flotte gratuite ; la 2e coûte 1, la 3e 2, la 4e 3 PO (max 4 par tour, 8 en jeu) | Port | 1 PO : déplacer des flottes (max 3 cases) |
| **Arès** | 1 troupe gratuite ; 2e : 2, 3e : 3, 4e : 4 PO (max 4 par tour, 8 en jeu) | Forteresse | 1 PO : déplacer des troupes d'une île à une autre |
| **Zeus** | 1 Prêtre gratuit ; 1 de plus pour 4 PO | Temple | 1 PO : défausser une créature visible et la remplacer par la pioche |
| **Athéna** | 1 Philosophe gratuit ; 1 de plus pour 4 PO | Université | — |
| **Apollon** | — | — | revenus (voir plus bas) |

- Construire coûte **2 PO** par bâtiment (plusieurs du même type permis, même sur une île).
- Les actions spéciales de Poséidon, Arès et Zeus se répètent tant qu'on peut payer.
- Nouvelle flotte : sur une case de mer adjacente à une île du joueur, vide, occupée par ses flottes,
  ou **occupée par un adversaire** : toutes les flottes recrutées dans l'action arrivent alors
  ensemble sur cette case (une seule case par action) et l'attaquent (bataille navale). Nouvelle troupe : sur une île du joueur.
- **Apollon** : pas d'action autre que celle-ci. Il joue en dernier. Il donne 1 PO si le joueur a
  plusieurs îles, **4 PO s'il n'en a qu'une**. Le **premier** joueur d'Apollon du cycle place en plus
  un marqueur prospérité sur une île de son choix (+1 PO par cycle, définitif, cumulable).

**Annulation du tour** (aide de jeu en ligne, pas une règle du livret ; conception :
[annulation.md](annulation.md)). Pendant le tour d'un dieu, le joueur peut annuler ses coups un par
un, jamais pendant les enchères ni après être passé au dieu suivant. Le cœur classe chaque coup
(`undo_step`, `core/include/iraklia/undo.hpp`) :

- **irréversible** s'il a révélé une information ou fait décider un autre joueur : tout combat (dés),
  le Griffon (or de la cible), même copié par la Chimère, la carte retournée par Zeus, et toute décision
  d'un autre joueur (retraite ou « tenir bon ») ou tout coup joué en plein combat ;
- **fin de tour** s'il a fait passer au dieu suivant (ou fini le cycle, ou la partie) ;
- **réversible** sinon, y compris le remélange de la Chimère (la vue d'un joueur ne donne que le nombre
  de cartes de la pioche) et le Sphinx.

On ne remonte jamais avant le dernier coup irréversible. Le hasard n'est pas sauvegardé : un remélange
caché refait après une annulation peut différer, ce qui ne donne rien au joueur puisqu'il ne le voit pas.

### Effets des bâtiments et des cartes

- **Port** : +1 au dé du défenseur dans les batailles navales sur les mers voisines de l'île, par Port.
- **Forteresse** : +1 au dé du défenseur dans les batailles sur l'île, par Forteresse.
- **Temple** : −1 PO sur l'achat de créatures, une fois par Temple et par cycle ; **minimum 1 PO** par
  créature, quel que soit le nombre de Temples. Compte par joueur (1.0.4) : x réductions utilisées ce
  cycle, y Temples possédés (Métropoles comprises), max(y − x, 0) réductions disponibles.
  - x revient à 0 au début de chaque cycle. À 2 joueurs, un Temple ne sert donc pas pour les deux
    dieux d'un même joueur.
  - Gagner un Temple (île prise, construction, Cyclope) : y + 1. Un Temple pris se « recharge » pour
    son nouveau propriétaire (FAQ relue par l'auteur).
  - Perdre un Temple (île prise par un autre, Géant, Cyclope, Métropole posée par-dessus) : y − 1 et
    x − 1 (jamais sous 0), pour garder la réduction de ses autres Temples.
  - Seule exception : la conversion des 4 bâtiments en Métropole. La Métropole remplace le Temple,
    x et y ne changent pas : pas de recharge (FAQ relue par l'auteur).
- **Université** : aucun pouvoir, mais elle compte pour la Métropole.
- **Prêtre** : voir §4. **Philosophe** : le 4e est défaussé immédiatement contre une Métropole.

### Déplacements

- **Flottes (Poséidon)** : des flottes d'une même case partent ensemble, avancent de 3 cases au plus,
  peuvent en ramasser ou en laisser en route. Entrer dans une case occupée par une flotte adverse
  **met fin au mouvement** et lance une bataille navale. (Pathfinding : `reachable_in`, recherche en largeur.)
- **Troupes (Arès)** : de tout ou partie des troupes d'une île vers une autre île **reliée par une
  chaîne de flottes de leur couleur** (`army_destinations`).
  - Débarquer sur une île sans troupe ennemie : on la prend sans combat, **même avec une
    Forteresse**.
  - Si on quitte entièrement l'île de départ, on y pose un marqueur territoire : elle reste à nous
    tant que personne n'y débarque (une île possédée ne redevient jamais neutre).
  - **Dernière île** : on n'attaque pas la dernière île d'un joueur, sauf si l'attaquant a, juste après la
    conquête, le nombre de Métropoles de la victoire (2, ou 3 à 2 joueurs) : les siennes, celle de l'île
    visée, et celle qui lui est due si la conquête lui donne les 4 types de bâtiments, à condition qu'il ait
    une île sans Métropole pour la recevoir (1.0.4 ; avant, cette dernière était oubliée). Depuis la
    1.0.4, il faut aussi prouver que la partie se termine forcément à la fin du cycle, quoi que fassent
    les joueurs qui jouent encore (certificat, `core/src/last_island.cpp`), vérifié au débarquement,
    avant le combat. Si la preuve ne tient qu'avec la piste des créatures vide, la conquête est permise
    à condition que l'attaquant puisse acheter toutes les créatures restantes (plan d'achats) : il ne
    peut alors rien faire d'autre avant (`pending_clear_track`). Jusqu'à la fin de son tour, une action
    de l'attaquant qui casserait la preuve est refusée, et toute action qui ouvrirait un nouveau combat
    aussi (prudent). Spécification : `docs/derniere-ile.md`.

### Combat

Assaut répété jusqu'à ce qu'il ne reste qu'un camp :
1. Chaque camp lance un dé et ajoute son nombre de troupes (ou de flottes) engagées, plus les bonus de
   Forteresse (défenseur sur l'île) ou de Port (défenseur en mer voisine).
2. Le **plus petit total perd une unité** (rendue à sa réserve). À égalité, **les deux** en perdent une.
3. S'il reste des unités des deux côtés, le **défenseur** peut battre en retraite, sinon l'attaquant
   le peut, sinon nouvel assaut.
   - Retraite terrestre : vers une île du joueur reliée par ses flottes à l'île du combat.
   - Retraite navale : vers une case de mer adjacente vide ou contrôlée par lui.
   - Sans destination valable, la retraite est impossible.
4. Le vainqueur contrôle l'île ou la mer, et **gagne tous les bâtiments** de l'île.

Dans le moteur (`combat.py`) : le premier assaut se joue dès que le déplacement entre chez
l'adversaire. Ensuite, chaque joueur qui peut se replier est interrogé (défenseur d'abord) par
`Retreat(player, to)` ou `Stand(player)` ; si personne ne le peut, les assauts s'enchaînent. Une
Métropole compte comme une Forteresse (terre) et comme un Port (mer). Tant qu'un combat est ouvert,
aucune autre action n'est acceptée.

Si les deux camps s'annihilent sur une île, le défenseur la garde (marqueur à sa couleur) : elle lui
rapporte et ses bâtiments fonctionnent, mais elle n'a plus de défense tant qu'il n'a pas recruté.

### Métropoles

Deux voies :
- **Économique** : les 4 types de bâtiments (même répartis sur plusieurs îles) sont retirés et
  remplacés par une Métropole sur une île du joueur : elle écrase les emplacements 1 et 2 de
  cette île (les bâtiments qui s'y trouvaient disparaissent). Si le joueur a plusieurs bâtiments
  d'un même type, **il choisit** lequel retirer.
- **Intellectuelle** : 4 Philosophes défaussés contre une Métropole, mêmes règles d'emplacement ; s'il
  n'a qu'une île et qu'elle contient déjà une Métropole, les Philosophes sont simplement perdus.
- **Conquête des 4 types** : un joueur qui prend une île (débarquement sans combat, combat gagné,
  y compris par la retraite du défenseur, Pégase…) et possède ainsi les 4 types de bâtiments sur
  l'ensemble de ses îles fonde aussitôt une Métropole, exactement comme par la voie économique :
  il choisit l'île de la Métropole et, s'il a plusieurs bâtiments d'un même type, lesquels retirer
  (règle confirmée par l'auteur du jeu).
- **Conquête** : prendre une île qui en contient une.

Une Métropole cumule les effets de tous les bâtiments.

Dans le moteur (`engine.cpp`) : `Build` et le Cyclope fondent la Métropole dans la même action
(`finish_buildings`, champs `metropolis_island` et `remove`). Pour la conquête, la vérification est
générique : après **toute** action réussie, s'il n'y a pas de combat ouvert et qu'un joueur qui
vient de prendre une île pendant cette action (son propriétaire a changé) possède les 4 types,
`State::pending_metropolis` reçoit son numéro (`arm_pending_metropolis`). Un combat qui se termine
par `Retreat` ou `Stand` arme donc la Métropole à ce moment-là. Une position préparée où un joueur
aurait déjà les 4 types sans conquête (traces figées de `core/tests/data`) n'arme rien. Tant qu'il
est armé, seule `FoundMetropolis(player, metropolis_island, remove)` de ce joueur est acceptée
(erreur `metropolis_pending` pour toute autre action, comme le verrou de combat) ; elle réutilise
`finish_buildings`, émet `MetropolisCreated` et désarme. Si toutes ses îles ont déjà une Métropole,
les 4 bâtiments sont retirés sans nouvelle Métropole (comme pour `Build`).

## 6. Créatures mythologiques

Appeler une créature : payer le prix de son emplacement (4, 3 ou 2 PO, moins Temples), prendre la
carte et **appliquer l'effet immédiatement** ; elle va ensuite à la défausse (on ne garde rien en
main). Le gagnant d'un dieu peut en appeler plusieurs ; les derniers joueurs du cycle risquent de
n'en plus trouver. Apollon ne permet pas d'en appeler.

**Effet obligatoire** (FAQ relue par l'auteur, règles 1.0.4, `mandatory_effects`) : on peut acheter une
créature dont l'effet est impossible, elle ne fait alors rien (`NoEffect`) ; mais si l'effet est
possible, il est **obligatoire**, même contre soi. Seuls le Sphinx et le Zéphyr sont facultatifs (0
unité revendue, 0 pas), ainsi que le déplacement payant du Kraken. La Harpie peut retirer une de ses
propres troupes, le Géant détruire un de ses propres bâtiments. La Chimère doit prendre une carte de la
défausse si elle n'est pas vide, mais peut choisir une carte dont l'effet est impossible. Détail carte
par carte : `docs/derniere-ile.md` §6.3. Avant la 1.0.4 : achat refusé sans cible, Sphinx et Zéphyr à au
moins un pion ou un pas, Harpie sur une troupe adverse seulement.

### Effets instantanés

| Créature | Effet |
|---|---|
| **Sirène** | Retire une flotte **isolée** adverse du plateau et la remplace par une des nôtres (si la réserve est vide, on en reprend une ailleurs sur le plateau). |
| **Pégase** | Déplace tout ou partie des troupes d'une île à une autre, **sans chaîne de flottes** ; seul moyen d'envahir sans Arès. |
| **Géant** | Détruit un bâtiment (pas une Métropole). |
| **Chimère** | Prend la carte de son choix dans la défausse et l'applique, puis remélange défausse et pioche. |
| **Cyclope** | Remplace un de nos bâtiments par un autre type ; si on a ensuite 4 types différents, Métropole. |
| **Sphinx** | « Revend » flottes, troupes, Prêtres, Philosophes à **2 PO l'unité** (pions en réserve, cartes à la pioche). |
| **Harpie** | Retire une troupe du plateau (rendue à son propriétaire). |
| **Griffon** | Vole la moitié (arrondie à l'inférieur) des PO d'un joueur, qui doit **montrer sa fortune** à tous. |
| **Les Grées** | Touche de nouveau ses revenus, comme au début du cycle. |
| **Pan** (`satyr`) | Vole un Philosophe au joueur de son choix. |
| **Dryade** | Vole un Prêtre au joueur de son choix. |
| **Zéphyr** (`sylph`) | **10 pas d'une case au total**, partagés librement entre nos flottes (détails en §7) ; seul moyen de bouger ses flottes sans Poséidon. |

Dans le moteur (`creatures.py`) : `BuyCreature(player, slot, effect)` où `effect` est la classe de
paramètres propre à la créature (cible, île, emplacement...). La **réduction de Temple** (−1 PO par
Temple, Métropole comprise) est répartie sur les achats du cycle (§5, Temple), jamais en dessous de 1 PO par
créature. Zeus peut aussi payer `ReplaceCreature` (1 PO). La Chimère remélange pioche et défausse,
elle-même comprise. 
### Créatures à figurine (effet durable)

Cinq créatures ont une figurine car leur effet reste sur le plateau. Quatre (Minotaure, Méduse,
Chiron, Polyphème) suivent la même règle : on pose la figurine sur l'île de son choix, l'effet vaut
tant qu'elle y est, jusqu'au début de notre prochain tour, et la carte n'est défaussée que lorsqu'on
joue les actions de son dieu au cycle suivant. **Deux figurines sur la même île s'annulent** : cartes
défaussées, figurines retirées. Le Kraken fait exception (voir plus bas).

| Créature | Effet |
|---|---|
| **Minotaure** | Compte comme 2 troupes pour protéger l'île, ne bat jamais en retraite. En combat, les troupes du défenseur sont éliminées d'abord ; quand il ne reste que lui, il est éliminé si le défenseur perd un assaut de plus. |
| **Méduse** | Les troupes de l'île ne peuvent pas être déplacées (on peut y débarquer). |
| **Chiron** | Protège l'île contre Pégase, Géant et Harpie : aucun ne peut viser ses troupes ou bâtiments. |
| **Polyphème** | Les flottes adjacentes à l'île sont repoussées d'une case, aucune flotte ne peut y accoster. Le joueur qui l'a joué les déplace dans l'ordre et la direction de son choix ; deux flottes de couleurs différentes ne partagent pas une case ; un déplacement impossible détruit la flotte. |
| **Kraken** | Se pose sur une case de mer : les flottes présentes sont détruites (pions rendus). Pour chaque PO de plus, il avance d'une case en détruisant les flottes rencontrées. Il reste ensuite sur sa case, interdite à toute flotte jusqu'à ce qu'on le rejoue ; le joueur suivant qui l'appelle peut le faire replonger et réapparaître où il veut. |

Dans le moteur (`core/src/engine.cpp`, `end_turn`) : une figurine d'île quitte le plateau au **début
du prochain tour de son propriétaire** (carte défaussée). **À 2 joueurs**, où l'on joue deux fois par
cycle, c'est son **premier tour du cycle suivant** (aide de jeu officielle) : son second tour du même
cycle ne la retire pas. Les règles 1.0.2 et avant la retiraient à chaque tour de son propriétaire
(gardé pour rejouer les anciennes parties : `Rules::figurines_until_first_turn`). Interprétations retenues, à vérifier au jeu physique :
- **Minotaure** : 2 troupes de défense pour son propriétaire sur l'île, même sans troupe ; on perd
  d'abord les vraies troupes, puis le Minotaure d'un seul coup ; le défenseur ne bat pas en retraite.
- **Méduse** : les troupes de l'île ne peuvent ni partir ni battre en retraite ; on peut débarquer.
- **Chiron** : Pégase (île d'arrivée), Géant et Harpie ne peuvent pas viser cette île.
- **Polyphème** : aucune flotte ne s'arrête sur une case voisine de l'île (déplacement, dépôt,
  recrutement) ni ne la **traverse** (Legendary Edition : « No Fleet may occupy or move through these
  Sea Areas » ; le livret de base dit seulement « no fleet can land » et ne parle pas de traversée).
  Variante : traverser sans s'arrêter (lecture littérale de la base, règles 1.0.2 et avant). Les
  flottes repoussées vont sur une case voisine hors du rivage ; une case occupée par une autre
  couleur est exclue ; destruction seulement si aucune case ne convient.
- **Kraken** : 1 PO par case d'avance en plus du prix ; il détruit aussi vos propres flottes ;
  la case qu'il occupe est interdite d'entrée à toute flotte.

## 7. Points tranchés et questions ouvertes

Confirmés sur le jeu physique :
- **Emplacements** : une case de bâtiment par case d'île, numérotés. Les emplacements 1 et 2 sont
  ceux que la Métropole **écrase** (seul le 1 sur une île d'une case). Le joueur choisit l'emplacement
  quand il construit ; rien n'est choisi après coup (dans le code : emplacements 0 et 1).
- **17 créatures** dans le jeu de base (aucune carte supplémentaire utile).
- **Dés** : faces `0, 1, 1, 2, 2, 3`.
- **Kraken** : sa carte est défaussée immédiatement ; seule la figurine reste en mer.
- **Sirène** : « flotte isolée » = la seule flotte de ce joueur dans sa case.
- **Apollon** : revenus de 1 PO (plusieurs îles) ou 4 PO (une seule île).
- **Chimère** : elle remélange bien pioche et défausse après usage (vérifié après la partie du
  11/12/2026, où les remélanges avant la fin de la pioche venaient tous d'elle).
- **Flottes** : en route, un déplacement peut **laisser et ramasser** des flottes (`FleetStep.drop`,
  `FleetStep.pickup`).
- **Zéphyr** : « The Sylph gives ten moves in total, and you can spend them on any of your fleets in
  any order. […] Moving every fleet on one sea space to an adjacent one counts as a single move,
  however many ships it holds. The Sylph moves fleets only, never troops. » (consensus des joueurs,
  RulesPal / BoardGameGeek, retenu par l'auteur). Un pas emmène autant de navires qu'on veut d'une
  case de mer à sa voisine ; on n'est pas obligé d'emmener toute la flotte, et un navire déjà déplacé
  peut repartir. Il n'y a donc ni « ramassage » ni « dépôt » comme avec Poséidon : on enchaîne des
  pas. Le livret dit que « les pouvoirs des créatures doivent être utilisés immédiatement » : les
  10 pas se jouent d'une traite (pas d'Arès au milieu). Entrer chez une flotte adverse ouvre un combat
  naval, ce qui ne peut être que le **dernier** pas. Le Kraken barre sa case, le rivage d'un
  Polyphème aussi (voir plus haut).

Points ouverts, tranchés d'après les textes officiels (`docs/private/regles/`, résumés des cartes) :
- **Dernière île** : le livret dit « sauf si l'attaquant prouve qu'il peut gagner la partie en
  réussissant la conquête » ; la Métropole n'est qu'un exemple. Seul le nombre de Métropoles fait
  gagner : le moteur (`check_last_island`) compte les Métropoles du conquérant juste après la conquête
  (§5). La preuve que la partie se termine alors à la fin du cycle est décrite dans `docs/derniere-ile.md`.
- **Méduse** : « les troupes de l'île ne peuvent pas être déplacées, mais on peut y en déplacer ».
  Une retraite est un déplacement : elle est donc interdite aux troupes de l'île (comportement actuel).
- **Polyphème** : les flottes adjacentes sont repoussées d'une case, par le joueur qui joue la carte,
  dans l'ordre et la direction de son choix ; deux couleurs ne partagent pas une case ; un déplacement
  impossible détruit la flotte ; aucune flotte n'accoste tant qu'il est là (comportement actuel).
- **Kraken** : « chaque flotte rencontrée est détruite », sans distinction de couleur : vos propres
  flottes comprises (comportement actuel).
- **Apollon à 2 joueurs** : chaque pion Apollon rapporte son revenu (c'est un tour d'action
  distinct) ; un seul marqueur de prospérité par cycle. Le livret ne précise pas le cas d'un joueur
  qui poserait ses deux pions sur Apollon : on le laisse autorisé. À confirmer au jeu physique.
- **Prêtres à 2 joueurs** : réduction sur le total, 1 PO minimum par offrande (§4 ; confirmé par la FAQ
  revue par l'auteur). La Legendary Edition supprime ce minimum et ne fait plus jouer deux offrandes
  par joueur (deux factions par joueur) : autre règle, non suivie ici.
- **Plateaux 2/3/4 joueurs** : reconstitués d'après les plans du livret (voir `docs/board.md`).

## 8. Variantes

Choisies à la création d'un salon (panneau « Connexion », « Variantes ») ; le salon les annonce à
chaque joueur et le journal de partie les note. Ce sont, pour l'essentiel, les règles que nous avons
lues autrement au fil des versions. Dans le code : `Rules` (`core/include/iraklia/board.hpp`), en JSON
par `rules_to_json` / `rules_from_json` (`"version"` : `"1.0.9"`, ou `"1.0.0"` / `"1.0.2"` / `"1.0.3"` /
`"1.0.4"` / `"1.0.8"` pour les règles de ces versions ; champ inconnu ou valeur hors bornes : refusé).

| Variante | Champ JSON | Par défaut (officiel) | Variante |
|---|---|---|---|
| Plafond d'offrande | `bid_cap` | `0` : aucun | `20` (nos versions 1.0.0 à 1.0.2), `25` (Legendary Edition), `10` (règle maison à 2 joueurs) |
| Matériel | `priests`, `philosophers` | `0`, `0` : sans limite (depuis la 1.0.9) | `18`, `17` (édition de l'auteur ; défaut de la 1.0.1 à la 1.0.8), `16`, `0` (1.0.0) |
| Zéphyr en un seul déplacement | `zephyr_jump` | `false` : 10 pas d'une case (§7) | tout ou partie d'une flotte, un seul déplacement jusqu'à 10 cases ; chemin le plus court vérifié par le moteur (ni Kraken, ni flotte adverse traversée, ni rivage d'un Polyphème ; finir sur une flotte adverse ouvre un combat) |
| Remélange par la Chimère | `chimera_reshuffle` | `true` | `false` : la carte copiée et la Chimère vont à la défausse ; la pioche n'est remélangée que vide |
| Ramassage de navires | `fleet_pickup` | `true` | `false` : en route, une flotte peut laisser des navires, pas en ramasser |
| Rivage d'un Polyphème | `polyphemus_blocks_passage` | `true` : infranchissable (Legendary Edition) | `false` : on le traverse sans s'y arrêter (lecture littérale de la base ; 1.0.2 et avant) |
| Figurines sur une même île | `figurines_coexist` | `false` : elles s'annulent, les deux cartes vont à la défausse (livret) | `true` : les deux restent, chacune avec son effet (1.0.4) |

Corrections de règle, pas des variantes : `figurines_until_first_turn` (figurines à 2 joueurs, §6) et
`temple_once_per_cycle` (réduction de Temple par cycle et non plus par tour d'action, 1.0.4) et
`last_island_proof` (dernière île : Métropole due pour les 4 types comptée, 1.0.4) et
`mandatory_effects` (effets de créature obligatoires, achat sans effet, §6 ; 1.0.4) et
`refill_cheapest_first` (piste des créatures complétée de la moins chère à la plus chère, §3 ; 1.0.8) et
`shuffle_starts` (départs de la carte tirés au sort entre les sièges, §2 ; 1.0.9), réglées
seulement par la version des règles pour rejouer les anciennes parties.

Restent tranchés sans variante, faute de texte qui les remette en cause (§7) : le minimum de 1 PO par
offrande à 2 joueurs avec les Prêtres, deux pions sur Apollon à 2 joueurs, la retraite interdite sous
la Méduse, le Kraken qui détruit aussi nos propres flottes.

## 9. Pour les extensions

Hadès (modules : héros, objets magiques, créatures et prêtresses supplémentaires), Titans (jusqu'à 6
joueurs, nouveau plateau) et Monuments modifient surtout des **données** (cartes, dieux, plateaux) et
ajoutent quelques actions. Le moteur doit donc :
- déclarer les créatures, les dieux et les bâtiments comme des données plutôt que du code en dur ;
- permettre d'ajouter de nouveaux types d'action sans changer le cycle ;
- paramétrer le nombre de joueurs, la taille du plateau et la condition de victoire.
