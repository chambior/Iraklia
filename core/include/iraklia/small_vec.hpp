#pragma once

// Fixed-capacity vector, trivially copyable, with no allocation.
//
// Unused slots always stay zero (including after a removal): the byte representation is
// canonical, hence comparable and hashable with `memcmp`. Hence the required alignment of 1:
// no indeterminate padding bytes.

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <type_traits>

#include "iraklia/assert.hpp"

namespace iraklia {

template <class T, std::size_t N>
    requires(std::is_trivially_copyable_v<T> && std::is_default_constructible_v<T> &&
             alignof(T) == 1 && N < 256)
class SmallVec {
public:
    using value_type = T;

    constexpr SmallVec() = default;
    constexpr SmallVec(std::initializer_list<T> items) {
        IRAKLIA_ASSERT(items.size() <= N);
        for (const T& item : items) data_[size_++] = item;
    }

    [[nodiscard]] static constexpr std::size_t capacity() noexcept { return N; }
    [[nodiscard]] constexpr std::size_t size() const noexcept { return size_; }
    [[nodiscard]] constexpr bool empty() const noexcept { return size_ == 0; }

    constexpr void push_back(const T& item) {
        IRAKLIA_ASSERT(size_ < N);
        data_[size_++] = item;
    }

    /// Removes element `index`, shifting the following ones (order matters in the game).
    constexpr void erase(std::size_t index) {
        IRAKLIA_ASSERT(index < size_);
        for (std::size_t i = index + 1; i < size_; ++i) data_[i - 1] = data_[i];
        data_[--size_] = T{};
    }
    constexpr void pop_front() { erase(0); }

    constexpr void clear() {
        data_.fill(T{});
        size_ = 0;
    }

    [[nodiscard]] constexpr T& operator[](std::size_t index) {
        IRAKLIA_ASSERT(index < size_);
        return data_[index];
    }
    [[nodiscard]] constexpr const T& operator[](std::size_t index) const {
        IRAKLIA_ASSERT(index < size_);
        return data_[index];
    }
    [[nodiscard]] constexpr T& front() { return (*this)[0]; }
    [[nodiscard]] constexpr const T& front() const { return (*this)[0]; }
    [[nodiscard]] constexpr T& back() { return (*this)[size_ - 1]; }
    [[nodiscard]] constexpr const T& back() const { return (*this)[size_ - 1]; }

    [[nodiscard]] constexpr T* begin() noexcept { return data_.data(); }
    [[nodiscard]] constexpr T* end() noexcept { return data_.data() + size_; }
    [[nodiscard]] constexpr const T* begin() const noexcept { return data_.data(); }
    [[nodiscard]] constexpr const T* end() const noexcept { return data_.data() + size_; }

    [[nodiscard]] constexpr std::span<T> span() noexcept { return {data_.data(), size_}; }
    [[nodiscard]] constexpr std::span<const T> span() const noexcept {
        return {data_.data(), size_};
    }

    [[nodiscard]] constexpr bool contains(const T& item) const noexcept {
        for (const T& own : *this) {
            if (own == item) return true;
        }
        return false;
    }

    friend constexpr bool operator==(const SmallVec&, const SmallVec&) = default;

private:
    std::array<T, N> data_{};
    std::uint8_t size_ = 0;
};

}  // namespace iraklia
