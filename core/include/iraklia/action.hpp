#pragma once

// Actions : un type valeur étiqueté de 64 octets (une ligne de cache), trivialement copiable.
// Les listes de paramètres (cases, îles…) ont une capacité maximale connue : pas d'allocation.

#include <cstdint>

#include "iraklia/small_vec.hpp"
#include "iraklia/tagged.hpp"
#include "iraklia/types.hpp"

namespace iraklia {

enum class ActionKind : std::uint8_t {
    place_bid,
    end_turn,
    recruit_fleets,
    recruit_troops,
    recruit_priests,
    recruit_philosophers,
    build,
    move_fleets,
    move_troops,
    retreat,
    stand,
    buy_creature,
    replace_creature,
    found_metropolis,
};

/// Miser sur un dieu (`amount` vaut 0 pour Apollon, qui est gratuit).
struct PlaceBid {
    static constexpr ActionKind kind = ActionKind::place_bid;
    PlayerId player = 0;
    God god = God::apollo;
    std::uint8_t amount = 0;
};

/// Terminer son tour d'actions. Le premier joueur d'Apollon indique l'île à bénir (`apollo_island`,
/// 0 pour aucune).
struct EndTurn {
    static constexpr ActionKind kind = ActionKind::end_turn;
    PlayerId player = 0;
    IslandId apollo_island = 0;
};

/// Poséidon : une flotte par case de mer indiquée (au plus 4 par tour).
struct RecruitFleets {
    static constexpr ActionKind kind = ActionKind::recruit_fleets;
    PlayerId player = 0;
    SmallVec<SeaIndex, 4> seas{};  // `kNoSea` : une case qui n'est pas de la mer (refusée)
};

/// Arès : une troupe par île indiquée (au plus 4 par tour).
struct RecruitTroops {
    static constexpr ActionKind kind = ActionKind::recruit_troops;
    PlayerId player = 0;
    SmallVec<IslandId, 4> islands{};
};

/// Zeus : des Prêtres (au plus 2 par tour).
struct RecruitPriests {
    static constexpr ActionKind kind = ActionKind::recruit_priests;
    PlayerId player = 0;
    std::uint8_t count = 0;
};

/// Athéna : des Philosophes (au plus 2 par tour). Chaque 4e devient une Métropole : une île à
/// indiquer pour chacune.
struct RecruitPhilosophers {
    static constexpr ActionKind kind = ActionKind::recruit_philosophers;
    PlayerId player = 0;
    std::uint8_t count = 0;
    SmallVec<IslandId, 2> metropolis_islands{};
};

/// Emplacement de bâtiment : île et numéro d'emplacement.
struct SlotRef {
    IslandId island = 0;
    std::uint8_t slot = 0;
};

/// Construire le bâtiment du dieu (2 PO). Si les 4 types sont réunis, une Métropole se crée sur
/// `metropolis_island` et un bâtiment de chaque type est retiré ; `remove` précise lesquels quand
/// un type existe en plusieurs exemplaires (vide, ou 4 emplacements).
struct Build {
    static constexpr ActionKind kind = ActionKind::build;
    PlayerId player = 0;
    IslandId island = 0;
    std::uint8_t slot = 0;
    IslandId metropolis_island = 0;  // 0 : aucune
    SmallVec<SlotRef, 4> remove{};
};

/// Un pas du groupe de flottes. À l'arrivée : on ramasse `pickup` flottes amies qui y sont, puis on
/// laisse `drop` flottes sur place.
struct FleetStep {
    SeaIndex to = 0;
    std::uint8_t pickup = 0;
    std::uint8_t drop = 0;
};

/// Poséidon : `count` flottes partent de `origin` et avancent d'au plus 3 cases (1 PO).
struct MoveFleets {
    static constexpr ActionKind kind = ActionKind::move_fleets;
    PlayerId player = 0;
    SeaIndex origin = 0;
    std::uint8_t count = 0;
    SmallVec<FleetStep, 3> steps{};
};

/// Arès : `count` troupes d'une île vers une autre, reliée par une chaîne de flottes amies (1 PO).
struct MoveTroops {
    static constexpr ActionKind kind = ActionKind::move_troops;
    PlayerId player = 0;
    IslandId origin = 0;
    IslandId destination = 0;
    std::uint8_t count = 0;
};

/// Abandonner le combat : vers une case de mer voisine (combat naval, `sea`) ou une île reliée par
/// des flottes amies (combat terrestre, `island`). L'autre champ reste à sa valeur « aucune ».
struct Retreat {
    static constexpr ActionKind kind = ActionKind::retreat;
    PlayerId player = 0;
    SeaIndex sea = kNoSea;
    IslandId island = 0;
};

/// Refuser de battre en retraite : le combat continue.
struct Stand {
    static constexpr ActionKind kind = ActionKind::stand;
    PlayerId player = 0;
};

// --- créatures -----------------------------------------------------------------------------
// Chaque créature a ses propres paramètres d'effet (une petite structure nommée). Un effet est un
// type valeur étiqueté, comme les actions : `BasicEffect` (tous sauf la Chimère) et `Effect`
// (la Chimère en plus : elle copie l'effet d'une carte de la défausse, donc en contient un).

enum class EffectKind : std::uint8_t {
    fates, siren, pegasus, giant, cyclops, sphinx, harpy, griffin, satyr, dryad, sylph, chimera,
    figurine, polyphemus, kraken,
};

/// Les Parques : le joueur touche ses revenus. Aucun paramètre.
struct FatesEffect {
    static constexpr EffectKind kind = EffectKind::fates;
    std::uint8_t reserved = 0;
};

/// Sirène : retire une flotte adverse isolée ; si la réserve est vide, `take_from` en cède une.
struct SirenEffect {
    static constexpr EffectKind kind = EffectKind::siren;
    SeaIndex target = 0;
    SeaIndex take_from = kNoSea;  // kNoSea : aucune ; kBadSea : une case qui n'est pas de la mer
};

/// Pégase : des troupes passent d'une île à une autre sans chaîne de flottes.
struct PegasusEffect {
    static constexpr EffectKind kind = EffectKind::pegasus;
    IslandId origin = 0;
    IslandId destination = 0;
    std::uint8_t count = 0;
};

/// Géant : détruit un bâtiment (pas une Métropole).
struct GiantEffect {
    static constexpr EffectKind kind = EffectKind::giant;
    IslandId island = 0;
    std::uint8_t slot = 0;
};

/// Cyclope : remplace un bâtiment du joueur par un autre type (Métropole possible, comme `Build`).
struct CyclopsEffect {
    static constexpr EffectKind kind = EffectKind::cyclops;
    IslandId island = 0;
    std::uint8_t slot = 0;
    Building building = Building::none;
    IslandId metropolis_island = 0;
    SmallVec<SlotRef, 4> remove{};
};

/// Sphinx : revend des pions, 2 PO pièce. Python accepte des listes de toute longueur ; on s'arrête
/// à 8 flottes et 8 troupes (le maximum en jeu).
struct SphinxEffect {
    static constexpr EffectKind kind = EffectKind::sphinx;
    SmallVec<SeaIndex, 8> fleets{};
    SmallVec<IslandId, 8> troops{};
    std::uint8_t priests = 0;
    std::uint8_t philosophers = 0;
};

/// Harpie : retire une troupe adverse d'une île.
struct HarpyEffect {
    static constexpr EffectKind kind = EffectKind::harpy;
    IslandId island = 0;
};

/// Griffon : vole la moitié de l'or d'un joueur.
struct GriffinEffect {
    static constexpr EffectKind kind = EffectKind::griffin;
    PlayerId target = 0;
};

/// Satyre : vole un Philosophe (le 4e devient une Métropole : `metropolis_island`).
struct SatyrEffect {
    static constexpr EffectKind kind = EffectKind::satyr;
    PlayerId target = 0;
    IslandId metropolis_island = 0;
};

/// Dryade : vole un Prêtre.
struct DryadEffect {
    static constexpr EffectKind kind = EffectKind::dryad;
    PlayerId target = 0;
};

/// Sylphe : jusqu'à 10 cases au total, réparties sur plusieurs déplacements de flottes (comme
/// Poséidon, sans limite de 3 cases ni PO). Pour que la Chimère puisse en contenir un, la charge est
/// compactée : 2 octets par case (`to`, ramassage et dépôt en demi-octets) et 2 par déplacement
/// (`origin`, nombre de flottes et nombre de cases en demi-octets) ; les valeurs vont jusqu'à 15.
struct SylphStep {
    SeaIndex to = 0;
    std::uint8_t loads = 0;  // ramassage << 4 | dépôt
    [[nodiscard]] static constexpr SylphStep pack(SeaIndex to, std::uint8_t pickup, std::uint8_t drop) noexcept {
        return {to, static_cast<std::uint8_t>(pickup << 4 | drop)};
    }
    [[nodiscard]] constexpr std::uint8_t pickup() const noexcept { return loads >> 4; }
    [[nodiscard]] constexpr std::uint8_t drop() const noexcept { return loads & 15U; }
    friend constexpr bool operator==(const SylphStep&, const SylphStep&) = default;
};

struct SylphLeg {
    SeaIndex origin = 0;
    std::uint8_t shape = 0;  // nombre de flottes << 4 | nombre de cases
    [[nodiscard]] static constexpr SylphLeg pack(SeaIndex origin, std::uint8_t count, std::uint8_t length) noexcept {
        return {origin, static_cast<std::uint8_t>(count << 4 | length)};
    }
    [[nodiscard]] constexpr std::uint8_t count() const noexcept { return shape >> 4; }
    [[nodiscard]] constexpr std::uint8_t length() const noexcept { return shape & 15U; }
    friend constexpr bool operator==(const SylphLeg&, const SylphLeg&) = default;
};

inline constexpr std::size_t kSylphCells = 10;

struct SylphEffect {
    static constexpr EffectKind kind = EffectKind::sylph;
    SmallVec<SylphLeg, kSylphCells> legs{};   // un déplacement par entrée
    SmallVec<SylphStep, kSylphCells> steps{};  // les cases de tous les déplacements, bout à bout
};

/// Minotaure, Méduse ou Chiron : on pose la figurine sur l'île de son choix.
struct FigurineEffect {
    static constexpr EffectKind kind = EffectKind::figurine;
    Creature creature = Creature::none;
    IslandId island = 0;
};

/// Polyphème : pose la figurine puis repousse les flottes du rivage, une case de destination pour
/// chaque case occupée (`kNoSea` : flotte détruite, seulement si aucun déplacement n'est possible).
/// Aucune île n'a plus de 9 cases de mer voisines sur les plateaux actuels ; 12 laisse de la marge.
struct Push {
    SeaIndex origin = 0;
    SeaIndex destination = kNoSea;
    friend constexpr bool operator==(const Push&, const Push&) = default;
};

struct PolyphemusEffect {
    static constexpr EffectKind kind = EffectKind::polyphemus;
    IslandId island = 0;
    SmallVec<Push, 12> pushes{};
};

/// Kraken : pose le monstre en `start`, puis le fait avancer le long de `path` (1 PO par case).
struct KrakenEffect {
    static constexpr EffectKind kind = EffectKind::kraken;
    SeaIndex start = 0;
    SmallVec<SeaIndex, 16> path{};
};

using BasicEffect = Tagged<EffectKind, 48, 1>;
using Effect = Tagged<EffectKind, 50, 1>;

/// Chimère : copie l'effet d'une créature de la défausse (`pick`) avec les paramètres de celle-ci.
/// La Chimère ne s'imite pas elle-même, donc l'effet copié n'est jamais une Chimère.
struct ChimeraEffect {
    static constexpr EffectKind kind = EffectKind::chimera;
    Creature pick = Creature::none;
    BasicEffect effect{};
};

/// Acheter la créature de la case `slot` de la piste (0, 1, 2 : 4, 3, 2 PO) et appliquer son effet.
struct BuyCreature {
    static constexpr ActionKind kind = ActionKind::buy_creature;
    PlayerId player = 0;
    std::uint8_t slot = 0;
    Effect effect{};
};

/// Zeus : 1 PO, défausse une créature visible et la remplace par la pioche.
struct ReplaceCreature {
    static constexpr ActionKind kind = ActionKind::replace_creature;
    PlayerId player = 0;
    std::uint8_t slot = 0;
};

/// Fonder la Métropole due après une conquête (`State::pending_metropolis`) : le joueur a pris une
/// île et possède ainsi les 4 types de bâtiments. Comme pour `Build` : la Métropole se pose sur
/// `metropolis_island` et un bâtiment de chaque type est retiré ; `remove` précise lesquels quand
/// un type existe en plusieurs exemplaires (vide, ou 4 emplacements).
struct FoundMetropolis {
    static constexpr ActionKind kind = ActionKind::found_metropolis;
    PlayerId player = 0;
    IslandId metropolis_island = 0;
    SmallVec<SlotRef, 4> remove{};
};

using Action = Tagged<ActionKind, 64, 64>;
static_assert(sizeof(Action) == 64, "une action tient dans une ligne de cache");

}  // namespace iraklia
