#pragma once

// Recruitment and building prices: a single table for the engine and the client (which does not
// link the core but includes this header alone). The price of the n-th unit recruited in a turn
// is `prices[n]`; the server remains the referee.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace iraklia::prices {

inline constexpr std::array<std::uint8_t, 4> kFleet{0, 1, 2, 3};
inline constexpr std::array<std::uint8_t, 4> kTroop{0, 2, 3, 4};
inline constexpr std::array<std::uint8_t, 2> kPriest{0, 4};
inline constexpr std::array<std::uint8_t, 2> kPhilosopher{0, 4};
inline constexpr std::uint8_t kBuild = 2;
inline constexpr std::uint8_t kMove = 1;  // one fleet move (Poseidon) or troop move (Ares)

/// Cost of `count` more units when `already` have been recruited this turn; nothing if the turn
/// does not allow that many (or if the parameters are nonsensical).
template <std::size_t N>
[[nodiscard]] constexpr std::optional<int> recruit_cost(const std::array<std::uint8_t, N>& prices, int already,
                                                        int count) {
    if (already < 0 || count < 1 || static_cast<std::size_t>(already + count) > N) return std::nullopt;
    int sum = 0;
    for (int i = already; i < already + count; ++i) sum += prices[static_cast<std::size_t>(i)];
    return sum;
}

}  // namespace iraklia::prices
