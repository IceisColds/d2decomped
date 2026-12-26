// SPDX-License-Identifier: GPL-3.0-or-later
// Several save files written as one change: a crash or a full disk in the
// middle leaves all of them old, or the next start makes all of them new.
// The shared stash needs it: an item moved out of it is in one file only.
#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace d2d::game {

// `before`: the file's bytes now (empty: there's no file).
struct PendingFile { std::filesystem::path path; std::vector<std::byte> before, after; };

// The journal: every file's name, a hash of `before`, and `after`.
std::vector<std::byte> encode_journal(const std::vector<PendingFile>& files);
// All of them, in one folder: "" when they're written, else why not, and the old files are back.
std::string commit_files(const std::filesystem::path& dir, const std::vector<PendingFile>& files);

enum class JournalResult {
    kNone,       // nothing was left behind
    kFinished,   // a commit cut off half way is whole now
    kRefused,    // a file has changed since: nothing written, the journal set aside as .refused
    kPending,    // the disk won't take it: still to do
};
// Finishes a commit cut off half way. To run before anything in `dir` is read.
JournalResult finish_journal(const std::filesystem::path& dir);

}  // namespace d2d::game
