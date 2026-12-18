# Notes de version

Une section par version, la plus récente en haut. Chaque version qui part sur `main` ajoute la sienne
dans la même PR (ce qui change pour les joueurs d'abord, puis pour qui fait tourner un serveur, puis
les outils).

## 1.1.0 — 18/12/2026

### Illustrations
- **Les illustrations entrent dans le dépôt** (`client/assets/art/`) : portraits des dieux, cartes des créatures, bustes,
  icônes, bâtiments, îles, textures, cités et images de l'écran d'attente. Avant, elles venaient d'un dépôt privé.
  Passe sur leurs droits (modèle de chaque série, licences lues en entier, verdicts) : `client/assets/art/README.md` ;
  crédits dans le `README.md`.
- Détourages retouchés par l'auteur : Apollon, Arès, Chimère, Chiron, Géant, Harpie, Minotaure, Poséidon, Satyre,
  Sphinx, Sylphe.

## 1.0.9 — 18/12/2026

### Règles
- **Couleur de chaque joueur** : un clic sur sa pastille dans l'ordre du tour
  ouvre le choix de la couleur et du fond de ses pions (sombre ou clair). Tous les joueurs la voient ; une couleur
  trop proche de celle d'un autre joueur est refusée.
- **Prêtres et Philosophes sans limite** par défaut. La limite de l'édition de l'auteur (18 et 17) reste une
  variante du salon (« Matériel limité »).
- **Départs tirés au sort** : au début de la partie, chaque siège reçoit au hasard l'un des départs de la carte
  (îles, armée, flottes). Le premier arrivé dans le salon n'a plus toujours le même.

### Interface
- Toasts : liseré de couleur et barre du temps restant en traits fins, qui ne dépassent plus des coins arrondis.
- **Pseudos** : partout où le client écrivait « le joueur N » ou sa couleur (journal, toasts, combat, panneaux,
  vols de créatures), il écrit le pseudo.
- **Survol d'une case** : le nombre de cornes d'abondance de l'île (carte et Apollon), et pour une mer, si elle
  porte une corne.
- **Construire** : le bâtiment va sur la case cliquée de l'île si elle est libre, sinon sur la case libre la plus
  proche.
- Aides des dieux : les pièces ne clignotent plus quand un bot enchaîne recrutements et fin de tour.
- **Compteur de PO pendant une animation** (Kraken, Pégase, combat) : il suit le prix au rythme des tintements et
  ne remonte plus à l'ancien montant avant de rebaisser à la fin de l'animation.
- Aides des dieux : pièces, bâtiments, casques et navires lissés comme sur le plateau.
- **Dieux qui changent de place** (nouveau cycle, pas en redimensionnant la fenêtre) : chaque ligne glisse jusqu'à sa nouvelle place en 0,8 s, en
  accélérant puis en ralentissant, sur un léger arc (à gauche si elle monte, à droite si elle descend).
