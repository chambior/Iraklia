// One HTTPS download, with the system's library: WinHTTP on Windows, libcurl on Linux (loaded when needed,
// so that the game starts without it). Certificates are checked by the system.
#pragma once

#include <cstddef>
#include <functional>
#include <string>

namespace iraklia::update {

// Throws Error: network (any failure, or a file larger than `max_size`), cancelled (`progress` returned false).
std::string http_get(const std::string& url, std::size_t max_size, const std::function<bool(int percent)>& progress);

}  // namespace iraklia::update
