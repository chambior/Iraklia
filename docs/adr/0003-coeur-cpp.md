# ADR 0003 — Cœur de règles en C++

**Statut** : réalisé (jalons 0 à 5 : le serveur joue avec le cœur, le moteur Python est retiré)

**Pourquoi** : les bots à recherche (MCTS) et un éventuel entraînement demandent des millions de
coups ; le moteur Python fait ≈ 60 000 `apply`/s. Un cœur C++ partagé par le client, le serveur
(module Python) et les bots supprime aussi les copies des règles que le client recopie
(coûts : `core/include/iraklia/prices.hpp`).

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
- **Isofonctionnalité** : les tests Python ont été portés en Catch2, et des **traces** de parties
  Python (`core/tests/data/*.json`) sont rejouées coup par coup : mêmes états (instantané
  canonique), mêmes événements, mêmes coups légaux. Depuis le retrait du moteur Python (5d) les
  traces sont **figées** : elles ont été générées par `server/tests/core_trace.py` au commit
  `ae3108e` (`git show ae3108e:server/tests/core_trace.py`, avec le moteur Python de ce commit).
  Elles restent la référence du comportement d'origine ; une règle changée à partir de maintenant
  l'est dans le cœur, avec un test Catch2, et les traces qu'elle contredit sont corrigées à la main.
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
  utile est la plus grosse, d'où les 64 octets par action. *Remplacé depuis : le Zéphyr est une suite
  de 10 pas d'une case au plus (`SylphMove`), voir `docs/rules.md` §7 ; les traces figées dans l'ancien
  format sont relues et récrites en pas, et seul l'état obtenu y est comparé.*

**Jalons**

0. Plateau, état, hasard, événements, `new_game`, offrandes, début de cycle ✔
1. Phase d'actions : `EndTurn`, Apollon, fin de cycle, victoire, plusieurs cycles ✔
   (`game_traces.json` : parties de 4 cycles de 2 à 5 joueurs, plus des positions préparées pour
   les victoires, l'égalité, le seuil à 2 joueurs et Apollon à 4 PO ; `state_from_snapshot` recharge
   ces positions).
2. Recruter, construire, déplacer, combats ✔. 2a : recruter (flottes, troupes, Prêtres,
   Philosophes) et construire, Métropoles comprises (`game_traces.json` : parties au hasard avec
   coups illégaux, positions préparées, scénarios scriptés pour les cas limites). 2b : déplacer des
   flottes (groupes, ramassage, dépôt) et des troupes (chaîne de flottes, prise d'une île vide,
   règle de la dernière île). 2c : combats (`state.battle` reste dans l'état entre deux coups tant
   qu'une retraite est à décider), assauts aux dés, `Retreat` (deux champs, `sea` ou `island`),
   `Stand`, recruter sur une mer occupée. `Board` précalcule des masques de voisinage (`uint64` par
   case de mer) : la chaîne de flottes est un remplissage par opérations sur bits.
3. Créatures ✔, en quatre temps. 3a : piste, `BuyCreature` (prix, Temples, défausse),
   `ReplaceCreature`, effet des Parques. 3b : effets simples (Sirène, Pégase, Géant, Cyclope,
   Sphinx, Harpie, Griffon, Satyre, Dryade ; un achat qui échoue ne laisse rien derrière lui).
   3c : Sylphe et Chimère (la charge de Sylphe est compactée : 2 octets par case et par
   déplacement, jusqu'à 10 cases, pour tenir dans un `BasicEffect` que la Chimère peut contenir ;
   les nombres de flottes ramassées ou laissées vont jusqu'à 15). 3d : figurines (Minotaure,
   Méduse, Chiron, Polyphème) et Kraken, avec les règles qui en dépendent (défense du Minotaure,
   troupes immobilisées, île protégée, rivage et mer interdits, figurines reprises au début du tour
   de leur propriétaire). Toutes les créatures sont portées et `state_from_snapshot` n'a plus de
   restriction.
4. Coups légaux ✔ (`legal.hpp`, `legal.cpp`). Même principe et mêmes simplifications que
   `server/src/iraklia/legal.py` : un recrutement par unité, des déplacements de flottes sans
   ramassage ni dépôt (Sylphe : un seul déplacement), un seul pion pour le Sphinx, Polyphème qui
   repousse vers la première case libre, Kraken posé sur des flottes adverses ; tout coup produit
   est légal, mais certains coups légaux ne sont pas produits. Le générateur énumère les candidats
   avec des masques de bits (plus courts chemins par file d'attente, comme `reachable_in`), écarte
   ceux qui sont impossibles à coup sûr (créature trop chère), puis les **essaie sur une copie de
   l'état** avec `apply` : les règles de légalité ne sont écrites qu'à un endroit. Mesuré : environ
   2 µs par appel, contre 340 µs en Python. La liste est un tampon fourni par l'appelant
   (`ActionList`, 1024 actions ; `truncated()` si elle déborde, ce qui n'arrive pas dans les
   traces : 305 coups au plus). Les traces portent les coups légaux de `legal.py` après chaque coup
   (`legal`) : le test compare les deux ensembles (aucun coup en trop ou manquant, aucun doublon).
5. Le serveur et le client passent au cœur C++ ; le moteur Python est retiré. En quatre temps :
   5a ✔ le module `iraklia_core` joue une partie entière (`State.apply`, `legal_actions`,
   `current_player`, `view(joueur)`, `copy`, `state_from_snapshot`) ; actions, événements et vues
   passent en JSON, dans le format du protocole (`action_to_json` et `state_view` reproduisent
   l'écriture de `serial.py`, vérifiées contre Python) ; un refus lève `IllegalAction` (sous-classe
   de `ValueError`) sans consommer de tirage. 5b ✔ le serveur joue avec le module : `Room` garde une
   partie du cœur (graine PCG32, enregistrée dans le journal avec `rng: "pcg32"`), le hub lui passe
   les actions JSON telles que le client les envoie et lui demande la vue de chaque joueur ; le
   module est cherché dans `build-core/bindings` s'il n'est pas installé (`iraklia/_core.py`), et la CI
   le compile avant les tests du serveur. Les robots restent des clients réseau. 5c ✔ le client partage avec le cœur ce qui peut l'être
   sans changer de modèle : les prix (`prices.hpp`, en-tête seul inclus par le client) ; la fiche des
   créatures est vérifiée par les tests du cœur. Le client garde son propre modèle de plateau et de
   chemins : il ne voit que la vue du protocole (PO des autres et pioche cachés), pas un `State`, et
   ses types (`Hex`, `Board`) ne sont pas ceux du cœur ; les unifier toucherait une centaine
   d'endroits de l'interface pour un gain faible, à reprendre si le client doit un jour calculer les
   coups légaux lui-même ; 5d ✔ le moteur Python est retiré (`engine`, `moves`, `combat`, `creatures`,
   `figurines`, `movement`, `cycle`, `state`, `events`, `queries`, `pathfinding`, `legal`, `slots`,
   `serial`, `cards`, `errors` et leurs tests ; `tools/bench_engine.py`). Les traces de tests sont
   figées, ainsi que les fichiers de référence du client (`client/tests/data/state_p1.json`,
   `paths.json`) ; le seuil de couverture de 100 % ne vise plus que le code Python restant (réseau,
   salons, robots). Le serveur reste en Python au-dessus du cœur : à revoir si besoin.
