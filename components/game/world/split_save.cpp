// SPDX-License-Identifier: GPL-3.0-or-later
#include "world/split_save.hpp"

#include "character_store.hpp"
#include "companion.hpp"
#include "save_journal.hpp"
#include "shared_stash.hpp"
#include "world.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace d2d::game {

std::string save_split_party(World& world) {
    namespace fs = std::filesystem;
    if (!world.characters || !world.actor || world.players.empty() || !world.elsewhere.empty())
        return "save the local party between level turns";
    const auto& store = *world.characters;
    std::optional<StashLock> lock;
    if (!world.stash_lock) {
        lock = StashLock::take(store.dir);
        if (!lock) return "another game holds the save folder";
    }
    std::error_code error;
    if (fs::exists(store.dir / "shared-stash.journal", error) || error) return "finish the previous save before saving again";
    const auto party = store.dir / (world.lead().character.name + "-party");
    std::vector<PendingFile> files = world.leavers;
    std::vector<std::pair<World::Player*, std::uint32_t>> played;
    struct Restore {
        World& world;
        World::Player& caller;
        ~Restore() { world.act_as(caller); }
    } restore{ world, *world.actor };
    for (const auto& seat : world.players) {
        if (seat->own_screen) return "remote seat in an offline save";
        const auto* target = world.store_of(*seat);
        if (!target || (target->dir != store.dir && target->dir != party)) return "unexpected party folder";
        if (target->dir == party) {
            if (party.parent_path() != store.dir) return "invalid party folder";
            fs::create_directory(party, error);
            if (error) return "cannot open party folder";
            const auto root = fs::canonical(store.dir, error);
            if (error) return "cannot resolve save folder";
            const auto actual = fs::canonical(party, error);
            if (error || actual != root / party.filename()) return "redirected party folder";
        }
        world.act_as(*seat);
        // save_header stows the cursor item. Keep the live hand and inventory
        // unchanged even if a later seat cannot be encoded or written.
        auto items = seat->character.items;
        auto held = seat->held;
        const auto header = world.save_header();
        auto pending = world.prepare_save(header);
        seat->character.items = std::move(items);
        seat->held = std::move(held);
        if (!pending) return header.name + ": " + pending.error();
        if (std::ranges::find(files, pending->path, &PendingFile::path) != files.end()) return "duplicate party save";
        files.push_back(std::move(*pending));
        played.emplace_back(seat.get(), header.last_played);
    }
    const auto why = world.shared_stash ? store.save_with_stash(std::move(files), *world.shared_stash) : commit_files(store.dir, files);
    if (!why.empty()) return why;
    world.leavers.clear();
    std::string failure;
    for (const auto& [seat, timestamp] : played) {
        seat->character.header.last_played = timestamp;
        world.act_as(*seat);
        if (const auto reason = companion_store(world); !reason.empty() && failure.empty()) failure = "companion: " + reason;
    }
    return failure;
}

}  // namespace d2d::game
