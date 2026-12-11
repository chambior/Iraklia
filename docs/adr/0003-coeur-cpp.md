# ADR 0003 — Cœur de règles en C++

**Statut** : accepté (jalons 0, 1, 2a, 2b et 2c réalisés : toutes les actions des dieux principaux, combats compris)

**Pourquoi** : les bots à recherche (MCTS) et un éventuel entraînement demandent des millions de
coups ; le moteur Python fait ≈ 60 000 `apply`/s. Un cœur C++ partagé par le client, le serveur
(module Python) et les bots supprime aussi les copies des règles que le client recopie
(coûts, pathfinding : `server/tests/test_client_mirrors.py`).

**Décisions**

- **Bibliothèque `core/`** : C++23, sans dépendance graphique ni réseau (nlohmann/json seulement,
  pour charger les cartes). Linux et Windows (MSVC, GCC, Clang), avertissements en erreurs.
- **État plat** (`State`) : trivialement copiable, sans pointeur ni octet de remplissage
  (`static_assert`), ≈ 310 octets. Joueurs, îles, cases de mer sont des indices ; le plateau
  (`Board`) est immuable et vit à part. On copie l'état à chaque coup (pas de défaire/refaire).
  Les accès passent par les champs et fonctions de `engine.hpp` pour pouvoir compacter plus tard.
- **Actions et événements** : valeurs étiquetées de taille fixe (`Tagged`), charge utile POD copiée
  par `memcpy`. Pas de `std::variant` ni de classes virtuelles. Une action = 64 octets (une ligne de
  cache), un événement = 48. Listes à capacité maximale (`SmallVec`), sans allocation.
- **Erreurs sans exception** : `ErrorCode apply(board, state, action, rng, sink)`. Chaque
  gestionnaire valide tout, puis modifie : une action illégale laisse l'état intact. Pour essayer un
  coup, on l'applique à une copie.
- **Hasard injecté** (`Rng`) : `Pcg32Rng` pour jouer ; `ReplayRng` rejoue les tirages enregistrés
  côté Python (le Mersenne Twister de Python n'est pas reproductible ici).
- **Événements par un puits** (`EventSink`) : `NullSink` pour la recherche (les événements
  disparaissent à la compilation), `EventLog` pour garder la liste.
- **Isofonctionnalité** : les tests Python sont portés en Catch2, et des **traces** de parties Python
  (`server/tests/core_trace.py` → `core/tests/data/*.json`) sont rejouées coup par coup : mêmes états
  (instantané canonique), mêmes événements. Les traces sont régénérées par
  `python -m tests.core_trace` ; un test pytest vérifie qu'elles sont à jour.
- **Python** : module `iraklia_core` (nanobind, `bindings/`). Python orchestre, C++ boucle : les
  opérations lourdes ne traversent pas la frontière à chaque coup.

**Divergences assumées avec le moteur Python**

- `OfferingsPaid.payments` est trié par joueur (Python suit l'ordre d'insertion des offrandes).
- `ReplaceCreature` : quand la pioche est vide, Python remélange la défausse avec un
  `random.Random(len(défausse))` à part (donc prévisible) ; le cœur utilise le hasard du jeu
  (`Rng::shuffle`). Les traces enregistrent le tirage de Python, le C++ le rejoue : même résultat
  dans les tests, mais pas la même source de hasard en production.
- Les textes `detail` des événements `CreatureEffect` sont reconstruits par `event_to_json` à partir
  de nombres : le cœur ne manipule pas de chaînes, mais produit les mêmes à l'envoi.
- Sphinx : les listes de pions à revendre sont limitées à 8 flottes et 8 troupes (le maximum en
  jeu) ; Python accepterait des listes plus longues mais elles seraient refusées de toute façon.
- Zéphyr (Sylphe) restera fidèle aux règles de Poséidon (ramassage et dépôt en route) : sa charge
  utile est la plus grosse, d'où les 64 octets par action.

**Jalons**

0. Plateau, état, hasard, événements, `new_game`, offrandes, début de cycle ✔
1. Phase d'actions : `EndTurn`, Apollon, fin de cycle, victoire, plusieurs cycles ✔
   (`game_traces.json` : parties de 4 cycles de 2 à 5 joueurs, plus des positions préparées pour
   les victoires, l'égalité, le seuil à 2 joueurs et Apollon à 4 PO ; `state_from_snapshot` recharge
   ces positions et refuse combat, figurines et Kraken tant qu'ils ne sont pas portés).
2. Recruter, construire, déplacer, combats. 2a ✔ : recruter (flottes, troupes, Prêtres,
   Philosophes) et construire, Métropoles comprises (`game_traces.json` : parties au hasard avec
   coups illégaux, positions préparées, scénarios scriptés pour les cas limites). Recruter une
   flotte sur une mer occupée ouvre un combat : refusé (`not_implemented`) jusqu'à 2b. 2b : déplacer
   et combats. 2b ✔ : déplacer des flottes (groupes, ramassage, dépôt) et des troupes (chaîne de
   flottes, prise d'une île vide, règle de la dernière île) ; 2c ✔ : combats (`state.battle` reste dans l'état
   entre deux coups tant qu'une retraite est à décider), assauts aux dés, `Retreat` (deux champs,
   `sea` ou `island`), `Stand`, recruter sur une mer occupée. Les figurines (Minotaure, Méduse,
   Polyphème) et le Kraken restent au jalon 3 : le cœur les refuse ou les assert.
   Jalon 3 en quatre temps : 3a ✔ piste, `BuyCreature` (prix, Temples, défausse), `ReplaceCreature`,
   effet des Parques seul ; 3b ✔ effets simples (Sirène, Pégase, Géant, Cyclope, Sphinx, Harpie, Griffon,
   Satyre, Dryade ; un achat qui échoue ne laisse rien derrière lui)  ;
   3c ✔ Sylphe et Chimère (la charge de Sylphe est compactée : 2 octets par case et par déplacement,
   jusqu'à 10 cases, pour tenir dans un `BasicEffect` que la Chimère peut contenir ; les nombres de
   flottes, ramassées ou laissées, vont jusqu'à 15) ; 3d figurines et Kraken. `Board`
   précalcule des masques de voisinage (`uint64` par case de mer) : la chaîne de flottes est un
   remplissage par opérations sur bits. 3. Créatures. 4. Génération directe des coups légaux
   (remplace le filtrage par essai de `server/src/iraklia/legal.py`). 5. Le serveur et le client
   passent au cœur C++ ; le moteur Python est retiré.
