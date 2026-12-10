#pragma once

// Valeur étiquetée de taille fixe : une énumération `Kind` (1 octet) et une charge utile POD.
// `TotalSize` est la taille de l'objet entier ; `Align` son alignement (64 pour une action : une
// ligne de cache, jamais à cheval sur deux).
//
// C'est la représentation des actions et des événements : un type valeur, trivialement copiable,
// sans allocation ni appel virtuel. Chaque charge utile est un petit struct qui déclare son
// étiquette (`static constexpr Kind kind`). La charge est stockée en octets (memcpy) : pas de
// union, donc aucun comportement indéfini à lire « le mauvais membre ».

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
                                 // pas d'octet de remplissage : l'égalité par octets est exacte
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
