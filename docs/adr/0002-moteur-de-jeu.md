# ADR 0002 — Moteur de jeu

**Statut** : accepté

- **API** : `apply(state, action, rng) -> (state, events)`. Pur, sans I/O. Une action illégale lève
  `IllegalAction` sans rien modifier ; le serveur la transformera en message `error`.
- **État immuable** : `GameState` (dataclass figée), jamais muté ; chaque action produit un nouvel
  état. Les dictionnaires internes ne sont pas mutés après construction.
- **Hasard injecté** : tout tirage (pioche, dieux, ordre initial) passe par un `random.Random` fourni
  par l'appelant. À graine égale, la partie est rejouable à l'identique (tests, replays, bots).
- **Évènements** : le moteur renvoie la liste de ce qui s'est passé (`CycleStarted`, `BidPlaced`,
  `BidDisplaced`, `OfferingsPaid`, `ApolloIncome`, `GameWon`…). Les clients n'ont pas à déduire.
- **Le cycle s'enchaîne tout seul** : le dernier `EndTurn` d'un cycle vérifie la victoire puis
  ouvre le cycle suivant (créatures, dieux, revenus), évènements compris.
- **Périmètre actuel** : recruter (flottes, troupes, Prêtres, Philosophes) et construire, avec création
  automatique de Métropole (`moves.py`, `slots.py` : emplacements numérotés par île, la Métropole
  écrase les emplacements 0 et 1) ; cycle, piste des créatures, ordre des dieux (3 à 5 joueurs), revenus,
  offrandes (surenchère et chaîne de délogements), Apollon, victoire. Déplacements (`movement.py` : `MoveFleets` avec
  ramassage et dépôt en route, `MoveTroops` par chaîne de flottes, règle de la dernière île) ; un
  mouvement qui entre chez un adversaire enregistre un `Battle` dans `state.battle` et bloque toute
  autre action. Les combats (`combat.py`) se résolvent assaut par assaut avec décisions `Retreat`/`Stand`. Les 17 créatures s'achètent et se jouent (`creatures.py` pour les effets instantanés, `figurines.py` pour Minotaure, Méduse, Chiron, Polyphème et Kraken) ; d'ici là le tour d'actions d'un dieu
  se termine par `EndTurn`. Le jeu à 2 joueurs lève `NotImplementedError`.
- **Règles** : `docs/rules.md` est la référence ; chaque règle qui y figure a un test.
