#pragma once

// Vérifications d'invariants internes. Actives par défaut, y compris en Release : une violation
// est un bug du moteur, pas une entrée illégale (celles-ci passent par `ErrorCode`).
// Définir IRAKLIA_UNCHECKED pour les retirer d'un build de performance.

#include <cstdio>
#include <cstdlib>

namespace iraklia::detail {

[[noreturn]] inline void assert_fail(const char* expr, const char* file, int line) noexcept {
    std::fprintf(stderr, "iraklia: invariant violé : %s (%s:%d)\n", expr, file, line);
    std::abort();
}

}  // namespace iraklia::detail

#ifdef IRAKLIA_UNCHECKED
#define IRAKLIA_ASSERT(cond) (static_cast<void>(0))
#else
#define IRAKLIA_ASSERT(cond) \
    (static_cast<bool>(cond) ? static_cast<void>(0) \
                             : ::iraklia::detail::assert_fail(#cond, __FILE__, __LINE__))
#endif