- **Dieux à 3 joueurs** : au cycle pair, les deux dieux grisés (ceux du cycle d'avant) portent les flèches du
  remélange et « Remélange au prochain cycle » : les quatre seront tirés au sort au cycle suivant.
- **Joueur qui réfléchit** (ordre du tour) : un arc vert de 3/4 de cercle, estompé aux deux bouts, tourne (un tour en 2,5 s) autour
  de sa pastille, à la place de l'anneau fixe.
- Figurines d'île sur le plateau : fond noir derrière l'illustration (l'île ne se voit plus à travers).
- Pégase : la troupe reste sur sa case de départ jusqu'à ce que son vol commence (elle disparaissait pendant la carte).
- **Métropole** : une cité dessinée sur ses deux cases, un peu plus petite qu'elles (trois images, une par
  orientation de la paire, session des illustrations). Quand on peut construire, survoler une de ses îles sans Métropole entoure de pointillés les
  deux cases de la future cité. En option (Réglages › Affichage, désactivée par défaut), le menu « Construire »
  prévient si la case sera recouverte et propose une case hors de la future cité.
- **Adresse du serveur** : l'hôte seul (`127.0.0.1:8765`, `iraklia.tchkll.fr/ws`), sans protocole. Le client
  essaie une connexion chiffrée (`wss://`) ; avec un port, aussi en clair (`ws://`, d'abord sur une adresse
  locale), jamais pour un serveur public sans port (le jeton de place ne part pas en clair) ; si aucune ne répond, un seul message
  d'erreur, sans nouvelle tentative tant que le joueur ne relance pas.

### Protocole et serveur
- Règles en version 1.0.9 (`shuffle_starts`, matériel sans limite). Une partie commencée en 1.0.8 reprend avec ses
  règles.
- Nouveau message `set_color` (client → serveur) et champ `colors` de `lobby` (`docs/protocol.md`).

## 1.0.8 — 18/12/2026

### Interface
- **Combats sur le plateau** : plus de fenêtre « Combat ». Au-dessus du lieu du combat, chaque camp a son
  emblème et son effectif ; à chaque assaut, sur chaque dé (fond blanc, bord à la couleur du joueur), les
  six faces défilent comme un rouleau à vitesse constante pendant le son des dés, puis s'arrêtent sur la
  valeur tirée, avec le total. La scène apparaît d'abord en fondu (300 ms, dés vides), puis les dés
  roulent. Tous les joueurs voient la scène, pas seulement les deux camps. L'armée qui perd une unité tremble (« −1 » en rouge), celle qui n'a plus
  personne s'efface. Pour décider, « Fuir » et « Combattre » apparaissent sous votre armée ; « Fuir » ne
  laisse que le plateau pour cliquer la destination (Annuler pour revenir).
- Pendant un combat, tout le plateau s'assombrit sauf son lieu.
- Sur la case du combat, un emblème coupé en diagonale aux couleurs des deux camps (attaquant en haut à
  gauche), sans effectif, remplace celui du défenseur.
- **Aides des dieux** (sous la piste) : les recrues déjà achetées ce tour se grisent en fondu ; à chaque
  recrutement, les pièces du prix partent de l'aide une par une, au rythme de leur tintement (le compteur de PO
  suit). À la fin du tour, elles reviennent une à une, en fondu et en grossissant.
- Poséidon : le « Déplacement avancé… » est proposé aussi pour un navire seul (case par case, il ramasse
  d'autres navires en chemin).
- **Piste des créatures** : au début du cycle, les cases libres se remplissent de la moins chère à la plus
  chère. Quand la pioche se vide en route, sa dernière carte va donc à la case la moins chère et celle tirée
  du remélange à la plus chère (avant, c'était l'inverse).
- Dés du combat à coins arrondis ; voile du combat au bord adouci ; le voile « C'est à vous » attend la fin
  de la scène de combat.
- **Adresse du serveur** : `ws://` est facultatif (`127.0.0.1:8765` suffit) ; sans port, `wss://`
  (serveur public), et `http(s)://` devient `ws(s)://`.

### Protocole et serveur
- Règles en version 1.0.8, avec une correction réglée par la version (`refill_cheapest_first`). Une partie
  commencée avant (règles 1.0.4) reprend avec l'ancien ordre ; un bot compilé avant la 1.0.8 refuse ces règles.

### Outils
- Cartes graphiques qui ne rendent pas les textures multi-échantillonnées (Mesa, llvmpipe) : la scène de
  combat repasse sans lissage au lieu de rester vide.
- Test `voices` : chaque citation lue s'ouvre avec SFML.

## 1.0.7 — 17/12/2026

### Interface
- **Nouveau thème des fenêtres** : nuit égéenne, pourpre et or, couleurs prises sur les illustrations.
  L'ancien thème gris reste disponible (Réglages > Affichage, « Ancien thème des fenêtres (gris) »).
- **Pièces gagnées** (revenus, Apollon, Griffon, Grées, Sphinx) : elles descendent dans la pièce de
  votre réserve, chacune avec son tintement, et le compteur monte d'une à chaque arrivée.
- **Kraken** : il s'enfonce à son ancienne case, remonte à sa case de plongée puis avance case par
  case jusqu'à son arrivée, où il dévore les flottes. Son chemin se trace sur 16 cases au plus (le
  serveur refusait les chemins plus longs).
- Le Sphinx rapporte bien 2 pièces par pion vendu dans l'animation des gains.
- **Coups enchaînés** (un bot qui joue vite) : le plateau avance coup par coup avec les animations, au
  lieu de rester figé jusqu'à la fin de la série puis de tout montrer d'un coup.
