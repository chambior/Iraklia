# Sons d'Iraklia (1.0.6)

## Dans le code (14/12/2026)

- **Catalogue et règles** : `client/src/sound_plan.hpp`, logique pure testée par `client/tests/sound_tests.cpp`.
  Chaque son a un identifiant, une catégorie, un volume de départ, une variation de hauteur et un nombre de
  variantes tirées au hasard (pièces 3, dés 2, cartes 4). `event_sounds` dit quels sons joue chaque
  événement du serveur.
- **Lecture** : `client/src/audio.cpp` (module audio de SFML). Les sons d'un même lot d'événements
  s'enchaînent : chacun après la fin du précédent (« les pièces, puis la troupe »), les rafales au pas.
- **Vrais sons** (session « Sons dans Iraklia », 14/12/2026) : `client/assets/sounds/*.ogg`, sous leurs
  noms d'origine ; `client/assets/sounds/sounds.json` dit quels fichiers joue chaque identifiant et avec
  quel aléatoire (hauteur en ± demi-tons, volume de 0 à −2,5 dB, pas deux fois la même variante) ;
  `"files": []` rend un son muet (cri du Griffon et du Kraken, mort du Minotaure, rocher de Polyphème).
  Provenance et licences : `client/assets/sounds/CREDITS.md` (CC0, MIT pour MuseScore_General).
- **Sons Gameboy** (décision de l'utilisateur, 14/12/2026) : les premiers sons, synthétiques
  (`tools/make_placeholder_sounds.py`, qui lit le catalogue), gardés à long terme dans
  `client/assets/sounds/gameboy/`. Case « Sons Gameboy » du menu F1 › Son pour tout le jeu ; sans elle, ils
  remplacent les vrais sons qui manquent.
- **Survol** : le son du survol des boutons démarre à 5 % de volume (son curseur et sa case dans F1 › Son).
- **Rétablir les réglages par défaut** (bouton en bas de F1 › Son) : volumes, sons actifs ou coupés et sons
  Gameboy comme au premier lancement.
- **Réglages par son** (F1 › Son) : chaque son a sa case (actif ou coupé), son volume et un bouton d'écoute,
  rangés par catégorie et sous-catégorie. **Coupés par défaut** (retour de l'utilisateur après une partie,
  « trop de sons ») : les signatures des dieux, le prêtre et le philosophe ; à l'achat, seulement les pièces.
  Le pion délogé aussi (« ne sert à rien »).
- **Ordre** : les sons d'un lot d'événements s'enchaînent, et un lot ne commence qu'après le départ du dernier
  son du lot précédent (avant, une mise à jour arrivée pendant une rafale jouait ses sons tout de suite,
  avant la fin de la précédente). Les sons des boutons partent tout de suite.
- **Les sons suivent l'action, l'affichage suit les sons** (demande de l'utilisateur, 14/12/2026) : un combat
  fait entendre le déplacement, puis à chaque assaut les dés et ensuite le choc (coques brisées, boucliers) ;
  le jet et le résultat de l'assaut ne s'affichent qu'avec le choc, et la retraite n'est proposée qu'après.
  Les sons qui montrent un résultat (`Cue::reveal` : unité qui apparaît, bâtiment, choc, cri de créature...)
  règlent le plateau et la piste : ils gardent l'état d'avant jusqu'au départ du dernier de ces sons (le
  serveur n'envoie que l'état final ; les commandes, elles, suivent l'état réel).
- **Animations calées sur leurs sons** : le remélange des cartes part avec le premier son de carte, la zone
  d'un combat s'allume avec les dés, la carte d'une créature appelée avec son cri (la Chimère se déchire
  avec le cri de la créature rejouée), et les toasts d'une action (récit d'un achat...) arrivent avec son
  résultat, pas avant.
