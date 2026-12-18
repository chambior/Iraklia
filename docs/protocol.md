# Protocole Iraklia — version 1

**Transport** : WebSocket, messages binaires (`ws://` en dev, `wss://` derrière un reverse proxy en prod).
**Encodage** : MessagePack. Chaque message est une map :

| Champ  | Type   | Description                      |
|--------|--------|----------------------------------|
| `v`    | int    | Version du protocole (actuel : 1) |
| `type` | string | Type de message                   |
| …      |        | Champs propres au type            |

Un message mal formé ou de version inconnue reçoit un `error` ; la connexion reste ouverte.

## Messages

| type    | Sens            | Champs        | Rôle                          |
|---------|-----------------|---------------|-------------------------------|
| `ping`  | client → serveur | `seq: int`    | Test de liaison               |
| `pong`  | serveur → client | `seq: int`    | Réponse à `ping` (même `seq`) |
| `error` | serveur → client | `reason: str` | Rejet d'un message            |
| `get_board` | client → serveur | `players: int` | Demande la carte de ce nombre de joueurs (`error` si indisponible) |
| `board` | serveur → client | `board: map` | Carte au format de `docs/board.md` |

### Salon et partie

| type | Sens | Champs | Rôle |
|------|------|--------|------|
| `join` | client → serveur | `room: str`, `name: str`, `players: int` (défaut 5), `token?: str`, `rules?: map` | Rejoint (ou crée) le salon `room`, ou reprend sa place avec `token`. Une seule connexion par siège : la plus récente remplace l'ancienne. `rules` (variantes, `docs/rules.md` §8) ne sert qu'à la création du salon : un salon existant garde les siennes ; des règles invalides sont refusées (`error`). |
| `joined` | serveur → client | `room`, `seat: int`, `token: str`, `seats: [str\|nil]`, `started: bool`, `rules: map` | Place attribuée. **Conservez `token`** pour vous reconnecter. `seat` est votre numéro de joueur (1..N). `rules` : les règles complètes du salon (`rules_to_json`). |
| `lobby` | serveur → salon | `room`, `seats`, `started`, `rules`, `online?: [bool]`, `colors?: [[couleur, fond] \| null]` | Qui est assis, et (1.0.5) qui est connecté, par siège. Envoyé à tout le salon à chaque arrivée (l'arrivant compris), à chaque reconnexion avec un jeton, à chaque déconnexion et (1.0.9) à chaque changement de couleur. `online` absent : serveur d'avant la 1.0.5. `colors` (1.0.9) : par siège, la couleur choisie (`"#rrggbb"`) et le fond des pions (`"dark"` ou `"light"`), `null` : la couleur du siège ; absent : serveur plus ancien. |
| `set_color` | client → serveur | `color: str`, `backdrop?: str` (défaut `"dark"`) | (1.0.9) Sa couleur (`"#rrggbb"` ; vide : celle du siège) et le fond de ses pions (`"dark"` ou `"light"`). Refusée (`error`) si elle est mal formée ou trop proche de celle d'un autre joueur (distance RVB < 90) ; sinon tout le salon reçoit un `lobby`. Notée au journal (`color`), reprise après un redémarrage. |
| `action` | client → serveur | `action: map` | Une action de jeu (voir plus bas). |
| `undo` | client → serveur | `all?: bool` (défaut faux) | Annule son dernier coup du dieu en cours ; `all` : tous (« Recommencer le tour »). Voir plus bas, **Annulation du tour**. |
| `get_state` | client → serveur | — | Redemande l'état (après une reconnexion). |
| `update` | serveur → client | `events: [map]`, `state: map` | Ce qui vient de se passer et l'état **tel que ce joueur le voit**. |

**Reconnexion** : après une coupure, le client renvoie `join` avec son `token` dès que la connexion
revient (le client natif se reconnecte tout seul ; le client navigateur retente toutes les 3 s). Sans ce
`join`, le serveur ne sait pas à quel siège rattacher la nouvelle connexion et n'envoie rien.

La partie démarre toute seule quand toutes les places sont prises (`update` avec les événements de
début de partie). Le salon est limité aux nombres de joueurs pour lesquels une carte existe (aujourd'hui : 5).
Noms de salon : 1 à 32 caractères parmi `A-Z a-z 0-9 - _` ; noms de joueur : 1 à 24 caractères.

### Actions, événements, état

Un objet du moteur est une map `{"_": "NomDeClasse", champs…}` ; une case de mer `Hex` est `[x, y]` ;
une énumération (dieu, créature, bâtiment) est sa valeur texte ; un tuple est une liste ; un
dictionnaire dont les clés ne sont pas du texte (îles, cases) est une **liste de paires**
`[[clé, valeur], …]`. Les champs omis prennent leur valeur par défaut. Une action invalide (type
inconnu, champ en trop, mauvais type) renvoie `error` ; la partie n'est pas modifiée.

Actions acceptées : `PlaceBid`, `EndTurn`, `RecruitFleets`, `RecruitTroops`, `RecruitPriests`,
`RecruitPhilosophers`, `Build`, `MoveFleets` (avec des `FleetStep`), `MoveTroops`, `Retreat`,
`Stand`, `BuyCreature` (avec un des paramètres d'effet : `SirenEffect`, `PegasusEffect`,
`GiantEffect`, `CyclopsEffect`, `SphinxEffect`, `HarpyEffect`, `GriffinEffect`, `FatesEffect`,
`SatyrEffect`, `DryadEffect`, `SylphEffect`, `ChimeraEffect`, `FigurineEffect`, `PolyphemusEffect`,
`KrakenEffect`, ou `NoEffect`), `ReplaceCreature`, `FoundMetropolis`. **Achat sans effet** (règles
1.0.4, `mandatory_effects`) : `{"_": "NoEffect"}` vaut pour n'importe quelle carte, mais seulement si
son effet est impossible ou facultatif (Sphinx, Zéphyr) ; sinon l'achat est refusé
(`effect_required` : un effet possible est obligatoire). Dans une Chimère,
`{"_": "ChimeraEffect", "pick": carte, "effect": {"_": "NoEffect"}}` copie une carte dont l'effet est
impossible ; un `NoEffect` seul pour la Chimère n'est accepté que si la défausse est vide. Le champ `player` d'une action **doit être votre propre
numéro** de joueur, sinon `error`. Les définitions sont dans `core/include/iraklia/action.hpp` (lecture et écriture JSON : `core/src/json_io.cpp`)
et la règle dans `docs/rules.md`.

**Métropole après une conquête** : quand une action (débarquement, combat gagné, Pégase…) donne à
un joueur les 4 types de bâtiments, l'état porte `pending_metropolis` = son numéro (0 sinon ; champ
toujours présent dans `update.state`). Ce joueur doit alors envoyer
`{"_": "FoundMetropolis", "player": n, "metropolis_island": île, "remove": [[île, emplacement], …]}`
(mêmes champs que la Métropole de `Build` : `remove` vide si chaque type n'existe qu'une fois, sinon
exactement 4 emplacements, un par type). Tant que ce n'est pas fait, toute autre action est
refusée (« les 4 types de bâtiments sont réunis : il faut d'abord fonder la Métropole »). En retour :
l'événement `MetropolisCreated` (`player`, `island`) et `pending_metropolis` revient à 0.

**Dernière île : créatures à acheter** (règles 1.0.4, `docs/derniere-ile.md` §6) : quand un joueur prend
la dernière île d'un adversaire et que la preuve de fin de partie ne tient qu'avec la piste des
créatures vide, l'état porte `pending_clear_track` = son numéro (0 sinon ; champ toujours présent dans
`update.state`). Il ne peut alors qu'acheter les créatures restantes (`BuyCreature`, effet obligatoire
s'il est possible, sinon `NoEffect`), et fonder la Métropole due d'abord s'il en a une ; toute autre
action est refusée (`clear_track_pending`). Le champ revient à 0 quand la piste est vide. Jusqu'à la fin
de son tour, une action de ce joueur qui rouvrirait la partie, ou qui ouvrirait un combat, est refusée
(`last_island`) ; l'état porte alors `last_island_attacker` = son numéro (0 sinon ; champ toujours présent).

`SylphEffect` (Zéphyr) : `{"_": "SylphEffect", "moves": [{"from": [x, y], "to": [x, y], "count": n}, …]}`,
au plus 10 pas d'une case, joués dans l'ordre ; chaque pas donne un événement `FleetsMoved` dont le
chemin est la seule case d'arrivée. L'ancien format (des `MoveFleets` avec `FleetStep`, ramassage et
dépôt) est encore lu, pour les traces figées, et récrit en pas d'une case.

Événements : les types de `core/include/iraklia/events.hpp` (`BidPlaced`, `Recruited`, `FleetsMoved`,
`AssaultResolved`, `CreatureBought`, `GameWon`…), chacune avec son nom dans `_`.
`FigurinesCancelled` (règles 1.0.4) : `{"player": n, "island": île, "placed": créature, "removed": créature}`,
quand la figurine que `player` vient de poser annule celle qui était sur l'île (les deux cartes vont à la
défausse ; pas avec la variante `figurines_coexist`). Il précède le `CreatureEffect` de la figurine posée.
Kraken (1.0.7) : dans les `update` envoyés, le serveur ajoute au `CreatureEffect` du Kraken (acheté ou rejoué par
la Chimère) `"start": [x, y]` (case de plongée) et `"path": [[x, y], …]` (les cases avancées, dans l'ordre), tirés
du `KrakenEffect` de l'action, pour que les clients montrent le trajet. Le cœur ne les émet pas et le journal de
partie garde l'événement du cœur (sans ces champs) ; un client doit accepter leur absence.

**Annulation du tour** (1.0.5, `docs/annulation.md`) : pendant son tour de dieu, le joueur qui agit
envoie `{"type": "undo"}` (son dernier coup) ou `{"type": "undo", "all": true}` (tous ceux du dieu en
cours). Seuls les coups réversibles joués depuis le début du dieu, ou depuis le dernier coup
irréversible (dés, Griffon, carte retournée par Zeus, décision d'un autre joueur), s'annulent ; jamais
pendant les enchères ni après le passage au dieu suivant. Sinon : `error` (« rien à annuler », ou
« vous ne pouvez annuler que pendant votre tour de dieu »). En retour, **tous** les joueurs reçoivent
un `update` avec l'état restauré et un seul événement, émis par le serveur (pas par le moteur) :
`{"_": "TurnRewound", "player": n, "all": bool, "undone": k, "remaining": r, "actions": [{"seq": s, "action": a}, …]}`
— `all` vrai pour « Recommencer le tour », `undone` coups annulés, `remaining` encore annulables, `actions` les coups annulés du plus récent au
plus ancien (`seq` : leur ligne dans le journal, 0 sans journal). Le client efface alors sa sélection,
ses animations et ses aides calculées sur les coups annulés, et se réaffiche depuis l'état reçu.

État (`update.state`) : les champs de `GameState` sans la carte (demandez-la avec `get_board`), plus
`undo` (1.0.5) : nombre de coups que le joueur qui agit peut encore annuler (public, 0 hors d'un tour
de dieu), et `undo_after` : ce qui a fermé l'annulation pendant ce dieu, jusqu'où « tout annuler » ramène
— `"griffin"`, `"dice"` (un combat), `"draw"` (carte retournée par Zeus), `"decision"` (un autre joueur a
décidé), `"resume"` (partie reprise après un redémarrage du serveur), ou `nil` (le début du dieu).
Masqué pour chaque joueur : `creature_draw` et `gods_hidden` deviennent des **nombres** de cartes, et
le champ `gold` des autres joueurs vaut `nil`. Les offrandes, la défausse et les figurines sont publiques.

Chaque joueur de `players` porte aussi `temples_used` (1.0.4) : réductions de Temple qu'il a déjà
utilisées ce cycle (public : il se déduit des achats et des Temples perdus ; `docs/rules.md` §5,
Temple). Toujours 0 pour des règles d'avant la 1.0.4, où `turn.temple_discount_used` compte celles du
tour en cours ; en 1.0.4, `turn.temple_discount_used` reprend la valeur du joueur qui agit.

## À venir

Authentification (clé Ed25519, défi/signature : elle remplacera le jeton de siège), liste des salons,
spectateurs, abandon d'un joueur. Toute modification incompatible incrémente `v`.

Implémentations de référence : `server/src/iraklia/protocol.py`, `serial.py`, `hub.py`,
`client/src/protocol.hpp`.
