# À faire

Liste de travail du projet (la plus prioritaire en premier dans chaque section).

## Parties et serveur

- [ ] **Sauvegarde et reprise des parties** : pouvoir couper le serveur, corriger des bugs et
      reprendre la partie en cours (tests avec de vrais joueurs).
  - Le journal `logs/games/*.jsonl` (voir `game-logs.md`) contient déjà la graine et les actions :
    on peut rejouer une partie... **tant que le moteur n'a pas changé**. Un correctif de règle
    rend le rejeu incohérent, donc le journal seul ne suffit pas.
  - Il faut un **instantané de l'état** (`GameState` complet via `serial.to_data` / `from_data`, plus
    l'état du générateur aléatoire et les jetons de siège), écrit après chaque action acceptée,
    avec un numéro de version du format.
  - Au démarrage, le serveur recharge les salons sauvegardés ; les joueurs se reconnectent avec
    leur jeton de siège (déjà prévu). Prévoir une migration d'instantané quand `GameState` change.
  - Tests : sauvegarder puis recharger donne le même état ; reprise d'une partie de bots au milieu.
- [ ] Authentification (Ed25519) et TLS via reverse proxy avant toute ouverture sur Internet ;
      limites de débit. Déploiement sur `gungnir` (non fait).
- [ ] Prévenir les joueurs que leurs coups sont enregistrés (journal de parties).
- [ ] Indiquer humain/bot à la connexion plutôt que la convention du nom `robot…`.
- [ ] Bots : partir des journaux de vrais joueurs pour faire mieux que le hasard.

## Règles et contenu

- [ ] **Configuration de partie** (salon) : extensions (Hadès, Titans, Monuments) et règles optionnelles.
      Par défaut : règles du livret français. Options envisagées, aucune n'est faite : réserve de
      nombre exact de Prêtres réglable (16 de base, 18 dans l'édition anglaise), mise maximale de 10 à 2 joueurs (règle de table).
- [x] Cartes et règles pour 2, 3 et 4 joueurs (créations originales, `tools/make_maps.py`).
- [ ] Plateaux 2/3/4 joueurs fidèles au livret (p. 7-8), si on le souhaite.
- [ ] Questions de règle ouvertes : « accost » de Polyphème, Kraken contre ses propres flottes,
      Méduse et la retraite du défenseur, dernière île avec Métropole, Apollon à 2 joueurs.
- [ ] Extensions (`extensions.md`) : Hadès, Titans, Monuments (règles non lues).
      Hadès (module 2) : morts-vivants (troupes/flottes grises) ; leur couleur sera un gris clair sur fond
      noir, le noir n'étant plus pris par un joueur (le joueur 1 est violet).
- [ ] Partie complète jouée à la main par des humains pour valider les règles.

## Client

- [ ] **Focus d'ImGui sans sondage à chaque image** (demande de l'utilisateur, 14/12/2026) : depuis la
      1.0.5, `main.cpp` compare `window.hasFocus()` à l'état d'ImGui-SFML à **chaque image** pour
      corriger une fenêtre qui ne répondait plus jusqu'à un Alt+Tab (événement de focus perdu). Ça ne
      coûte presque rien, mais c'est un sondage permanent, à remplacer par une solution qui ne travaille
      que quand il le faut. Pistes : ne recaler que lorsqu'une entrée (clic, touche, mouvement de souris)
      arrive alors qu'ImGui croit la fenêtre sans focus ; ou écouter `WM_ACTIVATE` / `WM_ACTIVATEAPP`
      sous Windows ; trouver d'abord **pourquoi** l'événement se perd (fenêtre créée en arrière-plan ?).

Décisions de l'utilisateur pour la 1.0.5 (13/12/2026), à coder **après l'annulation du tour**
(faite : `docs/annulation.md`).

- [x] **Notification « c'est ton tour »** : clignotement de l'icône dans la barre des tâches Windows ;
      titre d'onglet « À toi » dans le client web ; assombrissement de l'écran pendant 1 à 2 s, en
      dégradé. Ce qui reste éclairé : la tuile du dieu joué (tour d'actions) ; toute la piste (enchères,
      sans pari en cours) ; le dieu du conflit si on vient d'être surenchéri, le reste de la piste
      moins assombri que le plateau.
- [x] **Toast « délogé par X à N »** : aujourd'hui le toast dit seulement « Mise dépassée : misez sur
      un autre dieu », sans qui ni combien. Fait : « Mise dépassée : X vous déloge de <dieu> avec N PO ».
