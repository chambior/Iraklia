#include "iraklia/bots/value_net.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>

namespace iraklia::bots {

namespace {

bool read_u32(std::ifstream& in, std::uint32_t& value) {
    return static_cast<bool>(in.read(reinterpret_cast<char*>(&value), sizeof(value)));
}

constexpr std::size_t kMaxWidth = 1024;

}  // namespace

std::expected<std::shared_ptr<const ValueNet>, std::string> ValueNet::load(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::unexpected("réseau : impossible d'ouvrir " + file.string());
    std::array<char, 4> magic{};
    in.read(magic.data(), 4);
    if (!in || std::memcmp(magic.data(), "IRVN", 4) != 0) return std::unexpected("réseau : ce n'est pas un fichier IRVN");
    std::uint32_t version = 0, count = 0;
    if (!read_u32(in, version) || !read_u32(in, count)) return std::unexpected("réseau : en-tête tronqué");
    // Un réseau de version 1 lit le début de l'encodage de version 2 (features.hpp).
    if (version != kFeatureVersion && version != 1) {
        return std::unexpected("réseau : encodage version " + std::to_string(version) + ", attendu " +
                               std::to_string(kFeatureVersion));
    }
    if (count == 0 || count > 8) return std::unexpected("réseau : nombre de couches invalide");
    auto net = std::make_shared<ValueNet>();
    std::size_t expected_inputs = version == 1 ? kFeatureCountV1 : kFeatureCount;
    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint32_t inputs = 0, outputs = 0;
        if (!read_u32(in, inputs) || !read_u32(in, outputs)) return std::unexpected("réseau : couche tronquée");
        if (inputs != expected_inputs || outputs == 0 || outputs > kMaxWidth) {
            return std::unexpected("réseau : dimensions de couche incohérentes");
        }
        Layer layer{inputs, outputs, std::vector<float>(std::size_t{inputs} * outputs), std::vector<float>(outputs)};
        in.read(reinterpret_cast<char*>(layer.weights.data()),
                static_cast<std::streamsize>(layer.weights.size() * sizeof(float)));
        in.read(reinterpret_cast<char*>(layer.bias.data()), static_cast<std::streamsize>(layer.bias.size() * sizeof(float)));
        if (!in) return std::unexpected("réseau : poids tronqués");
        net->layers_.push_back(std::move(layer));
        expected_inputs = outputs;
    }
    if (expected_inputs != 1) return std::unexpected("réseau : la dernière couche doit avoir une sortie");
    const Layer& first = net->layers_.front();
    net->first_by_input_.resize(first.weights.size());
    for (std::size_t o = 0; o < first.outputs; ++o) {
        for (std::size_t i = 0; i < first.inputs; ++i) net->first_by_input_[i * first.outputs + o] = first.weights[o * first.inputs + i];
    }
    return std::shared_ptr<const ValueNet>(std::move(net));
}

double ValueNet::predict(const Features& features) const {
    std::array<float, kMaxWidth> a{};
    std::array<float, kMaxWidth> b{};
    // 1re couche : la plupart des entrées sont nulles (encodages un-parmi-n), on ne les parcourt pas
    const Layer& first = layers_.front();
    std::copy(first.bias.begin(), first.bias.end(), a.begin());
    for (std::size_t i = 0; i < first.inputs; ++i) {
        const float x = features[i];
        if (x == 0.0F) continue;
        const float* column = first_by_input_.data() + i * first.outputs;
        for (std::size_t o = 0; o < first.outputs; ++o) a[o] += column[o] * x;
    }
    float* input = a.data();
    float* output = b.data();
    const bool single = layers_.size() == 1;
    if (!single) {
        for (std::size_t o = 0; o < first.outputs; ++o) a[o] = std::max(a[o], 0.0F);
    }
    for (std::size_t l = 1; l < layers_.size(); ++l) {
        const Layer& layer = layers_[l];
        const bool last = l + 1 == layers_.size();
        for (std::size_t o = 0; o < layer.outputs; ++o) {
            const float* row = layer.weights.data() + o * layer.inputs;
            std::array<float, 8> partial{};  // 8 sommes indépendantes : le compilateur peut vectoriser
            std::size_t i = 0;
            for (; i + 8 <= layer.inputs; i += 8) {
                for (std::size_t k = 0; k < 8; ++k) partial[k] += row[i + k] * input[i + k];
            }
            float sum = layer.bias[o];
            for (; i < layer.inputs; ++i) sum += row[i] * input[i];
            for (const float p : partial) sum += p;
            output[o] = last ? sum : std::max(sum, 0.0F);
        }
        std::swap(input, output);
    }
    return 1.0 / (1.0 + std::exp(-static_cast<double>(input[0])));
}

}  // namespace iraklia::bots
