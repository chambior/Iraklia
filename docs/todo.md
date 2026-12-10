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

- [x] Cartes et règles pour 2, 3 et 4 joueurs (créations originales, `tools/make_maps.py`).
- [ ] Plateaux 2/3/4 joueurs fidèles au livret (p. 7-8), si on le souhaite.
- [ ] Questions de règle ouvertes : « accost » de Polyphème, Kraken contre ses propres flottes,
      Méduse et la retraite du défenseur, dernière île avec Métropole, Apollon à 2 joueurs.
- [ ] Extensions (`extensions.md`) : Hadès, Titans, Monuments (règles non lues).
- [ ] Partie complète jouée à la main par des humains pour valider les règles.

## Client

- [ ] **Pathfinding autoritaire côté serveur** : aujourd'hui le client recalcule les chemins avec
      un miroir (BFS, testé contre le serveur) et envoie les pas ; le serveur revérifie. Pour les
      longs trajets (Sylphe : 10 cases en tout) et pour n'avoir qu'une seule implémentation, ajouter
      un message `PathQuery` (départ, nombre de pas) -> cases atteignables + chemins, et retirer
      `client/src/pathfinding.hpp`. (L'A* du serveur a été retiré : le plateau est petit, un parcours complet suffit.)

- [ ] **Piste des créatures** dessinée (3 cartes 4/3/2 PO, noms et effets en français) et
      **consultation de la défausse** (clic sur la pile).
- [ ] Déplacement case par case : fait pour les flottes (clic droit > « Avancer case par case… »,
      boutons lâcher / ramasser, valider). Reste : regrouper les flottes immobiles en fin de tour
      si on veut un affichage fusionné, et valider à la main avec de vrais clics.
- [ ] Menu clic droit : étendre aux autres actions (prêtres, philosophes, créatures, Métropole,
      retraite, choix de l'île d'Apollon...). Fait : déplacer, recruter, construire.

- [ ] Piste des offrandes : faite. Reste : ordre des actions sur la piste, piste des créatures
      (espace libre sous les dieux), retrait des anciens boutons de mise du panneau de gauche.
- [ ] Interface d'achat de créatures : faite pour Grées, Griffon, Dryade, Satyre, Harpie, Géant,
      Minotaure, Méduse, Chiron, Pégase, Sirène, Kraken (clic droit sur la carte > Appeler). Reste :
      Sphinx, Cyclope, Sylphe, Chimère, Polyphème (JSON brut en attendant), prise de la flotte de
      réserve de la Sirène, trajet prolongé du Kraken.
- [ ] Journal lisible (événements en phrases au lieu du JSON).
- [ ] Illustrations originales (dieux, créatures, bâtiments) à créer avec des amis ; prévoir un
      dossier d'assets du projet avec repli sur les formes actuelles.
- [ ] Police libre fournie avec le client (aujourd'hui `segoeui.ttf` de Windows).
- [ ] Retours visuels : dés de combat, animations, sons.
- [ ] Dédupliquer les interfaces (panneau ImGui, piste, journal) une fois l'UI stabilisée.
- [ ] Valider à la main le déplacement guidé des flottes et des armées.
