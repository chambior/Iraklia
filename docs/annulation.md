# Annulation du tour (1.0.5) — conception validée

Statut : conception validée par l'utilisateur le 13/12/2026, codée pour la 1.0.5 : classement des coups
dans le cœur (`core/include/iraklia/undo.hpp`, tests `core/tests/test_undo.cpp`), pile et journal au
serveur (`Room.undo`, tests `server/tests/test_undo.py`), message `undo` et événement `TurnRewound`
(`docs/protocol.md`), Ctrl+Z et boutons « Annuler » / « Recommencer le tour » dans le client.

## Principe

- Pendant qu'il joue un dieu, le joueur annule ses actions **une par une** (Ctrl+Z), de la plus
  récente à la plus ancienne.
- On remonte au plus loin jusqu'au **début du dieu en cours**, ou jusqu'à l'état **juste après la
  dernière action irréversible** si une a eu lieu depuis.
- Le bouton **« Recommencer le tour »** ramène d'un coup à ce point.
- **Jamais pendant les enchères.** Plus aucune annulation possible dès qu'on passe au dieu suivant.
- **Pas de limite** au nombre d'annulations par tour.

## Actions irréversibles

Règle unique : **une action est irréversible si elle a révélé une information à quelqu'un, ou si elle
a fait décider un autre joueur.**

Irréversibles :

- les lancers de dés (combats) ;
- le Griffon : l'or de la cible est révélé ;
- la carte retournée par Zeus ;
- tout ce qui a fait prendre une décision à un autre joueur, par exemple une retraite.

Réversibles :

- le remélange de la Chimère : les cartes restent face cachée, rien n'est pioché ni révélé (la vue
  d'un joueur ne donne que le nombre de cartes de la pioche, `core/src/json_io.cpp`) ;
- le Sphinx ;
- un remélange de pioche suivi d'une carte révélée par Zeus reste irréversible, à cause de cette
  carte.

Pour tout autre cas, appliquer la règle unique.

## Serveur

- Une **pile de sauvegardes d'état**, une sauvegarde par action réversible.
- Annuler : dépiler et restaurer l'état sauvegardé.
- La pile est **vidée** à chaque action irréversible et au passage au dieu suivant.
- Elle vit **en mémoire vive seulement**, pas dans la sauvegarde de la partie : elle est vide après
  une reprise de partie (redémarrage du serveur).
- **L'état du hasard n'est pas sauvegardé.** Le hasard révélé (dés, carte de Zeus) est irréversible,
  donc jamais annulé : on ne peut pas relancer les dés. Un remélange caché peut être refait
  autrement, ce qui ne donne aucun avantage puisqu'il ne révèle rien.

## Journal de partie

- Chaque annulation y est écrite, avec :
  - qui annule ;
  - quelle action est annulée ;
  - à quel moment ;
  - l'état auquel on revient, décrit.
- **Les coups annulés restent dans le journal.**
- But : rejouer tout le déroulement de la partie, notamment pour les bots qui analysent.
- Conséquence pour la reprise (`Room.restore`) : le hasard avance aussi pendant les coups annulés.
  Le rejeu applique donc chaque coup, y compris ceux qui seront annulés, puis chaque annulation
  dans l'ordre du journal ; c'est ce qui redonne la même partie.

## Clients

- Nouvel événement **`TurnRewound`** (qui annule, jusqu'où), envoyé dans une mise à jour ordinaire
  qui porte l'état restauré. Ajouté des deux côtés, dans `docs/protocol.md`, avec un test.
- À la réception, le client efface la sélection en cours, les animations et les aides de la piste
  calculées à partir des coups annulés, puis se réaffiche depuis l'état reçu.
- Un **toast « retour en arrière »**, mis dans l'historique.
- Dans l'historique, les annonces des coups annulés restent visibles, **grisées**.
- Le client web partage ce code : vérifier Ctrl+Z et le bouton dans le navigateur.

## Tests (exigence : des tests béton)

Aucune partie n'est livrée sans ses tests. Au minimum :

- **Cœur (Catch2)** : pour chaque action, si elle est réversible ou non, en suivant la règle unique.
  - Dés, Griffon, carte de Zeus et retraite sont irréversibles.
  - Remélange de la Chimère et Sphinx sont réversibles.
  - Chimère qui copie une carte irréversible, par exemple le Griffon : irréversible.
  - Un combat ouvert par Pégase est irréversible dès le premier lancer de dés.
- **Serveur (pytest)** :
  - Annuler une action redonne exactement l'état d'avant, comparé champ par champ : vue de chaque
    joueur et état complet.
  - Plusieurs annulations de suite remontent dans l'ordre inverse. « Recommencer le tour » revient
    au même état que N annulations.
  - Annuler est refusé :
    - pendant les enchères ;
    - après une action irréversible, pour les actions qui la précèdent ;
    - après le passage au dieu suivant ;
    - par un autre joueur que celui qui joue ;
    - quand il n'y a rien à annuler.
  - La pile est vide après une reprise de partie.
- **Journal** : une partie avec des annulations, rejouée depuis son journal, redonne le même état
  final et les mêmes événements. Les coups annulés et les lignes d'annulation y figurent avec tous
  leurs champs.
- **Hasard** : après une annulation, les dés et les cartes déjà révélés ne changent jamais. Un
  remélange caché refait peut différer, sans que le joueur en voie quoi que ce soit.
- **Protocole** : `TurnRewound` et le message de demande d'annulation, encodés et décodés des deux
  côtés (tests des deux côtés, comme les autres messages).
- **Client** :
  - à la réception de `TurnRewound`, la sélection, les animations et les aides sont effacées ;
  - le toast est ajouté à l'historique ;
  - les annonces annulées sont grisées.
- **Partie aléatoire (fuzz)** : des parties jouées par des bots qui annulent au hasard.
  - Après chaque annulation, l'état doit être identique à la sauvegarde.
  - Les parties doivent se terminer et se rejouer depuis leur journal.
- **Bots** : `netbot` continue de jouer correctement après un `TurnRewound` reçu d'un autre
  joueur.

## Points annexes

- Nouveau message client → serveur pour demander l'annulation (et « Recommencer le tour ») :
  ajouté des deux côtés, dans `docs/protocol.md`, avec un test.
- `netbot` doit accepter un `TurnRewound` sans en faire lui-même : il repart de l'état reçu.
  Prévenir la session des bots.
- Le moteur (`core/`) doit dire si la dernière action était irréversible, pour que le serveur sache
  quand vider la pile ; règle décrite dans `docs/rules.md` et testée (Catch2).
