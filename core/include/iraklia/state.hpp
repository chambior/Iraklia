#pragma once

// État d'une partie : un struct plat, trivialement copiable, sans pointeur ni allocation.
// Copier un état = copier quelques centaines d'octets ; c'est ce que fait la recherche.
//
// Règles de conception :
//  - tout est adressé par indice (joueur, île, case de mer), le plateau vit à part (`Board`) ;
//  - aucun octet de remplissage (vérifié par static_assert) : l'égalité et le hachage par octets
//    sont exacts ;
//  - le reste du code n'accède à l'état que par ces champs et les fonctions de `engine.hpp`, pour
//    qu'une représentation plus compacte reste possible sans toucher aux bots.

#include <array>
#include <cstdint>
#include <type_traits>

#include "iraklia/small_vec.hpp"
#include "iraklia/types.hpp"

namespace iraklia {

struct PlayerState {
    std::uint16_t gold = 0;
    std::uint8_t priests = 0;
    std::uint8_t philosophers = 0;
    std::uint8_t temples_used = 0;  // réductions de Temple utilisées ce cycle (Rules::temple_once_per_cycle)
    std::uint8_t reserved = 0;      // octet libre (toujours 0) : pas de remplissage implicite
    friend constexpr bool operator==(const PlayerState&, const PlayerState&) = default;
};

/// Flottes ou troupes d'un joueur sur une case : (propriétaire, nombre) dans un octet.
class UnitStack {
public:
    constexpr UnitStack() = default;
    constexpr UnitStack(PlayerId owner, std::uint8_t count)
        : raw_(static_cast<std::uint8_t>((owner << 5) | count)) {}

    [[nodiscard]] constexpr PlayerId owner() const noexcept {
        return static_cast<PlayerId>(raw_ >> 5);
    }
    [[nodiscard]] constexpr std::uint8_t count() const noexcept {
        return static_cast<std::uint8_t>(raw_ & 0x1F);
    }
    [[nodiscard]] constexpr bool empty() const noexcept { return raw_ == 0; }

    friend constexpr bool operator==(const UnitStack&, const UnitStack&) = default;

private:
    std::uint8_t raw_ = 0;
};

struct Bid {
    PlayerId player = 0;  // 0 = pas d'offrande sur ce dieu
    std::uint8_t amount = 0;
    friend constexpr bool operator==(const Bid&, const Bid&) = default;
};

/// Joueur délogé qui doit miser sur un autre dieu (`player == 0` : personne).
struct Displaced {
    PlayerId player = 0;
    God god = God::apollo;
    std::uint8_t amount = 0;
    friend constexpr bool operator==(const Displaced&, const Displaced&) = default;
};

/// Place dans l'ordre d'action : (joueur, dieu qu'il joue).
struct ActionSlot {
    PlayerId player = 0;
    God god = God::apollo;
    friend constexpr bool operator==(const ActionSlot&, const ActionSlot&) = default;
};

struct TurnState {
    std::uint8_t recruited = 0;
    std::uint8_t temple_discount_used = 0;
    friend constexpr bool operator==(const TurnState&, const TurnState&) = default;
};

enum class BattleKind : std::uint8_t { none, sea, land };

/// Combat engagé (jalon suivant). `where` : indice de case de mer, ou identifiant d'île.
struct Battle {
    BattleKind kind = BattleKind::none;
    std::uint8_t where = 0;
    PlayerId attacker = 0;
    std::uint8_t attackers = 0;
    PlayerId defender = 0;
    PlayerId deciding = 0;  // joueur qui doit choisir : retraite ou combat ; 0 = personne
    friend constexpr bool operator==(const Battle&, const Battle&) = default;
};

struct Figurine {
    Creature creature = Creature::none;
    PlayerId player = 0;
    IslandId island = 0;
    friend constexpr bool operator==(const Figurine&, const Figurine&) = default;
};

struct State {
    std::array<PlayerState, kMaxPlayers> players{};
    std::uint16_t cycle = 0;

    std::uint8_t player_count = 0;
    Phase phase = Phase::offerings;

    std::array<PlayerId, kMaxIslands> island_owner{};  // 0 = neutre
    std::array<std::array<Building, kMaxSlots>, kMaxIslands> buildings{};
    std::array<std::uint8_t, kMaxIslands> extra_prosperity{};
    std::array<UnitStack, kMaxSea> fleets{};
    std::array<UnitStack, kMaxIslands> troops{};

    SmallVec<PlayerId, kMaxPlayers> turn_order{};  // ordre des offrandes du cycle
    std::array<Creature, kTrackSlots> creature_track{Creature::none, Creature::none, Creature::none};
    SmallVec<Creature, kCreatureCount> creature_draw{};
    SmallVec<Creature, kCreatureCount> creature_discard{};
    SmallVec<God, 4> gods_visible{};
    SmallVec<God, 4> gods_hidden{};

    std::array<Bid, kGodCount> bids{};  // indexé par God (Apollon n'est jamais dedans)
    SmallVec<PlayerId, kMaxPlayers> apollo_order{};
    std::uint8_t bid_cursor = 0;
    Displaced displaced{};
    SmallVec<ActionSlot, kMaxPlayers> action_order{};
    std::uint8_t action_cursor = 0;
    TurnState turn{};

    Battle battle{};
    SmallVec<Figurine, 4> figurines{};
    SeaIndex kraken = kNoSea;
    std::uint8_t winners = 0;  // masque de bits : bit (joueur - 1)
    /// Joueur qui doit fonder une Métropole après une conquête (`FoundMetropolis`) ; 0 = personne.
    /// Tant qu'il est armé, aucune autre action n'est acceptée.
    PlayerId pending_metropolis = 0;
    /// Joueur qui doit acheter toutes les créatures restantes de la piste après la prise d'une dernière île
    /// (docs/derniere-ile.md §6.2) ; 0 = personne. Tant qu'il est armé, il ne peut qu'acheter.
    PlayerId pending_clear_track = 0;
    /// Joueur qui a pris une dernière île pendant ce tour : ses actions suivantes, jusqu'à la fin de son
    /// tour, doivent garder la preuve que la partie se termine (§7) ; 0 = personne.
    PlayerId last_island_attacker = 0;
    std::uint8_t reserved = 0;  // octet libre (toujours 0) : la taille reste paire, sans remplissage implicite

    friend constexpr bool operator==(const State&, const State&) = default;

    [[nodiscard]] constexpr PlayerState& player(PlayerId id) { return players[id - 1]; }
    [[nodiscard]] constexpr const PlayerState& player(PlayerId id) const { return players[id - 1]; }
};

static_assert(std::is_trivially_copyable_v<State>);
static_assert(std::has_unique_object_representations_v<State>,
              "l'état ne doit contenir aucun octet de remplissage");
static_assert(sizeof(State) <= 512, "l'état doit rester petit : il est copié à chaque coup");

}  // namespace iraklia