- **Cyclope** : le bâtiment remplacé s'efface en tournant et le nouveau surgit, sur un anneau d'or (la
  Chimère qui rejoue le Cyclope est reconnue).
- **Pièces volées** par le Griffon : elles s'envolent de votre réserve en ternissant, et le compteur
  baisse d'une à chaque tintement du voleur.
- **Pièces dépensées** (recrutement, construction, créature, offrandes) : le compteur baisse d'une à
  chaque tintement, et la pièce s'envole de la réserve (des pions de mise pour les offrandes).
- La fenêtre d'un combat terminé se ferme seule quelques secondes après le résultat, dès que la partie
  continue (fin de tour, autre coup).
- **Connexion** : un serveur injoignable n'est plus retenté en boucle ; l'erreur s'affiche une fois
  et on réessaie soi-même. La reconnexion automatique en pleine partie ne change pas.
- Un code caché, pour les tricheurs repentis.
- Illustrations finales des dieux et des créatures (détourages retouchés).

### Son
- **Citations lues** : à l'achat de vos Prêtres et Philosophes, la citation est lue à voix haute (une
  à la fois). Voix de synthèse (XTTS-v2, licence Coqui CPML non commerciale), crédits dans
  `client/assets/sounds/CREDITS.md`. Nouvelle catégorie de volume **Voix**, à 50 % par défaut.
  Un test (`voices_tests`) vérifie que chaque citation se charge.
- « C'est à vous » à 60 % par défaut.

### Serveur
- Le `CreatureEffect` du Kraken envoyé aux clients porte sa case de plongée et son chemin (`start`,
  `path`, `docs/protocol.md`) ; le journal de partie garde l'événement du cœur.

### Outils
- `prepare_art.py` préfère les détourages `_final` et n'écrase plus la pièce de la 1.0.4.

## 1.0.6 — 15/12/2026

### Son
- **Sons du jeu** (`docs/sons.md`) : interface, notifications (tour, rappel, arrivée et départ des
  joueurs), enchères (pièces une à une, signature de chaque dieu), cartes, combats (dés, choc,
  résultat), bâtiments, flottes, troupes, Kraken, victoire. Sons libres (CC0, MIT) ou composés pour
  Iraklia, crédits dans `client/assets/sounds/CREDITS.md`.
- **Réglages du son** : volume général, par catégorie, par sous-catégorie et par son, avec un bouton
  d'écoute ; survol à 5 %, signatures des dieux, Prêtre, Philosophe et pion délogé coupés par défaut ;
  « Rétablir les réglages par défaut ». Le jeu **« Sons Gameboy »** garde les sons synthétiques des
  débuts.
- Les animations attendent leurs sons : remélange avec le bruit des cartes, zone de combat avec les
  dés, toasts d'une action avec son résultat. À 2 joueurs, chaque dieu sonne son propre prix à la fin
  des enchères.
- Dans le navigateur aussi (Web Audio, OGG décodé par libvorbis), préférences gardées d'une visite à
  l'autre.

### Interface
- **Créature appelée** : sa carte en grand au milieu du plateau, pour tous ; la Chimère se déchire
  sur la créature qu'elle rejoue, dont on entend le cri. Le plateau attend la fin.
- **Déplacements progressifs** : les flottes avancent case par case le long de leur chemin (Zéphyr
  compris), les troupes en arc ; les dés attendent l'arrivée.
- **Kraken** : il glisse vers sa case (ou surgit de la mer), la case tremble s'il dévore des flottes.
- **Résumé de chaque combat** dans un toast : lieu, adversaires, assauts, pertes, retraite,
  vainqueur ; si l'attaquant prend une île, ses bâtiments et son nouveau nombre de Métropoles.
- **Citations** : à l'achat d'un Prêtre ou d'un Philosophe, un extrait d'Homère, d'Hésiode ou d'un
  philosophe grec (traductions du domaine public, Wikisource).
