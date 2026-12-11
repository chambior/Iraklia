#pragma once

// Encodage d'une position en un vecteur de nombres, vue par un joueur (`perspective`) : ce que
// lit le réseau de valeur (`value_net.hpp`). Les joueurs sont rangés dans l'ordre relatif :
// d'abord le joueur lui-même, puis les suivants dans l'ordre des sièges. Les mêmes positions vues
// par deux joueurs donnent donc deux vecteurs différents. Toute modification de l'encodage rend
// les réseaux existants inutilisables : changer `kFeatureVersion`.

#include <array>
#include <cstddef>
#include <span>

#include "iraklia/board.hpp"
#include "iraklia/state.hpp"

namespace iraklia::bots {

inline constexpr std::uint32_t kFeatureVersion = 1;

inline constexpr std::size_t kGlobalFeatures = 4 + 1 + 3 + 1 + 4 + kTrackSlots * (kCreatureCount + 1) + 1;
inline constexpr std::size_t kPlayerFeatures = 1 + 12 + 4 + 2 + 5 + 1 + 5 + 1 + 1;
inline constexpr std::size_t kIslandFeatures = 6 + 1 + 5 + 1 + 1;
inline constexpr std::size_t kSeaFeatures = 6 + 1 + 1;
inline constexpr std::size_t kFeatureCount = kGlobalFeatures + kMaxPlayers * kPlayerFeatures +
                                             (kMaxIslands - 1) * kIslandFeatures + kMaxSea * kSeaFeatures;

using Features = std::array<float, kFeatureCount>;

/// Remplit `out` avec la position vue par `perspective` (1..joueurs).
void encode(const Board& board, const State& state, PlayerId perspective, Features& out);

}  // namespace iraklia::bots
