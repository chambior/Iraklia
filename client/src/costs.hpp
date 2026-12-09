// Prix de recrutement (miroir de server/src/iraklia/moves.py : FLEET_PRICES, TROOP_PRICES, ...).
// Le prix de la n-ième unité recrutée dans un tour est prices[n] ; le serveur reste l'arbitre.
#pragma once
#include <array>
#include <optional>

namespace iraklia {

inline constexpr std::array<int, 4> kFleetPrices{0, 1, 2, 3};
inline constexpr std::array<int, 4> kTroopPrices{0, 2, 3, 4};
inline constexpr std::array<int, 2> kPriestPrices{0, 4};
inline constexpr std::array<int, 2> kPhilosopherPrices{0, 4};
inline constexpr int kBuildCost = 2;

// Coût de `count` unités de plus quand `already` ont été recrutées ; nullopt si le tour n'en permet pas autant.
template <std::size_t N>
std::optional<int> recruit_cost(const std::array<int, N>& prices, int already, int count) {
    if (already < 0 || count < 1 || static_cast<std::size_t>(already + count) > N) return std::nullopt;
    int sum = 0;
    for (int i = already; i < already + count; ++i) sum += prices[static_cast<std::size_t>(i)];
    return sum;
}

}  // namespace iraklia
