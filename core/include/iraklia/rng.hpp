#pragma once

// Injected randomness. The engine never draws by itself: it asks an `Rng` for shuffles and dice.
// Three implementations:
//  - `Pcg32Rng`: fast generator for playing and searching;
//  - `ReplayRng`: replays draws recorded on the Python side (differential tests), because Python's
//    generator (Mersenne Twister + the `sample` algorithm) cannot be reproduced here.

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

    /// Permutes `items` (uniformly). Called even for 0 or 1 element: one call = one draw.
    virtual void shuffle(std::span<std::uint8_t> items) = 0;

    /// Face of an Iraklia special die: 0, 1, 1, 2, 2, 3 (uniform over the six faces).
    virtual std::uint8_t die() = 0;

    /// An independent copy, at the same point in the draws: to try an action without touching the
    /// real randomness (last island: the action is played on a copy before being accepted).
    [[nodiscard]] virtual std::unique_ptr<Rng> clone() const = 0;
};

/// Shuffles one-byte elements (enumerations, ids).
template <class T>
    requires(sizeof(T) == 1)
void shuffle(Rng& rng, std::span<T> items) {
    rng.shuffle({reinterpret_cast<std::uint8_t*>(items.data()), items.size()});
}

/// PCG32 (O'Neill): small, fast, good statistical quality.
class Pcg32Rng final : public Rng {
public:
    explicit Pcg32Rng(std::uint64_t seed, std::uint64_t stream = 1) noexcept;

    [[nodiscard]] std::uint32_t next() noexcept;
    /// Unbiased uniform integer in [0, bound).
    [[nodiscard]] std::uint32_t below(std::uint32_t bound) noexcept;

    void shuffle(std::span<std::uint8_t> items) override;
    std::uint8_t die() override;
    [[nodiscard]] std::unique_ptr<Rng> clone() const override { return std::make_unique<Pcg32Rng>(*this); }

private:
    std::uint64_t state_ = 0;
    std::uint64_t inc_ = 0;
};

/// A recorded draw: either a permutation (`items[i] = old[perm[i]]`) or a die.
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

    /// False as soon as a requested draw does not match the recorded one.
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
