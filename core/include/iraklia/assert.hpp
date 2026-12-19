#pragma once

// Internal invariant checks. On by default, Release included: a violation is an engine bug,
// not illegal input (that goes through `ErrorCode`).
// Define IRAKLIA_UNCHECKED to remove them from a performance build.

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