- **Écran de victoire** : « avec trois Métropoles en même temps ! » (ou plus) sous le vainqueur.
- **Menus** : accueil dans le tiers gauche (Jouer, Réglages, Quitter le jeu), défilé des dieux et
  des créatures en grand pendant l'attente ; fenêtre de réglages (Affichage, Son) ; menu **Échap** en
  partie (reprendre, réglages, historique, quitter la partie). Panneau F1 et journal fermés par
  défaut.
- **Enchères à 2 joueurs** : le coût affiché d'une mise tient compte de l'autre mise (Prêtres
  partagés entre les deux offrandes, 1 PO minimum par offrande).

### Corrections
- **Dernière île** : vérifier l'effet d'un Pégase encore sur la piste le comptait aussi dans la
  défausse ; avec une pioche vide, la défausse débordait et le serveur s'arrêtait.
- Le Prêtre ou le Philosophe gratuit de Zeus ou d'Athéna revient après une annulation ; Ctrl+Z
  maintenu n'annule plus qu'un coup.
- `--remember` enregistre la place de la partie rejointe, même si une autre partie était notée.
- Texte du bouton « Recruter un philosophe » qui débordait.

### Outils
- `tools/deploy_dev_client.sh` : client de développement à un endroit fixe, mis à jour après chaque
  compilation.
- `tools/prepare_art.py` : illustrations en grand (`art/full`) pour l'écran d'attente.
- `tools/make_placeholder_sounds.py` : le jeu « Sons Gameboy ».
- Linux : le son du client demande `libogg-dev libvorbis-dev libflac-dev` (README).

## 1.0.5 — 14/12/2026

### Interface
- **Annulation du tour** (`docs/annulation.md`) : pendant son tour de dieu, **Ctrl+Z** ou le bouton
  « Annuler » reprend le dernier coup, « Recommencer le tour » les reprend tous. Seuls les coups qui
  n'ont rien révélé s'annulent : un combat (dés), le Griffon, une carte retournée par Zeus ou la
  décision d'un autre joueur ferment l'annulation, et le bouton dit jusqu'où on peut revenir
  (« Revenir après … »). Les autres joueurs voient les coups annulés dans leurs toasts.
- **C'est ton tour** : l'icône clignote dans la barre des tâches Windows, le titre devient « À toi »
  (aussi dans l'onglet du navigateur) et l'écran s'assombrit brièvement autour de ce qui est à jouer :
  le dieu joué, toute la piste pendant les offrandes, ou le dieu perdu quand on vient d'être délogé
  (plus longtemps et plus sombre). Le toast dit qui nous déloge, de quel dieu et pour combien.
- **Historique** : un vrai bouton (et la touche **H**), annonces regroupées par cycle. Les toasts sont
  **persistants** par défaut, façon Civilization 5 : ils restent jusqu'au clic droit (réglage dans
  l'historique).
- **Déconnexion visible** : le joueur coupé voit un logo pendant la reconnexion automatique, les autres
  le voient en petit sur sa couleur. La reconnexion reprend enfin sa place (le jeton n'était pas
  renvoyé, et le client du navigateur ne se reconnectait pas).
- **Plein écran** sans bordure sur l'écran choisi (F11, ou menu F1 › Affichage : case « Plein écran » et
  choix de l'écran), gardé d'une partie à l'autre ; il allait toujours sur l'écran principal.
- **Apparence** : icône d'Iraklia (exécutable, fenêtre, onglet), chiffres en Courier Prime Bold centrés
  sur l'encre, nouvelles icônes (dos de carte, cartes, déplacements, corne d'abondance, pièce dessinée
  à la main), corne d'abondance sur le plateau à la place des lingots (réglage « lingots d'or » dans le
  menu F1), Arès en rouge comme sa cape, dieu qui joue bordé à sa couleur, case d'Apollon redessinée
  (corne, première place, autres places, revenu), prix des Prêtres et Philosophes dans le buste, cartes
  des créatures plus hautes, illustrations retouchées (bords nettoyés) et portraits collés au cadre.

### Corrections
- **Fenêtre qui ne répondait plus** jusqu'à un Alt+Tab : l'interface croyait la fenêtre sans focus
  quand un événement de focus se perdait ; son état est maintenant recalé à chaque image.

### Protocole et serveur
- Message `undo` (`all?`), événement `TurnRewound` émis par le serveur, champs d'état `undo` et
  `undo_after` ; `lobby` porte `online` (qui est connecté), envoyé à tout le salon à chaque arrivée,
  reconnexion et déconnexion (`docs/protocol.md`).