- [x] **Bouton « Historique »** : un vrai bouton bien visible, dans le style du panneau de victoire
      (pas une icône) ; raccourci **H** ; annonces **regroupées par cycle**, le dernier cycle ouvert
      par défaut ; **pas** de pastille de non-lus.
- [x] **Toasts persistants, façon Civilization 5** : ils restent jusqu'au **clic droit** (plus de
      disparition au bout de quelques secondes) ; le survol montre sur le plateau ce qui est concerné
      (déjà le cas) ; **pas de clic gauche**. Activés par défaut, réglage oui/non dans le menu de
      l'historique.
- [x] **Déconnexion visible** (ajout 1.0.5, attendre le feu vert) :
      - chez le joueur déconnecté : un logo de déconnexion à l'écran pendant la reconnexion automatique,
        sans bouton ;
      - chez les autres : le même logo en petit partout où sa couleur apparaît.
      - Cause trouvée : après une reconnexion automatique, le client ne renvoyait pas son jeton (le serveur
        ne savait plus à quel siège le rattacher) ; le client navigateur ne se reconnectait pas du tout.
        Corrigé (1.0.5).
- [x] **1.0.6 — Son « c'est ton tour »** : un signal discret au début du tour, un second plus insistant
      après 20 s d'inactivité, jamais plus de deux (fait avec le moteur des sons, `docs/sons.md`).
- [x] **1.0.6 — Moteur des sons** sur des fichiers factices : catégories et volumes (menu F1), sons des
      événements, rafales de pièces, animation des pièces de fin d'enchères (`docs/sons.md`).
- [x] **1.0.6 — Vrais sons** intégrés (`client/assets/sounds`, `sounds.json`, `CREDITS.md`). Tous les sons
      sont tranchés. L'OGG est lu dans le navigateur aussi.
- [x] **1.0.6 — Sons dans le navigateur** : partie audio du portage SFML de `client/web` (branche
      `web-audio`). Reste à vérifier le préchargement de `client/assets/sounds` dans le build web.
- [x] **1.0.6 — Citations** à l'achat d'un prêtre ou d'un philosophe : texte seul dans un toast, avec sa
      source (`client/assets/quotes.json` : 24 extraits d'Homère et d'Hésiode, 20 citations de philosophes,
      traductions du domaine public recopiées de Wikisource et revérifiées mot pour mot). Case dans F1 › Affichage.
