#pragma once

// Identifiants et énumérations du jeu. Tout tient sur un octet : l'état reste compact et
// trivialement copiable. L'ordre des énumérations est celui du moteur Python (`cards.py`) : il
// détermine le résultat des mélanges, donc la comparaison différentielle.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace iraklia {

using PlayerId = std::uint8_t;  // 1..5 ; 0 = personne / neutre
using IslandId = std::uint8_t;  // 1..15 ; 0 = aucune
using SeaIndex = std::uint8_t;  // indice dans Board::sea (0..63)

inline constexpr std::size_t kMaxPlayers = 5;
inline constexpr std::size_t kMaxIslands = 16;  // les identifiants d'îles vont de 1 à 15
inline constexpr std::size_t kMaxSea = 64;
inline constexpr std::size_t kMaxSlots = 4;  // emplacements de bâtiment par île
inline constexpr std::size_t kTrackSlots = 3;  // cases de la piste des créatures (4, 3, 2 PO)
inline constexpr SeaIndex kNoSea = 0xFF;   // « aucune case » (paramètre absent)
inline constexpr SeaIndex kBadSea = 0xFE;  // une case donnée qui n'est pas de la mer (refusée)

enum class God : std::uint8_t { apollo, poseidon, ares, zeus, athena };
inline constexpr std::size_t kGodCount = 5;
inline constexpr std::array<God, 4> kMainGods{God::poseidon, God::ares, God::zeus, God::athena};

enum class Creature : std::uint8_t {
    siren, pegasus, giant, chimera, cyclops, sphinx, sylph, minotaur, griffin,
    medusa, chiron, harpy, polyphemus, fates, satyr, dryad, kraken,
    none = 0xFF,
};
inline constexpr std::size_t kCreatureCount = 17;

enum class Building : std::uint8_t { none, port, fortress, temple, university, metropolis };

enum class Phase : std::uint8_t { offerings, actions, finished };

/// Ce que recrute un dieu (événement `Recruited`).
enum class Unit : std::uint8_t { fleet, troop, priest, philosopher };

inline constexpr std::size_t kMaxBid = 255;  // limite technique (octet) ; le plafond de jeu est dans Rules
inline constexpr std::uint16_t kStartingGold = 5;

// --- noms (protocole et traces) ------------------------------------------------------------

[[nodiscard]] std::string_view to_string(God god) noexcept;
[[nodiscard]] std::string_view to_string(Creature creature) noexcept;  // "none" pour Creature::none
[[nodiscard]] std::string_view to_string(Building building) noexcept;
[[nodiscard]] std::string_view to_string(Phase phase) noexcept;
[[nodiscard]] std::string_view to_string(Unit unit) noexcept;

[[nodiscard]] std::optional<God> god_from_string(std::string_view name) noexcept;
[[nodiscard]] std::optional<Creature> creature_from_string(std::string_view name) noexcept;
[[nodiscard]] std::optional<Building> building_from_string(std::string_view name) noexcept;
[[nodiscard]] std::optional<Phase> phase_from_string(std::string_view name) noexcept;

}  // namespace iraklia
