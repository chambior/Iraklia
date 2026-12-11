#pragma once

// Prix de recrutement et de construction : une seule table pour le moteur et pour le client (qui ne
// lie pas le cœur mais inclut cet en-tête seul). Le prix de la n-ième unité recrutée dans un tour
// est `prices[n]` ; le serveur reste l'arbitre.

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
inline constexpr std::uint8_t kMove = 1;  // un déplacement de flottes (Poséidon) ou de troupes (Arès)

/// Coût de `count` unités de plus quand `already` ont été recrutées ce tour ; rien si le tour n'en
/// permet pas autant (ou si les paramètres sont absurdes).
template <std::size_t N>
[[nodiscard]] constexpr std::optional<int> recruit_cost(const std::array<std::uint8_t, N>& prices, int already,
                                                        int count) {
    if (already < 0 || count < 1 || static_cast<std::size_t>(already + count) > N) return std::nullopt;
    int sum = 0;
    for (int i = already; i < already + count; ++i) sum += prices[static_cast<std::size_t>(i)];
    return sum;
}

}  // namespace iraklia::prices