- [ ] **1.0.7 — Citations lues à voix haute** (avis de la session des sons : enregistrement de l'auteur
      plutôt qu'une synthèse ; seulement pour ses propres achats, jamais deux à la fois ; case à part).
      Code prêt : champ `voice` d'une citation (`quotes.json`), fichier dans `client/assets/sounds/citations/`,
      lu quand son toast apparaît (`Audio::narrate`), catégorie « Voix » du menu Son. Reste : les enregistrements,
      en voix de synthèse (décision du 15/12), faits par la session des sons : `sounds/citations/priest_01.ogg`…
      `philosopher_20.ogg` dans l'ordre de `quotes.json`, OGG mono ~64 kb/s, licence du modèle dans CREDITS.md.
- [x] **Icône** de l'exécutable, de la fenêtre et de l'onglet web : en cours dans la session des
      illustrations.

- [ ] **Fenêtre de la Métropole, à refaire** (4e bâtiment, Cyclope, conquête) : d'abord on choisit
      ses **quatre bâtiments** (un par type) **en cliquant dessus sur le plateau**, puis on
      sélectionne **l'île** de la Métropole à la fin. Aujourd'hui : boutons radio dans une fenêtre
      (île d'abord, puis bâtiments en double).
- [x] **1.0.3 — Intégrer la branche Zéphyr** (`sylph-new-rules`, 8a0e566) : fusionnée dans `dev`.
      Reste : essai à la main dans une vraie partie.
- [x] **1.0.3 — Variantes et plafond de mise** : pas de plafond par défaut (règle officielle) ;
      variantes de salon (`docs/rules.md` §8) : plafond 20 / 25 / 10, matériel 1.0.0, Zéphyr en un
      seul déplacement, Chimère sans remélange, sans ramassage, rivage d'un Polyphème traversable.
      Reste : essai à la main dans une vraie partie (piste au-delà de 20, Zéphyr en un déplacement).
- [x] **1.0.3 — Toasts animés** (`client/src/toasts.hpp`) : annonces (vol du Griffon, créature
      appelée par un adversaire, attaque subie), « À vous » (offrande, tour, combat à trancher),
      refus du serveur et état de la connexion glissent depuis la droite, s'empilent et s'effacent
      seuls (survol : en pause ; clic : fermer). Remplacent la fenêtre « Annonce », la fenêtre
      « Action refusée » et les bandeaux fermables « À vous de parier / de jouer ».
- [ ] **Gel du client** : un clic droit fait pendant un Alt+Tab fige le client jusqu'au prochain
      Alt+Tab ; au lancement, le bouton « Connecter » ne répond parfois pas (focus de la fenêtre ?).
- [ ] **Pathfinding autoritaire côté serveur** : aujourd'hui le client recalcule les chemins avec
      un miroir (BFS, testé contre le serveur) et envoie les pas ; le serveur revérifie. Pour les
      longs trajets (Zéphyr : 10 cases en tout) et pour n'avoir qu'une seule implémentation, ajouter
      un message `PathQuery` (départ, nombre de pas) -> cases atteignables + chemins, et retirer
      `client/src/pathfinding.hpp`. (L'A* du serveur a été retiré : le plateau est petit, un parcours complet suffit.)

- [ ] **Piste des créatures** dessinée (3 cartes 4/3/2 PO, noms et effets en français) et
      **consultation de la défausse** (clic sur la pile).
- [ ] Déplacement case par case : fait pour les flottes (clic droit > « Avancer case par case… »,
      boutons lâcher / ramasser, valider). Le regroupement marche déjà : une flotte
      qui s'arrête sur une case amie s'y fusionne (serveur : `test_move_part_of_the_fleets_and_merge_with_friends`).
      Reste : valider à la main avec de vrais clics.
- [ ] Menu clic droit : étendre aux autres actions (prêtres, philosophes, créatures, Métropole,
      retraite, choix de l'île d'Apollon...). Fait : déplacer, recruter, construire.

- [ ] Piste des offrandes : faite. Reste : ordre des actions sur la piste, piste des créatures
      (espace libre sous les dieux), retrait des anciens boutons de mise du panneau de gauche.
- [x] Interface d'achat des 17 créatures (clic droit sur la carte > Appeler). Limite : la Métropole
      créée par un Cyclope (4 types réunis) passe encore par la saisie JSON ; la construction
      normale la place automatiquement (le cas de bâtiments en double passe par le JSON).
- [ ] Journal lisible (événements en phrases au lieu du JSON).
- [ ] Illustrations originales (dieux, créatures, bâtiments) à créer avec des amis ; prévoir un
      dossier d'assets du projet avec repli sur les formes actuelles.
- [ ] Police libre fournie avec le client (aujourd'hui `segoeui.ttf` de Windows).
- [ ] Retours visuels : dés de combat, animations, sons.
- [ ] Dédupliquer les interfaces (panneau ImGui, piste, journal) une fois l'UI stabilisée.
- [ ] Valider à la main le déplacement guidé des flottes et des armées.

## Client dans le navigateur (`client/web/`)

- [ ] Curseurs d'ImGui (main, texte) ignorés : toujours la flèche.
- [ ] Pas d'entrée tactile (tablette) : seulement souris et clavier.
- [ ] Shift+Insert colle l'ancien presse-papiers (seul Ctrl+V déclenche l'événement `paste`).
- [ ] `--ui-shot` ne capture rien dans le navigateur (`Texture::update(Window)` non implémenté) :
      à faire pour comparer aussi les écrans ImGui au natif dans `check.sh`.
- [ ] `check.sh` dans la CI GitHub (Xvfb, emsdk, Playwright).
- [ ] Serveur : un salon où une connexion reste ouverte n'est jamais oublié par la purge ; 200
      connexions inactives, chacune dans son salon, empêchent d'en ouvrir de nouveaux tant qu'elles
      restent ouvertes (limite de connexions par adresse, délai d'inactivité des connexions).
- [ ] Serveur : un coup est écrit au journal juste après avoir été joué ; après un arrêt brutal
      entre les deux, la partie reprend sans ce coup.

## Illustrations

- Les 22 images fournies dans `ressources/` (dieux, créatures, Hadès) sont réduites par
  `py tools/prepare_art.py` vers `client/assets/art/<id>.png`. Le client les affiche sur la piste
  (portraits des dieux, cartes de créatures) et retombe sur des formes simples si elles manquent.
- Le cadrage de chaque image est dans `tools/art_crops.json` (`x`, `y` = centre en fraction de l'image, `zoom` ≥ 1) ; `prepare_art.py` produit aussi la planche-contact `client/assets/art/_contact.png`.
- Les deux dossiers sont ignorés par git : tant que la provenance et la licence des images ne sont
  pas établies, elles ne sont pas publiées. Zeus n'a pas d'image (disque coloré en repli).
- À faire : utiliser les cartes dans les fenêtres de créature (guide, défausse, survol), et Hadès avec l'extension.
