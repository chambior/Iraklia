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

- [ ] **Fenêtre de la Métropole, à refaire** (4e bâtiment, Cyclope, conquête) : d'abord on choisit
      ses **quatre bâtiments** (un par type) **en cliquant dessus sur le plateau**, puis on
      sélectionne **l'île** de la Métropole à la fin. Aujourd'hui : boutons radio dans une fenêtre
      (île d'abord, puis bâtiments en double).
- [ ] **1.0.3 — Intégrer la branche Zéphyr** (`sylph-new-rules`, 8a0e566, partie de main 611efd9 ;
      pas de PR pour l'instant, décision de l'auteur). Nouvelle règle : 10 déplacements d'une case au
      total, répartis librement entre ses flottes, une bataille en dernier. Protocole :
      `SylphEffect.moves` = `[{"from","to","count"}]` (l'ancien format à `steps` est encore lu).
      Touche core (action, engine, json_io, legal, tests) et le client (interface dédiée, `SylphHop`,
      `--ui-shot-phase sylph`) : conflits attendus avec `dev` (main.cpp, legal.cpp, engine.cpp).
      Adapter le client web s'il construit des `SylphEffect`.
- [ ] **1.0.3 — Retirer le plafond de mise** (décision de l'auteur). Règle officielle : aucun
      plafond (au-delà de 10, marqueur sur la case 10+ ; seule la capacité à payer limite), y compris
      à 2 joueurs (confirmé par Bruno Cathala sur Tric Trac, 2010). Par défaut : sans plafond ;
      variantes : plafond 20 (moteur actuel, `docs/rules.md` §4), 25 (Legendary Edition), 10 à 2
      joueurs (règle maison). À revoir : moteur, protocole, client (`bid_refusal` dans
      `client/src/track_view.cpp` refuse au-delà de 20), bots.
- [ ] **1.0.3 — Toasts animés** : les annonces (vol du Griffon, etc.) et les notifications passent
      dans un système de toasts avec du mouvement, au lieu de fenêtres à fermer.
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
