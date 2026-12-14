#pragma once

// Hasard injecté. Le moteur ne tire jamais lui-même : il demande des mélanges et des dés à un
// `Rng`. Trois implémentations :
//  - `Pcg32Rng` : générateur rapide pour jouer et chercher ;
//  - `ReplayRng` : rejoue des tirages enregistrés côté Python (tests différentiels), car le
//    générateur de Python (Mersenne Twister + algorithme de `sample`) n'est pas reproductible ici.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace iraklia {

class Rng {
public:
    virtual ~Rng() = default;

    /// Permute `items` (équiprobable). Appelé même pour 0 ou 1 élément : un appel = un tirage.
    virtual void shuffle(std::span<std::uint8_t> items) = 0;

    /// Face d'un dé spécial d'Iraklia : 0, 1, 1, 2, 2, 3 (équiprobable sur les six faces).
    virtual std::uint8_t die() = 0;

    /// Une copie indépendante, au même point du tirage : pour essayer une action sans toucher au vrai
    /// hasard (dernière île : l'action est jouée sur une copie avant d'être acceptée).
    [[nodiscard]] virtual std::unique_ptr<Rng> clone() const = 0;
};

/// Mélange des éléments d'un octet (énumérations, identifiants).
template <class T>
    requires(sizeof(T) == 1)
void shuffle(Rng& rng, std::span<T> items) {
    rng.shuffle({reinterpret_cast<std::uint8_t*>(items.data()), items.size()});
}

/// PCG32 (O'Neill) : petit, rapide, bonne qualité statistique.
class Pcg32Rng final : public Rng {
public:
    explicit Pcg32Rng(std::uint64_t seed, std::uint64_t stream = 1) noexcept;

    [[nodiscard]] std::uint32_t next() noexcept;
    /// Entier uniforme dans [0, bound[, sans biais.
    [[nodiscard]] std::uint32_t below(std::uint32_t bound) noexcept;

    void shuffle(std::span<std::uint8_t> items) override;
    std::uint8_t die() override;
    [[nodiscard]] std::unique_ptr<Rng> clone() const override { return std::make_unique<Pcg32Rng>(*this); }

private:
    std::uint64_t state_ = 0;
    std::uint64_t inc_ = 0;
};

/// Un tirage enregistré : soit une permutation (`items[i] = ancien[perm[i]]`), soit un dé.
struct Draw {
    enum class Op : std::uint8_t { shuffle, die };
    Op op = Op::shuffle;
    std::vector<std::uint8_t> perm;
    std::uint8_t face = 0;
};

class ReplayRng final : public Rng {
public:
    explicit ReplayRng(std::vector<Draw> draws) : draws_(std::move(draws)) {}

    void shuffle(std::span<std::uint8_t> items) override;
    std::uint8_t die() override;
    [[nodiscard]] std::unique_ptr<Rng> clone() const override { return std::make_unique<ReplayRng>(*this); }

    /// Faux dès qu'un tirage demandé ne correspond pas à celui qui a été enregistré.
    [[nodiscard]] bool ok() const noexcept { return problem_.empty(); }
    [[nodiscard]] const std::string& problem() const noexcept { return problem_; }
    [[nodiscard]] bool exhausted() const noexcept { return next_ == draws_.size(); }

private:
    const Draw* take(Draw::Op expected);

    std::vector<Draw> draws_;
    std::size_t next_ = 0;
    std::string problem_;
};

}  // namespace iraklia
