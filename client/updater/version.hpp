// Version numbers of the releases: "1.2.0", "v1.2.0", "1.2.0-rc1" (before 1.2.0).
#pragma once

#include <array>
#include <charconv>
#include <compare>
#include <optional>
#include <string>
#include <string_view>

namespace iraklia::update {

struct Version {
    std::array<int, 3> parts{};
    std::string pre;  // "rc1"; empty: a real release

    std::strong_ordering operator<=>(const Version& o) const {
        if (const auto c = parts <=> o.parts; c != 0) return c;
        if (pre.empty() != o.pre.empty()) return pre.empty() ? std::strong_ordering::greater : std::strong_ordering::less;
        const int c = pre.compare(o.pre);
        return c < 0 ? std::strong_ordering::less : c > 0 ? std::strong_ordering::greater : std::strong_ordering::equal;
    }
    bool operator==(const Version& o) const { return parts == o.parts && pre == o.pre; }
};

inline std::optional<Version> parse_version(std::string_view s) {
    if (s.starts_with('v')) s.remove_prefix(1);
    Version v;
    if (const auto dash = s.find('-'); dash != std::string_view::npos) {
        v.pre = std::string(s.substr(dash + 1));
        if (v.pre.empty()) return std::nullopt;
        for (const char c : v.pre)
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '-')) return std::nullopt;
        s = s.substr(0, dash);
    }
    for (std::size_t i = 0; i < 3; ++i) {
        const char* end = s.data() + s.size();
        const auto [p, ec] = std::from_chars(s.data(), end, v.parts[i]);
        if (ec != std::errc{} || v.parts[i] < 0) return std::nullopt;
        s = std::string_view(p, static_cast<std::size_t>(end - p));
        if (i < 2) {
            if (!s.starts_with('.')) return std::nullopt;
            s.remove_prefix(1);
        }
    }
    if (!s.empty()) return std::nullopt;
    return v;
}

}  // namespace iraklia::update
