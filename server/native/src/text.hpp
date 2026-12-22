// Text helpers: UTF-8, and the few Python conventions kept so that messages stay the same as the Python server's.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

namespace iraklia::server {

/// Strict UTF-8 (no surrogates, no overlong forms).
bool valid_utf8(std::string_view s);
/// Number of characters (code points) of a valid UTF-8 text.
std::size_t length(std::string_view s);
/// Without the spaces around it, Unicode ones included.
std::string strip(std::string_view s);
/// A value as Python's `repr` writes it (error texts: docs/protocol.md, "Error codes").
std::string repr(const nlohmann::json& value);
/// Bytes (never sent by our clients) or infinite numbers somewhere inside: no JSON form.
bool has_binary(const nlohmann::json& value);
std::string hex(std::string_view bytes);
/// At most `limit` bytes, never cut in the middle of a character.
std::string shorten(std::string text, std::size_t limit = 300);

}  // namespace iraklia::server
