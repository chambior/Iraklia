# Attaquer la dernière île d'un joueur (spécification 1.0.4)

Statut : décidé, à implémenter sur `dev` (cœur, protocole et client : session « iraklia client »),
puis côté bots.
Remplace la condition actuelle (`check_last_island`, `core/src/engine.cpp`) et le paragraphe
« Dernière île » de `docs/rules.md` (§5 et §7).

## 1. La règle

Le livret dit : on n'attaque pas la dernière île d'un joueur, « sauf si l'attaquant prouve qu'il peut
gagner la partie en réussissant la conquête ». Notre lecture, sans variante :

> On peut prendre la dernière île d'un joueur seulement si, juste après la conquête :
> 1. l'attaquant a le nombre de Métropoles de la victoire (2, ou 3 à 2 joueurs) ;
> 2. **et** la partie se termine forcément à la fin de ce cycle, quoi que fassent les joueurs qui
>    jouent encore, même avec des moyens infinis.

On prouve que la partie **se termine**, pas que l'attaquant gagne : si un autre joueur lui reprend une
Métropole et atteint lui-même le compte, la preuve tient (il gagne, ou le départage par les PO joue).
On n'élimine jamais un joueur sans avoir soi-même le compte au moment de la conquête.

**La règle est la même quel que soit le nombre de joueurs**, sans cas particulier à 2 joueurs :
seul T change, puisque c'est la condition de victoire du jeu. Aucune variante.

La preuve est **prudente** : le moteur applique les raisonnements de ce document. S'ils ne prouvent
pas la fin de partie, l'attaque est refusée, même si une analyse plus fine l'aurait permise
(exemple : le Cyclope acheté après la conquête grâce à la réduction d'un Temple pris). L'erreur va
toujours du côté « la partie continue ».

## 2. Vocabulaire

- **Conquête de dernière île** : un débarquement (Arès, Pégase, Chimère en Pégase) sur une île dont
  le propriétaire n'en a pas d'autre, quand il n'est pas l'attaquant. C'est la seule façon d'éliminer
  un joueur. Une Harpie qui retire la dernière troupe ou un combat où les deux camps s'annihilent ne
  prennent pas l'île.
- **Cité** : une Métropole. **T** : le nombre de la victoire (2, ou 3 à 2 joueurs).
- **Ordre restant R** : les tours d'action encore à jouer dans ce cycle, après celui de l'attaquant,
  dans l'ordre de `ActionsStarted` : (joueur, dieu). À 2 joueurs, un joueur peut y figurer deux fois.
- **En lice** : les joueurs qui ont au moins une île après la conquête. Un joueur éliminé ne peut plus
  reprendre d'île ce cycle : il n'a plus de troupes et n'en recrute nulle part. **n** : leur nombre.
- **État après conquête** : l'état où la dernière île est à l'attaquant, avec ses bâtiments. La
  vérification ne dépend ni des troupes qui restent après le combat ni des dés.

## 3. Pourquoi c'est vérifiable

Une Métropole n'est jamais détruite : le Géant ne la vise pas, et aucune autre carte ne la retire.
Elle ne change de main que par une **prise d'île**. Les nouvelles Métropoles (Athéna, `Build`,
Cyclope, conquête des 4 types) ne font qu'**augmenter** les comptes, donc rapprocher la fin.
Il suffit donc de prouver qu'**aucune suite de prises** par les joueurs de R ne laisse tout le monde
sous T à la fin du cycle. On ignore les Métropoles qui pourraient être créées : c'est prudent.

## 4. Condition préalable (P0)

L'attaquant compte dans l'état après conquête :
- ses Métropoles actuelles ;
- \+ 1 si l'île prise en a une ;
- \+ 1 si la conquête lui donne les 4 types de bâtiments (`arm_pending_metropolis` s'armerait),
  **à condition** qu'il ait une île sans Métropole pour la recevoir. Sinon les 4 bâtiments partent
  sans nouvelle Métropole (comme pour `Build`), et celle-là ne compte pas.

Si ce total est inférieur à T : refus, raison « il faut avoir N Métropoles après la conquête ».

C'est déjà un correctif de la 1.0.3 : la condition actuelle oublie le troisième point (Métropole
due après la conquête des 4 types, apparue en 1.0.1).

