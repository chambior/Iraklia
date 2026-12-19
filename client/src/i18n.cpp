#include "i18n.hpp"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <unordered_map>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#elif defined(__EMSCRIPTEN__)
#include <emscripten.h>
#endif

namespace iraklia::i18n {

namespace {

Lang g_lang = Lang::fr;

struct Entry {
    const char* fr;
    const char* en;
};

// Each .inc holds lines `{"French text", "English text"},`.
constexpr Entry kEnglish[] = {
#include "i18n_en_main.inc"
#include "i18n_en_ui.inc"
#include "i18n_en_server.inc"
};

const std::unordered_map<std::string_view, const char*>& english() {
    static const auto table = [] {
        std::unordered_map<std::string_view, const char*> t;
        t.reserve(std::size(kEnglish));
        for (const Entry& e : kEnglish) t.emplace(e.fr, e.en);  // first entry wins (check_i18n.py reports duplicates)
        return t;
    }();
    return table;
}

// Translated labels with an ImGui id suffix are built once and kept (stable pointers).
std::mutex g_interned_mutex;
std::unordered_map<std::string, const char*> g_interned;
std::deque<std::string> g_storage;

#if defined(__EMSCRIPTEN__)
EM_JS(char*, browser_language, (), {
    const lang = (navigator.languages && navigator.languages[0]) || navigator.language || "";
    return stringToNewUTF8(lang);
});
#endif

}  // namespace

Lang lang() { return g_lang; }
void set_lang(Lang l) { g_lang = l; }
const char* code(Lang l) { return l == Lang::fr ? "fr" : "en"; }

std::optional<Lang> parse(std::string_view tag) {
    if (tag.size() < 2) return std::nullopt;
    const char a = static_cast<char>(std::tolower(static_cast<unsigned char>(tag[0])));
    const char b = static_cast<char>(std::tolower(static_cast<unsigned char>(tag[1])));
    if (tag.size() > 2 && std::isalpha(static_cast<unsigned char>(tag[2]))) return std::nullopt;  // "fra", "english"...
    if (a == 'f' && b == 'r') return Lang::fr;
    if (a == 'e' && b == 'n') return Lang::en;
    return std::nullopt;
}

Lang system_lang() {
#if defined(_WIN32)
    const LANGID id = GetUserDefaultUILanguage();
    if (PRIMARYLANGID(id) == LANG_FRENCH) return Lang::fr;
    return Lang::en;
#elif defined(__EMSCRIPTEN__)
    char* tag = browser_language();
    const auto l = parse(tag ? tag : "");
    std::free(tag);
    return l.value_or(Lang::en);
#else
    for (const char* var : {"LC_ALL", "LC_MESSAGES", "LANG"}) {  // POSIX precedence
        const char* v = std::getenv(var);
        if (v == nullptr || *v == '\0') continue;
        return parse(v).value_or(Lang::en);  // the first one set decides ("C", "POSIX": English)
    }
    return Lang::en;
#endif
}

Lang resolve(std::string_view setting) {
    if (setting == "fr") return Lang::fr;
    if (setting == "en") return Lang::en;
    return system_lang();
}

const char* en_entry(std::string_view key) {
    const auto& t = english();
    const auto it = t.find(key);
    return it == t.end() ? nullptr : it->second;
}

const char* tr(const char* fr) {
    if (g_lang == Lang::fr || fr == nullptr) return fr;
    const std::string_view full(fr);
    const auto hash = full.find("##");
    if (hash == std::string_view::npos) {
        const char* en = en_entry(full);
        return en ? en : fr;
    }
    const char* en = en_entry(full.substr(0, hash));
    if (en == nullptr) return fr;
    std::lock_guard lock(g_interned_mutex);
    const auto it = g_interned.find(std::string(full));
    if (it != g_interned.end()) return it->second;
    const std::string& s = g_storage.emplace_back(std::string(en) + std::string(full.substr(hash)));
    g_interned.emplace(std::string(full), s.c_str());
    return s.c_str();
}

std::string tr(const std::string& fr) { return tr(fr.c_str()); }

std::string format(std::string_view pattern, std::initializer_list<std::string_view> args) {
    std::string out;
    out.reserve(pattern.size() + 16);
    std::size_t next = 0;
    for (std::size_t i = 0; i < pattern.size(); ++i) {
        const char c = pattern[i];
        if (c == '{' && i + 1 < pattern.size() && pattern[i + 1] == '{') { out += '{'; ++i; continue; }
        if (c == '}' && i + 1 < pattern.size() && pattern[i + 1] == '}') { out += '}'; ++i; continue; }
        if (c != '{') { out += c; continue; }
        const auto close = pattern.find('}', i);
        if (close == std::string_view::npos) { out += pattern.substr(i); break; }
        const std::string_view inside = pattern.substr(i + 1, close - i - 1);
        std::size_t index = next++;
        if (!inside.empty()) {
            index = 0;
            for (const char d : inside) {
                if (d < '0' || d > '9') { index = args.size(); break; }
                index = index * 10 + static_cast<std::size_t>(d - '0');
            }
        }
        if (index < args.size()) out += *(args.begin() + static_cast<std::ptrdiff_t>(index));
        else out += pattern.substr(i, close - i + 1);  // unknown placeholder: left visible
        i = close;
    }
    return out;
}

std::string trf(const char* fr, std::initializer_list<std::string_view> args) { return format(tr(fr), args); }

}  // namespace iraklia::i18n