- Journaux de partie : lignes `undo`, rejouées à la reprise d'une partie (`docs/game-logs.md`) ; après
  un redémarrage du serveur, l'annulation repart du point de reprise (`undo_after: "resume"`).
- Cœur : `undo_step` classe chaque coup (réversible, irréversible, fin du tour) ; le module Python
  expose `apply_turn` (événements et classement) et `restore`.

### Outils
- `tools/dev_scenario_server.py` : scénarios « annulation », « surenchere », « victoire » et
  « defaite » pour essayer une version à la main.
- `tools/prepare_art.py` prend la source la plus retouchée de chaque illustration (`_fixed`,
  `_fixedborder`) et, avec des noms, ne régénère que ces illustrations.
- `client/tests/number_sheet.cpp` : planche de contrôle du centrage des nombres.

## 1.0.4 — 13/12/2026

### Règles
- **Dernière île d'un joueur** (`docs/derniere-ile.md`) : on ne la prend que si, juste après la
  conquête, on a le nombre de Métropoles de la victoire (la Métropole due pour les 4 types de
  bâtiments compte désormais) **et** que la partie se termine forcément à la fin du cycle, quoi que
  fassent les joueurs qui jouent encore, même avec des moyens infinis. La preuve est vérifiée au
  débarquement, avant le combat : Pégase et la Chimère, la rotation de Zeus, les chaînes de flottes
  d'Arès, les retraites navales sous un Poséidon qui joue avant, un Polyphème du plateau qui revient
  dans la défausse. Si elle ne tient qu'avec la piste des créatures vide, l'attaque est permise à
  condition de pouvoir acheter toutes les créatures restantes, et l'attaquant doit le faire avant
  toute autre action. Jusqu'à la fin de son tour, une action qui rouvrirait la partie est refusée, et
  il ne peut plus engager de combat. Le client demande confirmation avant l'attaque.
