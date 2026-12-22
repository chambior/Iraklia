// Why an update stopped. The number crosses from the updater to the game (status.hpp): only add at the end.
#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>

namespace iraklia::update {

enum class Code : std::uint32_t {
    none = 0,
    network,    // no answer, or the download was cut
    release,    // the release has no archive for this system, or no checksum
    checksum,   // the file received is not the published one
    archive,    // unreadable archive, or files missing in it
    write,      // the game folder could not be changed (the old files are back)
    cancelled,  // by the player, in the game
    refused,    // administrator rights refused
    busy,       // another game window is open
    updater,    // the updater does not start or stopped without a word
};

struct Error : std::runtime_error {
    Code code;
    Error(Code c, const std::string& what) : std::runtime_error(what), code(c) {}
};

}  // namespace iraklia::update
