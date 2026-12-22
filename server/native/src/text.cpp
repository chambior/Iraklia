#include "text.hpp"

#include <array>
#include <cmath>

namespace iraklia::server {

namespace {

/// Size of the character at `s[i]`, 0 if it is not valid; its code point in `code`.
std::size_t decode(std::string_view s, std::size_t i, char32_t& code) {
    const auto at = [&](std::size_t k) { return static_cast<unsigned char>(s[k]); };
    const unsigned char c = at(i);
    if (c < 0x80) { code = c; return 1; }
    const std::size_t n = c >= 0xC2 && c <= 0xDF ? 2 : (c & 0xF0) == 0xE0 ? 3 : c >= 0xF0 && c <= 0xF4 ? 4 : 0;
    if (n == 0 || i + n > s.size()) return 0;
    code = static_cast<char32_t>(c & (0xFF >> (n + 1)));
    for (std::size_t k = 1; k < n; ++k) {
        if ((at(i + k) & 0xC0) != 0x80) return 0;
        code = (code << 6) | static_cast<char32_t>(at(i + k) & 0x3F);
    }
    if (n == 3 && (code < 0x800 || (code >= 0xD800 && code <= 0xDFFF))) return 0;
    if (n == 4 && (code < 0x10000 || code > 0x10FFFF)) return 0;
    return n;
}

bool space(char32_t c) {
    return (c >= 0x09 && c <= 0x0D) || (c >= 0x1C && c <= 0x20) || c == 0x85 || c == 0xA0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}

std::string quoted(std::string_view s, bool bytes) {
    const char quote = s.find('\'') != s.npos && s.find('"') == s.npos ? '"' : '\'';
    std::string out(1, quote);
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (c == quote || c == '\\') { out += '\\'; out += c; }
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (u < 0x20 || u == 0x7F || (bytes && u >= 0x80)) out += "\\x" + hex(std::string_view(&c, 1));
        else out += c;
    }
    return out + quote;
}

}  // namespace

bool valid_utf8(std::string_view s) {
    char32_t code = 0;
    for (std::size_t i = 0; i < s.size();) {
        const auto n = decode(s, i, code);
        if (n == 0) return false;
        i += n;
    }
    return true;
}

std::size_t length(std::string_view s) {
    std::size_t n = 0;
    for (const char c : s) n += (static_cast<unsigned char>(c) & 0xC0) != 0x80;
    return n;
}

std::string strip(std::string_view s) {
    std::size_t first = s.size(), last = 0;
    char32_t code = 0;
    for (std::size_t i = 0; i < s.size();) {
        const auto n = decode(s, i, code);
        if (n == 0) return std::string(s);
        if (!space(code)) {
            first = std::min(first, i);
            last = i + n;
        }
        i += n;
    }
    return first < last ? std::string(s.substr(first, last - first)) : std::string{};
}

std::string repr(const nlohmann::json& v) {
    std::string out;
    const char* sep = "";
    switch (v.type()) {
        case nlohmann::json::value_t::null: return "None";
        case nlohmann::json::value_t::boolean: return v.get<bool>() ? "True" : "False";
        case nlohmann::json::value_t::string: return quoted(v.get_ref<const std::string&>(), false);
        case nlohmann::json::value_t::binary: {
            const auto& b = v.get_binary();
            return "b" + quoted({reinterpret_cast<const char*>(b.data()), b.size()}, true);
        }
        case nlohmann::json::value_t::number_float:
            if (const double d = v.get<double>(); !std::isfinite(d)) return std::isnan(d) ? "nan" : d > 0 ? "inf" : "-inf";
            return v.dump();
        case nlohmann::json::value_t::array:
            for (const auto& e : v) { out += sep + repr(e); sep = ", "; }
            return "[" + out + "]";
        case nlohmann::json::value_t::object:
            for (const auto& [key, e] : v.items()) { out += sep + quoted(key, false) + ": " + repr(e); sep = ", "; }
            return "{" + out + "}";
        default: return v.dump();
    }
}

bool has_binary(const nlohmann::json& v) {
    if (v.is_binary()) return true;
    if (v.is_number_float()) return !std::isfinite(v.get<double>());
    if (v.is_structured())
        for (const auto& e : v)
            if (has_binary(e)) return true;
    return false;
}

std::string hex(std::string_view bytes) {
    constexpr std::string_view digits = "0123456789abcdef";
    std::string out;
    for (const char c : bytes) {
        const auto u = static_cast<unsigned char>(c);
        out += digits[u >> 4];
        out += digits[u & 15];
    }
    return out;
}

std::string shorten(std::string text, std::size_t limit) {
    if (text.size() <= limit) return text;
    while (limit > 0 && (static_cast<unsigned char>(text[limit]) & 0xC0) == 0x80) --limit;
    return text.substr(0, limit) + "…";
}

}  // namespace iraklia::server
