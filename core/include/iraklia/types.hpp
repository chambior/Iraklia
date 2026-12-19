#pragma once

// Game identifiers and enumerations. Everything fits in a byte: the state stays compact and
// trivially copyable. Enumeration order matches the Python engine (`cards.py`): it determines
// the outcome of shuffles, hence the differential comparison.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace iraklia {

using PlayerId = std::uint8_t;  // 1..5; 0 = nobody / neutral
using IslandId = std::uint8_t;  // 1..15; 0 = none
using SeaIndex = std::uint8_t;  // index into Board::sea (0..63)

inline constexpr std::size_t kMaxPlayers = 5;
inline constexpr std::size_t kMaxIslands = 16;  // island ids range from 1 to 15
inline constexpr std::size_t kMaxSea = 64;
inline constexpr std::size_t kMaxSlots = 4;  // building slots per island
inline constexpr std::size_t kTrackSlots = 3;  // creature track slots (4, 3, 2 gold)
inline constexpr SeaIndex kNoSea = 0xFF;   // "no hex" (parameter absent)
inline constexpr SeaIndex kBadSea = 0xFE;  // a given hex that is not sea (rejected)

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

/// What a god recruits (`Recruited` event).
enum class Unit : std::uint8_t { fleet, troop, priest, philosopher };

inline constexpr std::size_t kMaxBid = 255;  // technical limit (byte); the gameplay cap is in Rules
inline constexpr std::uint16_t kStartingGold = 5;

// --- names (protocol and traces) ----------------------------------------------------------

[[nodiscard]] std::string_view to_string(God god) noexcept;
[[nodiscard]] std::string_view to_string(Creature creature) noexcept;  // "none" for Creature::none
[[nodiscard]] std::string_view to_string(Building building) noexcept;
[[nodiscard]] std::string_view to_string(Phase phase) noexcept;
[[nodiscard]] std::string_view to_string(Unit unit) noexcept;

[[nodiscard]] std::optional<God> god_from_string(std::string_view name) noexcept;
[[nodiscard]] std::optional<Creature> creature_from_string(std::string_view name) noexcept;
[[nodiscard]] std::optional<Building> building_from_string(std::string_view name) noexcept;
[[nodiscard]] std::optional<Phase> phase_from_string(std::string_view name) noexcept;

}  // namespace iraklia