- **Effets de créature obligatoires** (FAQ relue par l'auteur) : on peut acheter une créature dont
  l'effet est impossible, elle ne fait alors rien (« Acheter sans effet ») ; mais un effet possible est
  obligatoire, même contre soi. Le Sphinx et le Zéphyr sont facultatifs. La Harpie peut retirer une de
  ses propres troupes (proposé seulement s'il n'y a aucune troupe adverse), le Géant détruire un de ses
  propres bâtiments. La Chimère doit prendre une carte de la défausse, mais peut choisir une carte dont
  l'effet est impossible.
- **Temples** : une réduction par Temple et par cycle, et non plus par tour d'action. À 2 joueurs, un
  Temple ne sert plus pour les deux dieux d'un même joueur. Un Temple pris à un adversaire se recharge
  pour son nouveau propriétaire ; un Temple changé en Métropole avec les 4 bâtiments ne se recharge
  pas ; un joueur qui perd un Temple (île prise, Géant, Cyclope, Métropole posée dessus) garde la
  réduction de ses autres Temples.
- **Nouvelle variante** : figurines cumulables, deux figurines posées sur une même île restent toutes
  les deux (règle officielle : elles s'annulent). Quand elles s'annulent, un toast le dit à tous, et le
  client prévient avant de poser une figurine sur une île qui en porte déjà une.

### Interface
- **Aides de jeu sous la piste des dieux** : ce que donne chaque dieu, avec infobulles. Zeus et Athéna :
  bustes des Prêtres et Philosophes et leur prix ; Poséidon et Arès : navires et troupes par prix ;
  pouvoir et bâtiment de chaque dieu. Portraits des dieux en entier, cases d'offrande payées par les
  Prêtres teintées de violet, pions posés en colonne cannelée vue de haut.
- **Récapitulatif du joueur** à sa couleur, avec les réductions de Temple qui restent.
- **Créatures** : dos de cartes sur la pioche, défausse empilée avec la dernière carte visible, galerie
  de la défausse (aussi pour choisir la carte de la Chimère, à la place de l'ancienne fenêtre),
  remélange animé.
- **Toasts** : revenus du cycle ; un toast de 10 s par créature achetée, qui dit ce qu'a pris la
  Chimère, prévient d'un remélange et des figurines annulées, avec une illustration sur le plateau
  (îles et cases concernées) et la carte au survol ; historique des annonces.

### Corrections
- **Apollon sans île** : un joueur qui n'a plus d'île et passe premier sur Apollon termine son tour
  sans corne d'abondance. Le client lui demandait une île et envoyait celle d'un autre joueur, ce qui
  bloquait la partie.

### Protocole et serveur
- Règles en version 1.0.4, avec trois corrections réglées par la version (`temple_once_per_cycle`,
  `last_island_proof`, `mandatory_effects`) et une variante (`figurines_coexist`). Une partie commencée
  en 1.0.3 reprend avec les règles d'alors.
- Nouveaux champs et messages : effet `NoEffect` (achat sans effet), `pending_clear_track` dans l'état
  (créatures à acheter après la prise d'une dernière île), `temples_used` par joueur, événement
  `FigurinesCancelled`, refus `effect_required` et `clear_track_pending` (`docs/protocol.md`).
- Cœur : la liste des coups légaux passe à 2048 places (une Chimère devant une grosse défausse
  dépassait 1024) ; `Rng::clone` pour essayer une action sans toucher au hasard.
- Limite connue : le robot du serveur (`server/src/iraklia/bot.py`) ne sait pas acheter les créatures
  imposées après la prise d'une dernière île ; les bots de `bots/` passent par les coups légaux.

## 1.0.3 — 12/12/2026

### Règles
- **Zéphyr** : dix pas d'une case au total, répartis librement entre ses flottes ; un pas emmène
  autant de navires qu'on veut vers une case de mer voisine, un navire déjà déplacé peut repartir,
  un combat ne peut venir que du dernier pas (règle des joueurs, retenue par l'auteur). Interface
  dédiée : case choisie, cases voisines, nombre de navires, « Annuler le dernier pas ».
- **Pas de plafond d'offrande** (règle officielle, confirmée par l'auteur) : au-delà de 20, on
  clique « +10 » une fois par dizaine (« +20 », « +30 »…) puis la case numérotée ; seul ce qu'on peut
  payer limite la mise.
- **Polyphème** : son rivage ne se traverse plus (Legendary Edition ; le livret de base n'en parle
  pas), que ce soit avec Poséidon ou le Zéphyr.
- **À 2 joueurs**, une figurine d'île (Minotaure, Méduse, Chiron, Polyphème) reste jusqu'au premier
  tour de son propriétaire au cycle suivant, et non plus jusqu'à son second tour du même cycle
  (aide de jeu officielle).

### Interface
- **Toasts animés** : les annonces (vol du Griffon, créature appelée par un adversaire, attaque
  subie), « à vous de parier / de jouer », les refus du serveur et la connexion arrivent en haut à
  droite, glissent, s'empilent et s'effacent seuls ; le survol les met en pause, un clic les ferme.
  Plus de fenêtre « Action refusée » ni de bandeau à fermer.

### Variantes
- Au moment de créer un salon (« Connexion » → « Variantes »), on peut choisir : plafond d'offrande
  (20, 25 ou 10), ancien matériel (16 Prêtres, Philosophes sans limite), Zéphyr en un seul
  déplacement (tout ou partie d'une flotte, jusqu'à 10 cases), Chimère sans remélange, pas de
  ramassage de navires, rivage d'un Polyphème traversable. Le salon affiche ses variantes à chacun.
  Détail : `docs/rules.md` §8.

### Serveur
- `join` peut porter les règles du salon à sa création ; `joined` et `lobby` les renvoient. Des
  règles invalides sont refusées. Le journal les note (`join`, `start`) ; une partie d'avant la 1.0.3
  reprend avec les règles 1.0.2.
- Une offrande au-delà de 255 est refusée au décodage au lieu d'être tronquée.

### Outils
- `iraklia-replay` rejoue chaque partie avec les règles notées dans son journal.

## 1.0.2 — 12/12/2026

### Joueurs
- **Le jeu dans le navigateur**, sans installation : c'est le même client que sur PC, compilé en
  WebAssembly, avec le même rendu (comparé pixel à pixel au client natif).
- « Reprendre ma place » marche après un rechargement de la page, y compris pour qui est arrivé par
  un lien `?salon=…&nom=…`.
- « Reprendre ma place » se reconnecte toujours au serveur où la place a été prise, et le jeton de
  place n'est envoyé qu'à ce serveur (celui qui a vraiment répondu, pas le texte du champ) : un lien
  vers un autre serveur ne peut plus le voler. Un lien d'invitation n'efface pas non plus la place
  d'une partie en cours sur un autre serveur.
- Navigateur : AltGr marche (@, #, {, }, €…), Ctrl+A / Ctrl+Z suivent la disposition du clavier
  (AZERTY), le presse-papiers du système marche dans les deux sens (sur une page en HTTPS : en
  `http://` sur le réseau local, le navigateur le bloque), « rechargez la page » s'affiche si le
  navigateur perd le contexte graphique.
- Navigateur : rendu net aux vrais pixels de l'écran (mise à l'échelle de Windows, zoom), F11 met la
  page en plein écran, chiffres et fenêtres à la taille de Segoe UI et d'Arial (polices libres Selawik
  et Liberation Sans).
- Limites du navigateur : pas d'écran tactile, curseurs d'ImGui toujours en flèche, Shift+Insert ne
  colle pas (Ctrl+V oui) ; voir `docs/todo.md`.

### Serveur
- **Les parties survivent à un redémarrage** : au démarrage, le serveur reprend les salons non
  terminés depuis leurs journaux, seulement si chaque coup se rejoue à l'identique (mise en place
  comprise). Une partie commencée inactive depuis 72 h, ou un salon jamais commencé inactif depuis
  24 h, n'est pas repris ; au plus 200 salons.
- Un journal abîmé (coupure, disque plein) n'empêche plus le serveur de démarrer.
- Une action mal formée (octets bruts) est refusée et notée au journal, sans couper la connexion.
- Un serveur plein oublie les salons terminés ou inactifs, sauf ceux où des joueurs sont connectés.
- Les journaux contiennent désormais les jetons de place : ils sont créés en 700/600 sous Unix, et
  il faut retirer les `token` avant d'en partager un (`docs/game-logs.md`). Ils notent aussi
  connexions, départs, messages illisibles et coups refusés.

### Pour construire
- Client navigateur : `client/web/` (emsdk), servi en statique derrière un reverse proxy
  (WebSocket `/ws`) ; `client/web/check.sh` compare son rendu au natif.

## 1.0.1 — 12/12/2026

Corrections après la partie à 4 du 11/12/2026.

### Joueurs
- **Métropole par conquête** : quand une conquête réunit les quatre types de bâtiments, on fonde
  sa Métropole (choix des bâtiments et de l'île) avant de continuer.
- **Polyphème** au choix du joueur et guidé sur le plateau (flottes à jouer, flèches de poussée,
  flottes détruites).
- **Kraken** : illustration sur tout l'hexagone, déplacement guidé case par case, arrêt quand l'or
  ne suffit plus pour avancer.
- Pégase emmène toute l'armée par défaut ; le prix des déplacements est affiché.
- Bandeau « À vous de jouer » net, affiché sur les dieux, avec un vrai bouton de fermeture ;
  annonce du Griffon à tous les joueurs.
- Un mauvais clic est signalé en rouge sur la case visée.
- Le client n'envoie plus de mise que le moteur refuse.
- Windows : plus de fenêtre de console au double-clic.

### Règles
- Matériel de l'édition de l'auteur : 18 Prêtres et 17 Philosophes (« plus de Philosophes » quand
  la pioche est vide). Les traces de partie sans version restent jouées avec les règles 1.0.0.
- Chimère et ramassage de flottes confirmés ; variantes à venir notées dans `docs/rules.md`
  (sans remélange de la Chimère, sans ramassage de navires, Zéphyr).

### Serveur et outils
- Le robot réseau fonde la Métropole due après une conquête.
- `iraklia-replay` rejoue un journal de partie du serveur.
- `tools/dev_game.py --replay … --upto N --seat S` reprend une vraie partie à un coup donné, en
  local avec des robots.

## 1.0.0 — 11/12/2026

Première version : moteur de règles en C++, serveur de parties en ligne (salons, robots), client
Windows.
