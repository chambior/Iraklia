#pragma once

// Réseau de valeur : un perceptron multicouche (ReLU entre les couches, sigmoïde à la fin) qui
// estime, à partir de `encode` (features.hpp), la part de victoire du joueur dont c'est le point de
// vue. Entraîné par `nn/train.py` sur des parties de `iraklia-selfplay` ; l'inférence est ici, en
// C++, sur le CPU.
//
// Format du fichier (petit-boutiste) : "IRVN", version de l'encodage (u32), nombre de couches (u32),
// puis pour chaque couche : entrées (u32), sorties (u32), poids (float32, sorties x entrées, ligne
// par sortie), biais (float32, sorties).

#include <expected>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "iraklia/bots/features.hpp"

namespace iraklia::bots {

class ValueNet {
public:
    [[nodiscard]] static std::expected<std::shared_ptr<const ValueNet>, std::string> load(
        const std::filesystem::path& file);

    /// Part de victoire estimée (0 à 1) pour le joueur du point de vue de `features`.
    [[nodiscard]] double predict(const Features& features) const;

    struct Layer {
        std::size_t inputs = 0;
        std::size_t outputs = 0;
        std::vector<float> weights;  // outputs x inputs
        std::vector<float> bias;
    };
    [[nodiscard]] const std::vector<Layer>& layers() const { return layers_; }

private:
    std::vector<Layer> layers_;
    std::vector<float> first_by_input_;  // 1re couche transposée (entrées x sorties) : on saute les entrées nulles
};

}  // namespace iraklia::bots