## 5. Le certificat de fin de partie

On l'évalue dans l'état après conquête, dans l'ordre suivant.

### 5.1 Raccourci des tiroirs

Soit M le nombre total de Métropoles après conquête (en comptant celle de P0), et n les joueurs en
lice. Si **M ≥ n·(T − 1) + 1**, quelqu'un a forcément T Métropoles à la fin du cycle, quelles que
soient les prises : la conquête est permise.
Ces exemples sont des conséquences de la formule, pas des cas à coder :
- 2 joueurs : n = 1, toujours vrai une fois P0 vérifié (il ne reste personne pour reprendre).
- 3 joueurs : n = 2, il suffit que l'autre joueur en lice ait une Métropole. Avec A 2 et B 1, si B
  en prend une à A, B en a 2 et gagne.
- 4 joueurs : M ≥ 4. 5 joueurs : M ≥ 5.

C'est ta « règle 0 », généralisée et exacte. Sinon, on passe aux menaces.

### 5.2 Créatures accessibles à un joueur X de R

Acc(X) est l'ensemble des créatures que X pourrait appeler pendant son tour, avec des moyens infinis :
- les créatures de la piste ;
- \+ toute la **défausse au tour de X**, Déf(X), si la Chimère est accessible : elle copie n'importe
  quelle carte de la défausse, Pégase compris s'il y est. Déf(X) est la défausse après conquête, plus
  le Polyphème dans les cas du §5.2.1 ;
- **toutes les créatures** si X est sur Zeus, ou si un tour de Zeus le précède dans R (n'importe quel
  joueur, même éliminé), **et que la piste n'est pas vide**. Avec assez d'or, la rotation trouve
  n'importe quelle carte : Pégase n'a pas de figurine, il est toujours dans la pioche, la défausse ou
  sur la piste, et la défausse est remélangée quand la pioche est vide. Une case vide ne se fait pas
  tourner (`empty_track_slot`, vérifié dans le moteur), et rien ne remplit la piste en cours de cycle.

Un tour d'Apollon ne permet pas d'appeler de créature.

#### 5.2.1 Un Polyphème du plateau qui revient dans la défausse

La défausse grossit pendant R : une figurine d'île (Minotaure, Méduse, Chiron, Polyphème) qui quitte le
plateau y retourne (`release_figurines`, `place_figurine`). Parmi les cartes qui servent à prendre une
île (Pégase, Sirène, Zéphyr, Polyphème), seul Polyphème a une figurine : c'est le seul cas à traiter.
Pégase, la Sirène et le Zéphyr ne sont jamais sur le plateau, donc toujours dans la pioche, la défausse
ou sur la piste.

Un Polyphème posé sur le plateau, au joueur Z, est dans Déf(X) pour le tour (X, dieu) de R si l'un de
ces deux cas se produit **au plus tard au tour de X**, c'est-à-dire avant son tour ou au début de
celui-ci :

