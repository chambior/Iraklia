# Notes de version

Une section par version, la plus récente en haut. Chaque version qui part sur `main` ajoute la sienne
dans la même PR (ce qui change pour les joueurs d'abord, puis pour qui fait tourner un serveur, puis
les outils).

## 1.0.4 (en cours)

### Règles
- **Temples** : une réduction par Temple et par cycle, et non plus par tour d'action. À 2 joueurs, un
  Temple ne sert plus pour les deux dieux d'un même joueur. Un Temple pris à un adversaire se recharge
  pour son nouveau propriétaire ; un Temple changé en Métropole avec les 4 bâtiments ne se recharge
  pas ; un joueur qui perd un Temple (île prise, Géant, Cyclope, Métropole posée dessus) garde la
  réduction de ses autres Temples.

### Corrections
- **Apollon sans île** : un joueur qui n'a plus d'île et passe premier sur Apollon termine son tour
  sans corne d'abondance. Le client lui demandait une île et envoyait celle d'un autre joueur, ce qui
  bloquait la partie.

### Serveur
- Règles en version 1.0.4 ; une partie commencée en 1.0.3 reprend avec la réduction de Temple par
  tour d'action.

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
