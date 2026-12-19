#pragma once

// Fixed-size tagged value: a `Kind` enumeration (1 byte) and a POD payload.
// `TotalSize` is the size of the whole object; `Align` its alignment (64 for an action: one
// cache line, never straddling two).
//
// This is how actions and events are represented: a value type, trivially copyable, with no
// allocation or virtual call. Each payload is a small struct that declares its tag
// (`static constexpr Kind kind`). The payload is stored as bytes (memcpy): no union, so no
// undefined behaviour from reading "the wrong member".

#include <concepts>
#include <cstddef>
#include <cstring>
#include <type_traits>

#include "iraklia/assert.hpp"

namespace iraklia {

template <class Kind, std::size_t TotalSize, std::size_t Align = 1>
    requires(std::is_enum_v<Kind> && sizeof(Kind) == 1 && TotalSize % Align == 0)
class alignas(Align) Tagged {
    static constexpr std::size_t PayloadBytes = TotalSize - 1;

public:
    template <class P>
    static constexpr bool fits = std::is_trivially_copyable_v<P> && sizeof(P) <= PayloadBytes &&
                                 // no padding bytes: bytewise equality is exact
                                 std::has_unique_object_representations_v<P> &&
                                 requires { { P::kind } -> std::convertible_to<Kind>; };

    constexpr Tagged() = default;

    template <class P>
        requires fits<P>
    [[nodiscard]] static Tagged make(const P& payload) noexcept {
        Tagged tagged;
        tagged.kind_ = P::kind;
        std::memcpy(tagged.data_, &payload, sizeof(P));
        return tagged;
    }

    [[nodiscard]] constexpr Kind kind() const noexcept { return kind_; }

    template <class P>
        requires fits<P>
    [[nodiscard]] constexpr bool is() const noexcept {
        return kind_ == P::kind;
    }

    template <class P>
        requires fits<P>
    [[nodiscard]] P get() const noexcept {
        IRAKLIA_ASSERT(is<P>());
        P payload;
        std::memcpy(&payload, data_, sizeof(P));
        return payload;
    }

    [[nodiscard]] friend bool operator==(const Tagged& a, const Tagged& b) noexcept {
        return a.kind_ == b.kind_ && std::memcmp(a.data_, b.data_, PayloadBytes) == 0;
    }

    static_assert(sizeof(Kind) + PayloadBytes == TotalSize);

private:
    Kind kind_{};
    std::byte data_[PayloadBytes]{};
};

}  // namespace iraklia
