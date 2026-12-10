#include "iraklia/rng.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace iraklia {

// --- PCG32 ---------------------------------------------------------------------------------

Pcg32Rng::Pcg32Rng(std::uint64_t seed, std::uint64_t stream) noexcept {
    inc_ = (stream << 1U) | 1U;
    static_cast<void>(next());
    state_ += seed;
    static_cast<void>(next());
}

std::uint32_t Pcg32Rng::next() noexcept {
    const std::uint64_t old = state_;
    state_ = old * 6364136223846793005ULL + inc_;
    const auto xorshifted = static_cast<std::uint32_t>(((old >> 18U) ^ old) >> 27U);
    const auto rot = static_cast<std::uint32_t>(old >> 59U);
    return (xorshifted >> rot) | (xorshifted << ((~rot + 1U) & 31U));
}

std::uint32_t Pcg32Rng::below(std::uint32_t bound) noexcept {
    const std::uint32_t threshold = (~bound + 1U) % bound;  // rejette le biais de modulo
    for (;;) {
        const std::uint32_t r = next();
        if (r >= threshold) return r % bound;
    }
}

void Pcg32Rng::shuffle(std::span<std::uint8_t> items) {
    for (std::size_t i = items.size(); i > 1; --i) {
        std::swap(items[i - 1], items[below(static_cast<std::uint32_t>(i))]);
    }
}

std::uint8_t Pcg32Rng::die() {
    static constexpr std::array<std::uint8_t, 6> kFaces{0, 1, 1, 2, 2, 3};
    return kFaces[below(6)];
}

// --- relecture -----------------------------------------------------------------------------

const Draw* ReplayRng::take(Draw::Op expected) {
    if (next_ >= draws_.size()) {
        if (problem_.empty()) problem_ = "plus aucun tirage enregistré";
        return nullptr;
    }
    const Draw& draw = draws_[next_++];
    if (draw.op != expected) {
        if (problem_.empty()) problem_ = "le type de tirage ne correspond pas à l'enregistrement";
        return nullptr;
    }
    return &draw;
}

void ReplayRng::shuffle(std::span<std::uint8_t> items) {
    const Draw* draw = take(Draw::Op::shuffle);
    if (draw == nullptr) return;
    if (draw->perm.size() != items.size()) {
        if (problem_.empty()) problem_ = "taille de mélange différente de l'enregistrement";
        return;
    }
    const std::vector<std::uint8_t> before(items.begin(), items.end());
    for (std::size_t i = 0; i < items.size(); ++i) items[i] = before[draw->perm[i]];
}

std::uint8_t ReplayRng::die() {
    const Draw* draw = take(Draw::Op::die);
    return draw == nullptr ? std::uint8_t{0} : draw->face;
}

}  // namespace iraklia
