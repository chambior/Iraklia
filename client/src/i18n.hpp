#pragma once

// Game language (1.1.1): French or English. The French text is the source and the lookup key:
// `tr("Rejoindre")` gives "Join" in English, and the French text itself in French or when the
// catalog has no entry (client/tests/check_i18n.py makes sure every key has one).
//
// The English catalog is split by area: i18n_en_main.inc (main.cpp), i18n_en_ui.inc (the other
// client files), i18n_en_server.inc (server error codes, see docs/protocol.md).

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace iraklia::i18n {

enum class Lang : std::uint8_t { fr, en };

/// Current language. Defaults to French until `set_lang` is called (tests rely on it).
Lang lang();
void set_lang(Lang lang);

/// "fr" or "en".
const char* code(Lang lang);

/// Reads a language tag: "fr", "fr-FR", "fr_FR.UTF-8", "en-US"... Unsupported language: nullopt.
std::optional<Lang> parse(std::string_view tag);

/// Language of the operating system (Windows UI language, LC_ALL/LC_MESSAGES/LANG elsewhere,
/// navigator.language in the browser); English when it is neither French nor English.
Lang system_lang();

/// Language to use for a saved setting: "fr", "en", or "" / anything else for the system's.
Lang resolve(std::string_view setting);

/// Translation of a French text. ImGui labels keep their `##id` / `###id` suffix untouched:
/// `tr("Rejoindre##join")` looks up "Rejoindre". The pointer stays valid until the end of the program.
const char* tr(const char* fr);
std::string tr(const std::string& fr);

/// Fills `{}` (in order) or `{0}`, `{1}`... (by position, so a translation can reorder them).
/// `{{` and `}}` give literal braces.
std::string format(std::string_view pattern, std::initializer_list<std::string_view> args);

/// Translation then formatting: `trf("{} PO volés au joueur {}", {gold, name})`.
std::string trf(const char* fr, std::initializer_list<std::string_view> args);

/// Number as text, for trf arguments.
inline std::string num(long long n) { return std::to_string(n); }

/// English text for a catalog key that is not a French text (server error codes:
/// "engine.bid_too_small"...). nullptr if the key is unknown.
const char* en_entry(std::string_view key);

}  // namespace iraklia::i18n
