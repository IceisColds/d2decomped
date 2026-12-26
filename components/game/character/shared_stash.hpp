// SPDX-License-Identifier: GPL-3.0-or-later
// The shared stash (a d2d addition, deviations.md): tabs, materials and the
// grail that every character of one kind shares, kept in a file of its own
// beside the characters' saves. A .d2s never holds any of it.
#pragma once

#include "save_journal.hpp"

#include <d2s_items.hpp>

#include <compare>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace d2d::game {

// Which characters share it: softcore and hardcore, classic and expansion apart.
struct StashKind {
    bool hardcore = false, expansion = true;
    auto operator<=>(const StashKind&) const = default;
};

struct StashTab { std::string name; std::vector<d2d::d2s::Item> items; };

struct SharedStash {
    StashKind kind;
    std::vector<StashTab> tabs = std::vector<StashTab>(1);          // never empty
    std::map<std::string, std::vector<d2d::d2s::Item>> materials;   // by item code: a pile's count is its size
    std::vector<d2d::d2s::Item> grail;
};

std::string stash_file_name(StashKind kind);   // "shared-softcore-expansion.d2stash"

// The file's bytes. Empty, unnamed tabs at the end are left out (one stays).
std::vector<std::byte> encode_stash(const SharedStash& stash, const d2d::d2s::ItemTables& tables);
// The stash back, or why not: anything damaged, or another kind's.
std::expected<SharedStash, std::string> decode_stash(std::span<const std::byte> bytes, StashKind kind, const d2d::d2s::ItemTables& tables);
// The file in `dir`; an empty stash when there's none.
std::expected<SharedStash, std::string> load_stash(const std::filesystem::path& dir, StashKind kind, const d2d::d2s::ItemTables& tables);

// Held while a game has the stash open, so a second d2d can't write it too: one for every
// kind of stash, as they share one journal.
class StashLock {
public:
    // Empty when another holds it.
    static std::optional<StashLock> take(const std::filesystem::path& dir);
    StashLock(StashLock&& other) noexcept;
    StashLock& operator=(StashLock&& other) noexcept;
    StashLock(const StashLock&) = delete;
    StashLock& operator=(const StashLock&) = delete;
    ~StashLock();

private:
#ifdef _WIN32
    using Handle = void*;
#else
    using Handle = int;
#endif
    explicit StashLock(std::optional<Handle> handle) : held(handle) {}
    std::optional<Handle> held;   // empty: moved from, or a platform with one d2d at a time
};

// finish_journal, unless a game has the stash open (kPending): that journal is its save under way.
JournalResult finish_saves(const std::filesystem::path& dir);

}  // namespace d2d::game
