// Replaces the files of the game folder by those of a new version, all or nothing.
//
// Everything happens in `<game>/.update`: new files are written in `new/`, then each old file goes to `old/`
// and the new one takes its place (renames on the same disk: a program in use can be renamed, even on Windows,
// so the updater replaces itself too). A journal is written before each step: on an error, or at the next
// start after a power cut, `recover` puts the old files back. Nothing of the old version is kept afterwards.
#pragma once

#include <filesystem>
#include <optional>
#include <vector>

#include "archive.hpp"
#include "manifest.hpp"

namespace iraklia::update {

// The manifest of an installed game; nullopt if there is none (built by hand).
std::optional<Manifest> installed_manifest(const std::filesystem::path& game);

// Checks the entries against their own manifest (all there, right checksums) and writes them in `.update/new`.
// Throws Error (archive, write).
Manifest stage(const std::filesystem::path& game, const std::vector<Entry>& entries);

// Puts the staged files in place and removes those that the new version no longer has. `last`: replaced at the
// very end (the game's executable). Throws Error (write), after putting everything back.
void swap(const std::filesystem::path& game, const Manifest& fresh, const std::string& last);

// Undoes an interrupted swap, if any.
void recover(const std::filesystem::path& game);

// Removes `.update`, unless an interrupted swap still needs it. False if something is left (file in use).
bool clean(const std::filesystem::path& game);

std::string read_file(const std::filesystem::path& p);  // empty if unreadable
std::filesystem::path from_utf8(const std::string& s);

}  // namespace iraklia::update
