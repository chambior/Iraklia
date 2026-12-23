#pragma once

// Encodage d'une position en un vecteur de nombres, vue par un joueur (`perspective`) : ce que
// lit le réseau de valeur (`value_net.hpp`). Les joueurs sont rangés dans l'ordre relatif :
// d'abord le joueur lui-même, puis les suivants dans l'ordre des sièges. Les mêmes positions vues
// par deux joueurs donnent donc deux vecteurs différents. Toute modification de l'encodage rend
// les réseaux existants inutilisables : changer `kFeatureVersion`.
//
// Version 2 : la version 1, suivie de valeurs en plus pour les positions de mises (la défausse, puis par
// joueur : second pion à 2 joueurs, pions à poser, délogé, rang sur Apollon, second dieu joué, Temples). Un
// réseau de version 1 lit le début du vecteur et reste donc utilisable ; `nn/train.py --init` l'élargit (les
// entrées en plus partent de zéro).
//
// Version 3 : la version 2, suivie des entrées de menace, des croisements que le réseau ne fait pas seul. Globales :
// Pégase à portée, Cyclope à portée (sur la piste, ou en défausse avec la Chimère sur la piste). Par joueur : la
// plus faible garnison sur une de ses Métropoles, une Métropole gardée par une troupe au plus, sa part de l'or en
// jeu, peut-il surenchérir sur tout le monde, et de combien. Les réseaux de version 1 et 2 restent lus de même.

#include <array>
#include <cstddef>
#include <span>

#include "iraklia/board.hpp"
#include "iraklia/state.hpp"

namespace iraklia::bots {

inline constexpr std::uint32_t kFeatureVersion = 3;

inline constexpr std::size_t kGlobalFeatures = 4 + 1 + 3 + 1 + 4 + kTrackSlots * (kCreatureCount + 1) + 1;
inline constexpr std::size_t kPlayerFeatures = 1 + 12 + 4 + 2 + 5 + 1 + 5 + 1 + 1;
inline constexpr std::size_t kIslandFeatures = 6 + 1 + 5 + 1 + 1;
inline constexpr std::size_t kSeaFeatures = 6 + 1 + 1;
inline constexpr std::size_t kFeatureCountV1 = kGlobalFeatures + kMaxPlayers * kPlayerFeatures +
                                               (kMaxIslands - 1) * kIslandFeatures + kMaxSea * kSeaFeatures;
inline constexpr std::size_t kExtraGlobalFeatures = kCreatureCount;                // créatures en défausse
inline constexpr std::size_t kExtraPlayerFeatures = 5 + 1 + 1 + 1 + 1 + 5 + 1 + 1;  // voir features.cpp
inline constexpr std::size_t kFeatureCountV2 = kFeatureCountV1 + kExtraGlobalFeatures + kMaxPlayers * kExtraPlayerFeatures;
inline constexpr std::size_t kThreatGlobalFeatures = 2;
inline constexpr std::size_t kThreatPlayerFeatures = 5;
inline constexpr std::size_t kFeatureCount = kFeatureCountV2 + kThreatGlobalFeatures + kMaxPlayers * kThreatPlayerFeatures;

/// Nombre d'entrées d'un encodage de version donnée (0 : version inconnue). Chaque version prolonge la précédente.
[[nodiscard]] constexpr std::size_t feature_count_of(std::uint32_t version) {
    return version == 1 ? kFeatureCountV1 : version == 2 ? kFeatureCountV2 : version == 3 ? kFeatureCount : 0;
}

using Features = std::array<float, kFeatureCount>;

/// Remplit `out` avec la position vue par `perspective` (1..joueurs).
void encode(const Board& board, const State& state, PlayerId perspective, Features& out);

}  // namespace iraklia::bots