- **Déplacements progressifs** (demande de l'utilisateur, 14/12/2026) : une flotte glisse case par case le long
  du chemin donné par le serveur (`FleetsMoved.path`, 0,3 s par case), une troupe passe en arc d'île en île
  (0,8 s) ; elles quittent leur case de départ et restent à l'arrivée jusqu'au résultat. La suite du lot (dés
  d'un combat...) attend leur arrivée : les séries de combats se lisent.
- **Catégories et volumes** (menu F1 › Son, gardés dans les préférences) : général, Interface,
  Notifications, Jeu, Toasts (coupés par défaut).
- **Pièces** : un tintement par pièce (`piece_1`, ±1 demi-ton). **Rafales** (pièces et remélange) : un son
  tous les 100 ms jusqu'à 10, puis un écart qui descend linéairement à 66 ms à 30 sons, 66 ms au-delà (la
  rafale dépasse alors 2 s) ; les pics des fichiers sont recalés (pièce à 50 ms, cartes à 68 ms).
- **Achats** : les pièces (1 à 4), puis le son de ce qui apparaît. **Remélange** : le son d'une carte
  (6 glissements, jamais deux fois le même d'affilée) une fois par carte. **Défausse** : une carte posée
  par carte, toutes les 180 ms. **Chimère** : son cri, puis celui de la créature rejouée.
- **Fin des enchères** : dieu par dieu, dans l'ordre de la piste, les pièces de chaque offrande sautent
  du pion, montent en ralentissant, grossissent et s'effacent, chacune avec son tintement (2 s au plus
  par joueur). Affichage seulement : le serveur a déjà retiré l'or. Le voile et le son « c'est à vous »
  viennent après.
- **Tours** : signature du dieu au début de son tour (une fois pour plusieurs joueurs d'Apollon),
  « c'est à vous », puis un seul rappel après 20 s sans clic ni touche, qui joue une fois sur 100
  `turn_reminder_special` (l'enregistrement de l'utilisateur).
- **Qui entend quoi** : tout le monde entend tout, sauf les revenus du début de cycle (les siens).
- **Navigateur** : le même `audio.cpp`, sur `client/web/sfml/Audio.cpp` (sf::SoundBuffer et sf::Sound
  au-dessus de Web Audio, WAV et OGG Vorbis, décodés au chargement) ; aucun son avant le premier clic ou la première touche.

## Décisions (document de travail de la session des sons)

Dernière mise à jour : 13 décembre 2026, 20h45.

### Où on en est (20h45)

Toute la liste a une direction artistique. Les 17 créatures, les figurines qui s'annulent, le prêtre, le philosophe et tous les ajouts sont faits.

Prochaine étape : la présélection de 3 ou 4 candidats en CC0 par son, pour que tu écoutes tout et tranches à l'oreille. Restent à trancher à l'écoute : le son du délogement, la carte remplacée sur Zeus, le pion de bois face au son d'échecs, et la variante « entraînement » des troupes.

Statuts : **Décidé** (validé par toi), **Proposé** (idée de Claude, pas encore validée), **À définir** (dans la liste, direction pas encore discutée).

### Méthode

1. On décide la direction artistique son par son.
2. Ensuite seulement, présélection de 3 ou 4 candidats par son, triés sur titre, description, mots-clés, durée, licence et popularité (Claude ne peut pas écouter).
3. Tu écoutes tout chez toi et tu tranches à l'oreille.

### Sources

- Kenney : packs d'interface et de jeu, tout en CC0.
- Freesound : très large, licences mélangées, filtrer sur CC0.
- OpenGameArt : filtrer sur CC0.
- Sonniss (packs GDC) : qualité pro, libre de redevance, mais licence propre, pas du CC0.

Licence visée : CC0, pour n'avoir aucune attribution à gérer.

### Direction générale

- Proposé : matières de jeu de plateau (bois, pierre, bronze, pièces, mer), et la lyre réservée aux notifications.
- Envisagé par toi : des curseurs de volume dans le jeu, pour que chaque joueur ajuste les volumes s'il le veut. Les volumes relatifs choisis ici sont donc des valeurs de départ, à ajuster à l'usage. Proposé : au moins un curseur séparé pour les sons d'interface.
- Rappel technique : le client web demande une partie audio de SFML à écrire, donc prévenir la session web avant.

### Interface

| Son | Statut | Direction |
|---|---|---|
| Survol d'un bouton | Décidé sur le principe, matière à tester | Très léger. Proposé : très court et très bas, type frottement de pierre, seulement sur les vrais boutons (pas le plateau), avec un délai minimal entre deux déclenchements. |
| Clic sur un bouton | Décidé sur le principe, matière à tester | Plus marqué que le survol. Proposé : un pion de bois qu'on pose. |
| Refus (action impossible) | Décidé | Pas de buzzer. Un son qui part de l'aigu et descend vers le grave, comme une fausse note : une corde pincée qui se désaccorde, une lyre qui rate sa note. Court (environ un tiers de seconde), pas trop fort car fréquent. Proposé : garder une petite corne qui retombe pour un cas plus rare et plus marqué. |
| Apparition d'un toast | Décidé, désactivé par défaut | Presque neutre : petit froissement de parchemin qu'on déroule, très bref. Tu n'es pas sûr que les toasts doivent faire du bruit : le son des toasts (apparition et fermeture) est donc désactivé par défaut, activable dans les options. |
| Fermeture d'un toast (clic droit) | Décidé, désactivé par défaut | Le même parchemin, mais qu'on enroule, encore plus discret. Raison du désactivé par défaut : un toast accompagne toujours un événement qui a déjà son propre son. |
| Ouverture et fermeture de l'historique | Décidé | Traité comme n'importe quel bouton : les sons d'interface de base (survol et clic). Le livre qu'on ouvre et qu'on referme, avec un bruissement de pages, reste une idée en réserve. |
| Connexion et déconnexion d'un joueur | Décidé | Une porte de bois qui s'ouvre à l'arrivée, et la même qui se referme au départ. (Affichage associé : voir `decisions-1.0.5.md`.) |
| Début de partie | Décidé | Quand la partie démarre : un court thème d'ouverture, quelques notes de cithare et de cuivres, comme un rideau qui se lève. |

### Signaux de tour

Règle : deux signaux au maximum, jamais plus.

| Son | Statut | Direction |
|---|---|---|
| « C'est à vous » (début du tour) | Décidé | Discret, pas insupportable : deux ou trois notes de lyre montantes et douces. |
| Rappel après 20 secondes d'inactivité | Décidé | Plus insistant, on doit bien l'entendre : un seul coup de grosse cloche en bronze, grave, qui résonne. |

Clin d'œil, décidé : sur le rappel après 20 secondes d'inactivité (pas sur le premier signal), 1 % de chance d'entendre à la place un enregistrement de ta voix qui dit « À toi de jouer, bouge tes fesses ! ». Enregistrement à faire par toi.

### Enchères et or

| Son | Statut | Direction |
|---|---|---|
| Pièces dépensées sur un dieu (enchères) | Décidé | Un « cling cling cling » dont la longueur dépend du nombre de pièces. Beaucoup de pièces = un énorme cling, et c'est le but : si quelqu'un dépense 25 pièces, tout le monde doit entendre les 25 pièces partir. |
| Moment où on entend les pièces des enchères | Décidé | Pas au moment du pari. À la fin de la phase d'enchères, une courte phase d'animation : dieu par dieu, dans l'ordre des dieux, on entend les pièces de chaque joueur se dépenser, deux secondes au maximum par joueur. Tout le monde entend tout. C'est une petite interruption assumée entre les enchères et les tours des dieux. |
| Exactitude du jeu | À respecter | Les pièces doivent réellement quitter les joueurs dès la fin des enchères (important par exemple pour le Griffon, qui vole de l'or). Proposé : l'or est retiré tout de suite dans l'état du jeu, et la phase d'animation n'est que de l'affichage et du son. |
| Pièces gagnées | Décidé | Même principe, proportionnel au nombre de pièces gagnées. |
| Technique du cling | Proposé | Trois ou quatre sons de pièce isolés, rejoués en rafale avec de légères variations de hauteur, en accélérant sur les gros montants pour ne pas dépasser deux secondes. |
| Entendre les pièces des autres joueurs | Décidé | Oui, tout le monde entend les pièces de tous, grâce à la phase d'animation de fin d'enchères. Même volume pour tout le monde : les sons arrivent un par un, dieu par dieu, et tous les joueurs regardent la même animation. |
| Pièces dépensées hors enchères (achats) | Décidé | Deux sons à la suite : d'abord les pièces, puis le son de ce qui apparaît (troupe, bateau, etc.). Ces achats coûtent une, deux, trois ou quatre pièces, jamais plus, donc le son de pièces reste court. Il varie quand même selon le nombre de pièces, et garde un peu d'aléatoire (éventuellement des versions préenregistrées pour 1 à 4 pièces, mais pas toujours identiques). |
| Qui entend quoi pendant le tour d'un joueur | Décidé | Les autres joueurs entendent tout, les pièces et le son principal, pour les achats comme pour les déplacements : pendant le tour de quelqu'un, ils n'ont rien d'autre à faire qu'écouter les sons et regarder les animations. |
| Achats : volume des pièces | Décidé | Même volume que le son de ce qui apparaît : les deux sons se suivent, ils ne se superposent pas. |
| Achat d'une créature | Décidé | Comme les autres achats : d'abord les pièces (« gling gling gling »), puis le son de la créature. Reste proposé : pas de son de carte en plus. |
| Poser son pion sur un dieu | Décidé, à confirmer à l'écoute | Un pion de bois posé sur la piste, net et court. Solution de repli si c'est moins bien : le son classique d'un coup joué aux échecs. |
| Être délogé d'un dieu | À trancher à l'écoute | Dans le jeu, personne n'est bousculé : l'autre pose son pion devant, puis on reprend le sien pour le rejouer ailleurs. Chercher les deux : le même son que le pion posé, et une variante distincte (petit choc suivi d'un glissement). |

### Animation des pièces, à faire en même temps que ces sons

Décidé, au moins pour la phase d'enchères :

- Des pièces sautent du pion du joueur posé sur le dieu.
- Elles montent vite, puis le mouvement ralentit vers le haut.
- Elles disparaissent en fondu pendant la montée, en grossissant un peu, comme si on les dépensait.
- Chaque pièce est synchronisée avec un son de pièce.

### Cartes et créatures

| Son | Statut | Direction |
|---|---|---|
| Mélange des cartes | Décidé | Un vrai bruit de paquet de cartes qu'on bat, court, moins d'une seconde. |
| Carte jouée | Retiré | C'était en fait la rotation des cartes, couverte par la ligne suivante. |
| Défausse des cartes créatures | Décidé | Quand les créatures achetées au tour d'avant partent à la défausse, au moment où leur acheteur joue son tour suivant : une carte lancée sur un tas, un petit glissement sec, plus discret que la pioche. Un son par carte, enchaîné rapidement s'il y en a plusieurs. |
| Carte remplacée sur Zeus | Décidé sur l'idée, à comparer à l'écoute | Une carte qu'on fait glisser et qu'on retourne sur la table : un frottement suivi d'un petit claquement. Chercher aussi des sons de pioche de carte tout faits, pour comparer. |
| Créatures | Décidé sur le principe | Un son entendu par tout le monde. Idéalement un par créature ; au minimum un par type : méchante, séductrice, utile. |

### Sons d'action des créatures

Décidé : le cri d'une créature se joue au moment où on confirme son achat. Pour les créatures à usage unique, cela suffit. Certaines créatures ont en plus besoin d'un son pour leurs actions.

Précision de ta part : le besoin d'un son d'action ne dépend pas du fait que la créature soit une figurine ou non, c'est à voir créature par créature.

À ajouter, décidé : quand deux figurines s'annulent l'une l'autre, un choc sourd, comme deux forces qui se heurtent, suivi d'un souffle qui retombe dans le silence.

Liste des 17 créatures, donnée de mémoire d'après Cyclades, à vérifier dans le code d'Iraklia :

| Créature | Genre | Son d'action | Statut |
|---|---|---|---|
| Griffon | Usage unique | Des bruits de pièces pour l'or volé. | Décidé |
| Kraken | Figurine | Déplacement sans manger personne : des bruits de bateau. Quand il mange des bateaux : un bruit de gros monstre. | Décidé |
| Minotaure | Figurine | Un beuglement de taureau. Rejoué au début d'une bataille où le Minotaure est présent, et encore s'il est tué. Proposé pour sa mort : une variante, un beuglement qui s'étrangle et retombe. | Décidé |
| Chiron | Figurine | Un galop de sabots qui s'arrête net, suivi d'une corde d'arc qui vibre (le centaure archer qui protège son île). | Décidé |
| Méduse | Figurine | Plusieurs sifflements de serpents superposés. Pas de son d'action : elle interdit simplement le mouvement, les troupes ne peuvent même pas essayer de quitter son île. | Décidé |
| Polyphème | Figurine | À l'achat : un grognement de géant, grave et caverneux. Quand il repousse les flottes autour de son île : un gros rocher qui tombe dans l'eau. Contrainte : il doit se distinguer clairement à l'oreille du Géant et du Cyclope. Détails à affiner plus tard. | Décidé sur l'idée |
| Sirène | Usage unique | Un chant de femme : une courte vocalise envoûtante sur fond de vagues. C'est la « créature séductrice ». | Décidé |
| Pégase | Usage unique | Un hennissement suivi de grands battements d'ailes qui s'éloignent (il transporte des troupes d'une île à une autre). | Décidé |
| Géant | Usage unique | Des pas très lourds, puis un fracas de pierre qui s'écroule (il détruit un bâtiment). Pas de voix, pour le distinguer de Polyphème. | Décidé |
| Chimère | Usage unique | Un rugissement de lion mêlé d'un sifflement de serpent, deux bêtes en une. | Décidé |
| Cyclope | Usage unique | Un forgeron : un marteau sur l'enclume (il transforme un bâtiment). Pas de voix non plus. | Décidé |
| Sphinx | Usage unique | Un souffle grave et mystérieux, comme une énigme murmurée dans le désert, puis le tintement des pièces gagnées (il vend des unités contre de l'or). | Décidé |
| Zéphyr (Sylphe en VO) | Usage unique | Il déplace des bateaux, tous d'un seul coup : un seul son pour tout le déplacement, un léger souffle de vent plus un bruit de vagues, puisque des bateaux bougent. Bien plus aérien que Pégase. | Décidé |
| Harpie | Usage unique | Un cri d'oiseau de proie, strident et agressif, avec un battement d'ailes sec (elle détruit une troupe adverse). C'est la « créature méchante ». | Décidé |
| Grées (Moires dans ma liste, à vérifier) | Usage unique | Les trois vieilles sœurs grises qui se partagent un seul œil et une seule dent. Son décidé : trois voix de vieilles femmes qui ricanent et chuchotent en se coupant la parole, puis les pièces. Peut-être difficile à trouver tel quel ; repli : superposer trois ricanements séparés. Action décidée : elles font regagner son revenu, donc le même son que les revenus, une rafale de pièces proportionnelle au montant. Piste du fil coupé et du rouet abandonnée (c'étaient les Moires, et ce son serait dur à trouver). | Décidé |
| Satyre | Usage unique | Quelques notes de flûte de Pan espiègles ; un petit rire de bouc en plus si on en trouve un, sinon les notes seules suffisent. Piste de ton côté : jouer toi-même un court morceau de flûte de Pan dans MuseScore ou un synthétiseur. (De mémoire, il vole un philosophe à un adversaire, à vérifier.) | Décidé |
| Dryade | Usage unique | Un bruissement de feuillage avec un craquement de bois vivant, comme un arbre qui s'éveille. (De mémoire, elle vole un prêtre, à vérifier.) | Décidé |

### Plateau

| Son | Statut | Direction |
|---|---|---|
| Troupes : apparition | Décidé pour l'instant, petite réserve | Un bref appel de corne, comme une levée de soldats. Réserve de ta part : à cette époque, c'est plutôt de l'entraînement. On garde, tu trancheras plus tard si ça ne va pas. Variantes « entraînement » en réserve : (1) ton idée : un chœur masculin assez grave qui chante trois notes, en clin d'œil au début du refrain de « Comme un homme » dans Mulan, qui fonctionne aussi sans connaître la référence ; point de droits à vérifier avant de publier, et il faudrait l'enregistrer ou le générer nous-mêmes, pas reprendre un extrait du film. Méthode retenue : partir d'un son de base de chœur masculin (plutôt une syllabe scandée à l'attaque franche, pour faire militaire et pas religieux), le décliner en trois notes en changeant la hauteur, sans dépasser trois ou quatre demi-tons d'écart, et superposer deux ou trois copies légèrement désaccordées pour épaissir ; Audacity suffit. C'est toi qui fournis les bonnes notes. Autre piste de ton côté : un chœur de synthétiseur, par exemple dans MuseScore ; (2) proposé : des armes en bois qui s'entrechoquent. |
| Troupes : déplacement (pacifique) | Décidé | Un bref son d'armée qui marche. |
| Troupes : combat | Décidé | Choc de boucliers et de lances, avec quelques cris. |
| Bateaux : apparition | Décidé | Une voile qui claque en se déployant. |
| Bateaux : déplacement (pacifique) | Décidé | Juste un son de vague. |
| Bateaux : combat | Décidé | Craquement de coque éperonnée et grosse éclaboussure. |
| Métropole | Décidé | Un chœur aigu et lumineux, qui chante des louanges, dans l'esprit du son des merveilles de Civilization 5. Un son libre de droits dans cet esprit, pas celui du jeu. |
| Construction d'un bâtiment | Décidé | Un marteau sur la pierre. |
| Lancer de dés | Décidé | Des dés sur du bois. |
| Retraite | Décidé | La corne qui retombe. |
| Recrutement d'un prêtre | Décidé | Un court chant liturgique grave : une note tenue par une voix d'homme, comme une prière au temple (recruté chez Zeus). |
| Recrutement d'un philosophe | Décidé pour l'instant | Une plume qui gratte sur un parchemin, suivie d'un petit « hmm » pensif (recruté chez Athéna). |

### Idée en parallèle : citations lues par un narrateur

Ton idée, dans l'esprit des citations lues à chaque technologie découverte dans Civilization 5 :

- à l'achat d'un prêtre : une voix de narrateur lit un court extrait de mythologie grecque ;
- à l'achat d'un philosophe : une citation d'un philosophe de la Grèce antique.

À faire de ton côté : chercher s'il existe des modèles de voix open source assez bons, car le doublage doit être vraiment convenable.

Décidé :

- une citation à chaque achat : il n'y a que 18 prêtres et 17 philosophes dans le jeu (on peut en passer davantage pour les philosophes, mais en pratique il y en a peu par partie), donc ça ne lassera pas ;
- chaque citation tient en une phrase.

Proposé :

- choisir des textes du domaine public dans des traductions elles aussi libres, par exemple des traductions anciennes d'Homère, d'Hésiode ou de Platon, puisqu'une traduction récente peut être protégée ;
- prévoir au moins autant de citations que de pions (18 et 17), tirées sans répétition dans une partie ;
- les jouer après le son du prêtre ou du philosophe, et les rendre désactivables dans les options.

Règle de méthode : on tranche domaine par domaine (apparition, déplacement et combat ensemble), pas son par son à la suite.

### Ajouts proposés par Claude

| Son | Statut | Direction |
|---|---|---|
| Revenus en début de cycle | Décidé | Couvert par la rafale de pièces gagnées. Chaque joueur n'entend que ses propres pièces, pas celles des autres. |
| Début d'un nouveau cycle et ouverture des enchères | Décidé : pas de son dédié | Les pièces gagnées puis la notification de tour suffisent. Le gong est abandonné. |
| Assombrissement de l'écran quand c'est ton tour | Décidé : pas de son dédié | Il accompagne la notification de tour, qui sonne au même moment. |
| Retour en arrière (annulation du tour) | Décidé | Un sablier qu'on retourne : un court glissement de sable à l'envers. |
| Victoire et fin de partie | Décidé | Une courte fanfare de cuivres triomphale, la même pour le gagnant et pour tout le monde. |
| Signature de chaque dieu au début de son tour | Décidé | Un court motif de deux ou trois secondes par dieu : le tonnerre pour Zeus, une vague pour Poséidon, un cri de guerre pour Arès, une chouette pour Athéna. Apollon (dieu de l'abondance dans ce jeu : il donne de l'or et des cornes d'abondance) : un court arpège joyeux et lumineux de cithare avec quelques clochettes, festif, suivi des pièces gagnées. Même famille d'instrument que la lyre des notifications de tour, mais avec d'autres notes et les clochettes, ça reste bien distinct. |