1. **Libération** : un tour de Z dans R, avant celui de X ou ce tour-là s'il est à Z, libère ses
   figurines. Le moteur libère les figurines d'un joueur au premier tour de ce joueur dans le cycle
   (avec `Rules::figurines_until_first_turn = false` : à chacun de ses tours ; la vérification lit les
   règles de la partie). C'est déterministe une fois les offrandes finies : l'ordre R est connu. Si le
   premier tour de Z dans le cycle est déjà passé (avant ou pendant le tour de l'attaquant), ou s'il
   tombe après le tour de X, ce cas ne s'applique pas. X lui-même peut être Z : son Polyphème revient
   dans la défausse au début de son tour, et il le copie avec la Chimère.
2. **Annulation** : un tour (Y, dieu) de R, avant celui de X ou celui de X lui-même, permet à Y
   d'appeler une créature à figurine, c'est-à-dire que Acc(Y) contient le Minotaure, la Méduse, Chiron
   ou Polyphème. Y la pose sur l'île du Polyphème et les deux cartes partent à la défausse. Acc(Y) se
   calcule avec Déf(Y) : une figurine revenue plus tôt (cas 1) et copiée par la Chimère compte. Si la
   variante où deux figurines sur la même île restent toutes les deux est active, ce cas ne
   s'applique pas.

Si le Polyphème ne revient qu'après le tour de X, il ne compte pas pour X : la victoire garantie n'est
pas bloquée pour un retour trop tardif. Un Polyphème posé sur le plateau ne compte jamais comme un
blocage dans la preuve (§5.3).

#### 5.2.2 Monotonie le long de R

Acc(X) est l'ensemble des créatures que X peut appeler quand les joueurs d'avant lui jouent en sa
faveur, avec des moyens infinis. Ce n'est pas une hypothèse d'école, c'est le **scénario réel** contre
lequel la preuve protège :
- l'attaquant ne connaît pas l'or que les autres gardent caché : il doit le supposer suffisant pour
  tout ;
- les joueurs qui jouent encore n'ont qu'un objectif, ne pas perdre. Des joueurs rationnels, et les
  joueurs humains des vraies parties, **coopèrent au maximum** pour empêcher la fin de partie : un
  Zeus fera tourner la piste pour amener Pégase ou Polyphème au joueur qui peut reprendre une
  Métropole, plutôt que de les garder pour lui.

La preuve doit donc tenir contre cette coalition, la plus forte possible. Tout coup qu'elle permet est
un coup que les adversaires peuvent jouer, et une attaque n'est permise que si aucun ne l'empêche.

Si le tour de Y précède celui de X dans R, alors Acc(Y) ⊆ Acc(X) :
- la piste est prise dans l'état après conquête, la même pour tous ;
- Déf ne fait que grossir le long de R (§5.2.1) ;
- si Y est sur Zeus, ou suit un tour de Zeus, ce tour de Zeus précède aussi X. Toutes les créatures
  de la pioche sont accessibles à tous les joueurs qui jouent après un Zeus : il les amène sur la piste
  pour eux. Acc(X) contient donc déjà tout ce que Y peut atteindre.

Dans une suite de coups donnée, Y peut acheter une carte et la retirer à X ; la coalition choisit alors
la suite qui l'arrange, et la recherche du §5.4 les essaie toutes. L'inclusion garantit que la preuve
compte déjà, chez X, toute créature qu'un joueur d'avant peut atteindre : elle ne fait qu'ajouter des
menaces, donc elle ne peut jamais laisser passer une attaque à tort. C'est pour ça que le §5.3 ne
regarde que Acc(X) :
- un **Polyphème joué par Y** peut pousser les flottes de X, puisque le joueur qui le joue pousse les
  flottes de toutes les couleurs. Polyphème est dans Acc(Y), donc dans Acc(X), et X a déjà « toutes
  les îles » ;
- une **Sirène jouée par Y** ne convertit une flotte qu'au profit de Y.

Toute créature ajoutée plus tard dont l'accès dépend du joueur (carte personnelle, main) casserait
cette monotonie : il faudrait alors revoir le §5.3.

### 5.3 Ce qu'un joueur X peut prendre

Pour chaque tour (X, dieu) de R, en supposant que X **gagne tout combat** (on ignore les dés et
la limite de 8 troupes, c'est prudent), l'ensemble Prise(X) des îles qu'il peut prendre :
- **Pégase** : si Pégase ∈ Acc(X) et que X a des troupes sur une île, ou qu'il est sur Arès et
  possède une île pour en recruter. Prise(X) = toutes les îles qui ne sont pas à X.
- **Arès** : si X est sur Arès. Prise(X) = la fermeture suivante : on part des îles de X. Deux îles
  bordées par une même composante connexe de flottes de X se rejoignent, et une île prise devient un
  nouveau départ. Si Acc(X) contient la Sirène (une flotte isolée adverse devient à lui), le Zéphyr
  (10 pas de ses flottes) ou Polyphème (le joueur qui le joue pousse les flottes, les siennes
  comprises, où il veut) : **toutes les îles**, en version 1 (voir §9 pour affiner).
  Les composantes se calculent sur **les seules flottes de X**, dans l'état après conquête, comme
  `reachable_islands` : on ne retire pas de chemin pour le Kraken, le rivage d'un Polyphème, une
  Méduse ou des flottes adverses, qui peuvent bouger ou disparaître avant le tour de X. Ces blocages
  ne servent jamais à la preuve en version 1.
- Sinon (Poséidon ou Athéna sans Pégase, Apollon, joueur éliminé) : rien.

### 5.4 Recherche sur les Métropoles

On ne garde que les îles à Métropole. Un état de la recherche, c'est le propriétaire de chaque
Métropole. On parcourt R dans l'ordre. Au tour de X, on essaie **toutes les parties** de
Prise(X) ∩ {Métropoles qui ne sont pas à X} : chacune passe à X. À la fin de R, si un joueur a au
moins T Métropoles, la suite est « finie ».

**Le certificat est valide si toutes les suites sont finies.**

Coût : au plus 10 Métropoles et 4 tours restants.
En pratique, 2 à 6 Métropoles et 2^k parties par tour, avec une table des états déjà vus : quelques
microsecondes. Cette recherche couvre tes règles 1 à 5 sans les écrire une à une :

| Ta règle | Ce qui la fait tomber dans la recherche |
|---|---|
| 0 (un autre a 2 cités) | §5.1, et la recherche pour les cas sans raccourci (5 joueurs) |
| 1 (ni Pégase, ni Zeus, ni Arès après) | Prise(X) vide pour tout X : toutes les suites sont finies |
| 2 (nous sur Arès, personne d'autre n'a de soldats) | Pégase sans troupes : Prise vide |
| 3 (Zeus après, piste vide ou vidée) | piste vide : Acc(Zeus) sans rotation ; voir §6 pour la vider |
| 4 (Arès après, pas de chemin, ou il a déjà une cité) | fermeture des flottes ; sa prise le fait gagner, la suite est finie |
| 5 (Zeus et Arès) | les deux à la fois, avec Zeus avant Arès qui lui donne toutes les créatures |

## 6. L'obligation de vider la piste

Si le certificat échoue dans l'état après conquête, on le réessaie avec la **piste vide**. Les
créatures achetées partent à la défausse : la Chimère n'est plus sur la piste, et la rotation de Zeus
est impossible. S'il passe ainsi, la conquête est permise **avec l'obligation** d'acheter toutes les
créatures restantes, si l'attaquant peut les payer.

### 6.1 Coût

Après la conquête, l'attaquant a G PO, une fois payés le déplacement ou le Pégase de l'attaque.
Sa réserve de réduction D est celle que le moteur utilise déjà pour `BuyCreature` (`creature_cost`) :
Temples possédés (Métropoles comprises) − `turn.temple_discount_used`, au minimum 0. Le certificat
doit appeler **la même fonction** que l'achat, pas en recalculer une copie : si la règle des Temples
change, les deux restent d'accord. Les réductions sont interchangeables : aucun Temple n'a
d'identité, et le joueur n'a pas à choisir lequel sert. Pour les cases restantes, aux prix
p₁…pₖ :

    coût = Σ pᵢ − min(D, Σ (pᵢ − 1))

C'est exact, puisque chaque créature coûte au moins 1 PO. Si G < coût : refus, raison « il faut
pouvoir acheter les N créatures restantes (X PO) ».

Règles des Temples retenues pour la 1.0.4 (FAQ BoardGameGeek relue par l'auteur, déjà conformes
dans le moteur, voir §12) :
- **Un Temple capturé redonne sa réduction** au nouveau propriétaire, même s'il a déjà servi ce
  cycle : les Temples de l'île prise s'ajoutent à D. C'est ce qui peut rendre l'obligation payable
  « grâce à la conquête ».
- **Un Temple utilisé puis converti en Métropole ne la redonne pas** : la Métropole compte comme un
  Temple, D ne change pas, et `temple_discount_used` n'est pas remis à zéro.
- Une Métropole posée sur un Temple qui n'est pas un des 4 bâtiments retirés fait perdre ce Temple :
  D baisse de 1. Avec la réserve sans identité, c'est vrai même si ce Temple avait déjà servi. C'est
  prudent pour la preuve, et c'est le comportement actuel de l'achat.

### 6.2 L'état forcé

- Le moteur arme `State::pending_clear_track = attaquant` quand la conquête a lieu, c'est-à-dire à la
  fin du combat gagné ou au débarquement sans combat. Si le combat est perdu, rien n'est armé :
  personne n'est éliminé.
- S'il est armé, seuls sont acceptés de ce joueur : `BuyCreature` (n'importe quelle case) et
  `FoundMetropolis` si `pending_metropolis` est aussi armé (elle passe en premier, comme aujourd'hui).
  `EndTurn` et le reste sont refusés (`clear_track_pending`). Il est désarmé quand la piste est vide.
- La vue envoie `pending_clear_track` comme `pending_metropolis` : le champ est toujours présent, à 0
  par défaut. À ajouter des deux côtés, dans `docs/protocol.md` et dans un test (règle du dépôt).

### 6.3 Achat sans effet

On achète ces créatures pour les retirer de la piste, pas pour s'en servir. Il faut qu'un effet
« vide » soit accepté pour chaque créature. Je propose de l'accepter **toujours**, pas seulement dans
l'état forcé : acheter une carte pour la refuser aux autres est un coup légitime. À vérifier une à
une dans `engine.cpp` :

| Créature | Effet vide |
|---|---|
| Pégase | 0 troupe déplacée |
| Harpie, Géant, Pan, Dryade, Griffon, Sirène | pas de cible |
| Zéphyr | 0 pas |
| Sphinx | rien vendu |
| Les Grées | rien à choisir (elle rapporte de l'or, ce qui ne gêne pas) |
| Chimère | copier une carte de la défausse avec son effet vide, ou rien si la défausse est vide |
| Cyclope | pas de bâtiment changé |
| Kraken | posé sur une case de mer libre de flottes (il faut une case, pas de vide possible) |
| Minotaure, Méduse, Chiron | posés sur une île au choix (l'effet est inoffensif) |
| Polyphème | posé sur une île au choix ; les poussées restent celles du joueur |

Le Kraken et Polyphème modifient le plateau. Leur coup est revérifié par l'invariant du §7 (une
poussée de Polyphème qui ouvrirait un chemin à Arès serait refusée).

## 7. Invariant pour le reste du tour de l'attaquant

Après une conquête de dernière île, **chaque action suivante de l'attaquant dans ce tour** n'est
acceptée que si P0 et le certificat (avec l'obligation éventuelle, toujours payable) tiennent encore
dans l'état obtenu. C'est le moteur qui l'applique, pas un cas par cas. Ça couvre :
- **Zeus qui fait tourner la piste après la conquête** : il pourrait ramener Pégase. L'action est
  refusée si elle casse la preuve.
- **Polyphème** : une poussée qui rapproche les flottes d'Arès de nos Métropoles est refusée.
- **La Métropole due, posée sur un Temple** : elle peut faire baisser la réserve D. Seules les poses
  qui gardent l'obligation payable sont acceptées. À la conquête, l'attaque est permise s'il existe au
  moins une pose valable. Le client n'affiche que les poses que le serveur accepte, comme il le fait
  pour les coups légaux.
- **Une seconde conquête de dernière île dans le même tour** : même vérification, sur l'état courant.

`legal_actions` doit appliquer le même filtre, pour que les bots et le client ne proposent pas de coup
refusé.

## 8. Refus expliqués

Le code d'erreur reste `last_island`. La raison dit pourquoi, en français, avec la première suite de
prises trouvée par la recherche :
- « il faut avoir 2 Métropoles après la conquête (tu en aurais 1) » ;
- « Arès (bleu) peut reprendre ta Métropole de l'île 4 » / « Pégase reste accessible à vert, qui a des
  troupes » / « Zeus (rouge) peut faire tourner la piste » ;
- « il faut pouvoir acheter les 2 créatures restantes (5 PO, tu en as 3) ».

## 9. Raffinements possibles (chacun ne fait qu'autoriser plus d'attaques)

À ne faire que si on rencontre le cas en partie. La version 1 reste juste sans eux.
- **Zéphyr, Sirène, Polyphème** : calculer les chemins réellement ouverts au lieu de « toutes les
  îles » (10 pas de flottes, une flotte isolée convertie, poussées de Polyphème) : ta règle 4 (a).
- **Défense sans dés** : ta règle 2 étendue. Une Métropole que X ne peut pas prendre même avec les
  pires dés (X tire 3, nous 0 ; faces `0,1,1,2,2,3`), en comptant les Forteresses, le Minotaure et
  toutes les troupes que X peut amener : par Arès toutes celles de sa composante, par Pégase son plus
  gros groupe. S'il reste 2 créatures et que Zeus joue encore, compter **deux** Pégase (Chimère, ou
  rotation de tout le paquet) : les deux plus gros groupes de chaque joueur. Le contre est d'acheter
  Pégase ou l'autre carte grâce à la réduction d'un Temple pris, même mécanique qu'au §6.
- **Chiron ou Polyphème sur nos Métropoles** : ils bloquent Pégase ou l'accostage. Mais une autre
  figurine posée sur la même île les annule, donc il faut aussi que plus aucune créature à figurine
  ne soit accessible aux menaçants.
- **Méduse** sur l'île de départ d'un menaçant, **Kraken** qui barre une mer d'une chaîne.
- **Limite de 8 troupes** et 4 recrutements par tour d'Arès.

## 10. Joueur éliminé

Il n'a plus d'île mais garde ses tours restants du cycle : ses mises sont payées. La preuve garantit
que la partie s'arrête à la fin du cycle.
- Apollon sans île : c'est ce qui a bloqué salle42 au dernier tour. Déjà corrigé pour la 1.0.4, rien
  à ajouter ici.
- Les autres dieux : `EndTurn` seul suffit. Il peut encore acheter des créatures (c'est pour ça qu'un
  Zeus éliminé compte comme fournisseur au §5.2).

## 11. Tests

Catch2, dans `core/tests` :
1. **P0** : A a 1 Métropole, la cible n'en a pas : refus. Même cas avec une conquête qui complète
   les 4 types et une île libre pour la Métropole : permis. Sans île libre : refus.
2. **Tiroirs** : à 3 joueurs, A 2 et B 1 : permis, même avec Arès et Pégase pour B. A 2 et B 0, avec
   Pégase accessible à B (qui a des troupes) : refus.
3. **Règle 1** : piste sans Pégase ni Chimère, ni Zeus ni Arès dans R : permis.
4. **Chimère** : Chimère sur la piste, Pégase dans la défausse, B (Poséidon, troupes) après : refus.
   Pégase dans la pioche, pas dans la défausse : permis.
5. **Zeus** : Zeus après, piste non vide, Zeus a des troupes : refus. Zeus sans troupes : permis. Zeus
   avant un Arès : Arès a toutes les créatures, donc Zéphyr : refus si Arès a des flottes.
6. **Obligation** : même position que 5, avec assez d'or pour vider la piste : permis. Puis
   `EndTurn` refusé tant que la piste n'est pas vide, et `ReplaceCreature` refusé. Avec un PO de moins
   que le coût : refus. Avec un Temple sur l'île prise qui fait juste la différence : permis.
7. **Arès** : chaîne de flottes de X vers une de nos Métropoles : refus ; chaîne coupée : permis ; X a
   déjà une Métropole (sa prise le fait gagner) : permis.
8. **5 joueurs** : deux menaçants en série qui se reprennent les Métropoles et finissent à 1-1-1-1 :
   refus. Même position où le second en a déjà une : permis.
9. **Métropole due sur un Temple** : seules les poses qui gardent l'obligation payable sont acceptées.
10. **Joueur éliminé sur Apollon** : son `EndTurn` est accepté et le cycle se termine sur la victoire.
11. **salle42** (`nn/data/logs/salle42-1.0.3.jsonl`, non versionné à cause des pseudos : en tirer
    une position anonyme) :
    - seq 237 : violet a 1 Métropole, Pégase vers l'île 11 de jaune : **refus** (P0) ;
    - seq 240 : violet a 2 Métropoles (Satyre), même Pégase. R = [vert Poséidon, jaune Apollon], piste
      vide (les Grées, Pan, Pégase achetés) : Prise vide pour tous, **permis** sans obligation ;
    - après le cycle 9 : la partie se termine, violet gagne.
12. **Polyphème du plateau** (§5.2.1). À 3 joueurs, A prend la dernière île de B avec Pégase et a
    2 Métropoles ; R = [Z Apollon, X Arès] ; la Chimère est sur la piste, sans Pégase, Sirène, Zéphyr
    ni Polyphème ailleurs ; les flottes de X n'atteignent aucune Métropole de A ; un Polyphème de Z,
    posé au cycle précédent, est sur le plateau.
    - Libération : le premier tour de Z dans le cycle est dans R, avant X : **refus**. Même position
      où le Polyphème a été posé par Z pendant ce cycle, à un tour avant l'attaquant (son premier
      tour est passé, il reste jusqu'au cycle suivant) : **permis**. R = [X Arès, Z Apollon]
      (retour après le tour de X) : **permis**.
    - Le Polyphème est à X : il revient au début du tour de X : **refus**.
    - Annulation : le Polyphème posé ce cycle (cas « permis » ci-dessus), mais un Minotaure est sur
      la piste : **refus** (X ou un joueur avant
      lui annule le Polyphème). Le même Minotaure, avec la variante où les deux figurines restent :
      **permis**.
    - Monotonie : Polyphème sur la piste, Y sur Poséidon avant X : **refus**, par Acc(X) seul.

Côté bots (ma session), une **réfutation par recherche** : dans l'auto-jeu, chaque fois qu'une
conquête de dernière île est permise, les bots cherchent pour les joueurs restants une suite qui
empêche la fin de partie. Un succès est un trou dans la preuve, que je signale avec la position.

## 12. Changements de règles 1.0.3 et 1.0.4 qui touchent la preuve

Points relevés par la session « Assets IA et captures Iraklia », à la demande de l'utilisateur.
Les décisions finales sont celles de l'utilisateur, codées sur `dev`.
- **Temples** : voir §6.1. **Décision de l'utilisateur : pas de variante sur le prix des
  créatures**, une seule règle de réduction pour tous les nombres de joueurs : **une fois par Temple
  et par cycle** (livret), comme les Prêtres. À 2 joueurs, un même Temple ne réduit donc pas les
  achats des deux dieux du cycle : sa réduction sert une seule fois. C'est un changement du moteur
  (qui la remettait à zéro à chaque tour d'action) : le compteur `temple_discount_used` passe de
  `TurnState` au joueur et se remet à zéro au début du cycle. Les règles d'avant (préréglages
  1.0.0 à 1.0.3) se rejouent avec l'ancien comportement, comme pour les figurines. La preuve passe par
  `creature_cost` (§6.1) et suit d'elle-même.
  **Compteur décidé par l'utilisateur**, par joueur : x réductions utilisées ce cycle, y Temples
  possédés (Métropoles comprises), réductions disponibles = max(y − x, 0).
  - utiliser une réduction : x + 1 ;
  - prendre un Temple : y + 1 (recharge) ;
  - perdre un Temple : y − 1 **et** x = max(x − 1, 0). On suppose que le Temple perdu était un de
    ceux déjà utilisés : les réductions restantes ne bougent pas.
  - conversion en Métropole (4 bâtiments) : le Temple retiré est remplacé par la Métropole, y et x
    ne changent pas, donc pas de recharge. La règle « perdre un Temple » ne s'applique **pas** ici,
    sinon la conversion rechargerait.
  - début de cycle : x = 0.

  Conséquences : un joueur qui a 2 Temples, en utilise un et perd l'autre garde 1 réduction. À 2
  joueurs, un Temple pris puis repris redonne sa réduction à chaque nouveau propriétaire, l'ancien
  compris. Perdre un Temple ne fait jamais gagner de réduction (y − x reste égal tant que x > 0).

  Décidé aussi par l'utilisateur, tout compte « comme si on se le faisait piquer » :
  - Temple **détruit par le Géant**, **écrasé** par la pose d'une Métropole (emplacements 1 et 2),
    ou **transformé par le Cyclope** en un autre bâtiment : règle de perte (y − 1, x = max(x − 1, 0)).
  - Bâtiment **transformé en Temple par le Cyclope** : comme une construction de Temple, y + 1.
  - Seule exception, la conversion des 4 bâtiments en Métropole (`Build`, Cyclope ou conquête des 4
    types) : ni perte ni gain, comme ci-dessus.
- **Figurines d'île** (`Rules::figurines_until_first_turn`) : une figurine reste jusqu'au premier
  tour de son propriétaire au cycle **suivant**. Celle que l'attaquant pose pendant son tour reste
  donc jusqu'à la fin du cycle, ce qui rend utile le raffinement « Chiron ou Polyphème sur nos
  Métropoles » (§9). Il reste soumis à l'annulation par une autre figurine.
- **Polyphème** (`Rules::polyphemus_blocks_passage`, par défaut) : on ne traverse plus son rivage,
  ni avec Poséidon ni avec le Zéphyr. Pas d'effet sur la version 1 (les chemins d'Arès y sont ceux des
  flottes en place). Le raffinement « vrais chemins du Zéphyr » (§9) devra en tenir compte, ainsi que
  de la variante désactivée dans les préréglages 1.0.0 et 1.0.2.
- **Zéphyr** (10 pas d'une case, une bataille seulement au dernier pas) : la version 1 suppose
  qu'il ouvre tous les chemins à Arès, donc rien à changer. Pour l'effet vide du §6.3, « 0 pas » doit
  être accepté par le nouveau format de `SylphEffect`.
- **Mises sans plafond** (1.0.3) : sans effet sur la preuve, qui ne regarde que le cycle en cours,
  après les offrandes.

La preuve ne dépend pas du préréglage, à une exception près : la vérification doit lire les règles
de la partie (`Rules`), pas des constantes, pour les raffinements qui en dépendent (Polyphème,
figurines).

## 13. À mettre à jour

- `docs/rules.md` §5 « Dernière île » : renvoyer à ce document, et §7 : remplacer le point ouvert
  par la décision (lecture « la partie se termine », pas de variante).
- `docs/protocol.md` : `pending_clear_track` dans la vue.
- Client : bandeau « achète les créatures restantes », affichage de la raison de refus.
- Bots : `state_from_view` lit `pending_clear_track` ; `legal_actions` filtre déjà les coups.
