# Extensions : pistes pour plus tard

Rien de ceci n'est implémenté. Document de cadrage, rédigé à partir des aides de jeu et des livrets
(références locales sous `docs/private/` ou ignorées par git, jamais commitées). Aucun texte de
règle n'est recopié ici : seulement l'inventaire et ce que cela implique pour le moteur.

## Hadès

- **Dieu** : Hadès (recruter des morts-vivants, construire une Nécropole, déplacer troupes et/ou flottes).
- **Prêtresses** (nouvelle ressource, liée à l'entretien des héros et aux créatures durables).
- **Faveurs divines** : 9 (Artémis, Aphrodite, Dionysos, Déméter, Hestia, Héra, Héphaïstos,
  Hermès, Hécate) ; entrent dans la mise à jour de la piste des dieux.
- **Héros** : 6 (Achille, Ulysse, Hector, Persée, Midas, Penthésilée) avec un pouvoir militaire et un
  pouvoir sacrificiel ; recrutés comme des créatures, mais ce n'en sont pas.
- **Objets magiques** : 10 cartes jouables à des moments précis du tour.
- **Créatures** : 4 nouvelles (Cerbère, Charon, Érinyes, Empousa), plus Manticore ; une carte
  Chiron remplace celle du jeu de base, et sa protection s'étend aux nouvelles créatures.
- **Bâtiments** : Nécropole, Théâtre (joker pour construire une Métropole).
- **Cycle** : une phase d'entretien des héros dans les revenus ; la « menace d'Hadès » avance au fil des cycles.

## Titans

- **Dieu** : Kronos (recruter un Titan, construire un Titan ou un bâtiment d'un dieu placé au-dessus de lui).
- **Joueurs** : jusqu'à 6, avec un plateau supplémentaire.
- **Artefacts divins** : 5 (Sandales ailées, Caducée, Kunée, Foudre de Zeus, Grande corne
  d'abondance), chacun donne 1 PO de revenu ; en posséder les 5 donne la victoire immédiate.
- **Métropoles spécialisées** : 5 (militaire, maritime, religieuse, culturelle, commerciale) ; les deux
  premiers joueurs à en bâtir une choisissent parmi celles encore disponibles.
- **Jeu en équipe** : règles propres aux parties par équipes.

## Autre jeu de cartes présent dans la compilation d'aides

Une partie de la compilation parle d'« Égyptiens » (Phénix, Momie, Sphinx, Scarabée, Scorpion,
Guivre, Éléphant) avec une « attaque spéciale ». Je n'ai pas trouvé de livret officiel : à
confirmer (extension, promo ou création de fan) avant de s'en servir.

## Monuments

Livret non lu (le site hébergeant le PDF a refusé la connexion). À récupérer à la main si besoin.

## Ce que cela implique pour le moteur

Les extensions se branchent à ces endroits du cycle ; le moteur actuel doit les laisser ouverts :

1. **Piste des créatures** : cartes de nature différente (héros, créatures à figurine, « Attaque spéciale »).
2. **Piste des dieux** : dieux supplémentaires (Hadès, Kronos), faveurs divines, réorganisation (Palais de l'Olympe).
3. **Revenus** : sources de revenu supplémentaires (artefacts, Nécropole, Métropole commerciale, entretien des héros).
4. **Offrandes** : effets qui les perturbent (Foudre de Zeus, Ceinture d'Aphrodite).
5. **Actions de dieu** : types d'unités nouveaux (morts-vivants, Titans) et bâtiments nouveaux.
6. **Combat** : modificateurs de dés, relances, pouvoirs militaires de héros, objets joués en plein assaut.
7. **Victoire** : conditions alternatives (5 artefacts), nombre de Métropoles variable, parties à 6 et par équipes.

Principe retenu : les cartes, dieux et bâtiments sont des **données**, et chaque effet est
une fonction enregistrée, sans `if` sur les noms dans le cycle.
