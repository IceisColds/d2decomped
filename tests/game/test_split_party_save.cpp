// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// Only generated characters and a disposable stash. No user saves.
#include "stash_fixture.hpp"

#include <character_store.hpp>
#include <d2s.hpp>
#include <d2s_items.hpp>
#include <level_ids.hpp>
#include <save_file.hpp>
#include <save_journal.hpp>
#include <shared_stash.hpp>
#include <world.hpp>
#include <world/split_save.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace d2d::game;
using namespace d2d::test;
namespace save = d2d::d2s;
namespace fs = std::filesystem;

save::Item ring(std::uint32_t serial) {
    auto item = bag_item("rin", 2, 1);
    item.uid = serial;
    return item;
}

void check(bool valid, const char* why) {
    if (!valid) throw std::runtime_error(why);
}

// The former optional hireling used a sidecar. The hero's own hireling
// and equipped items always remained together in the ordinary save.
void legacy_hireling() {
    StashData fixture;
    fixture.monster(338, "act2hire");
    fixture.data.mercs[6].npc.id = "act2hire";
    const StashFolder folder("test_legacy_hireling");
    const CharacterStore store{ .dir = folder.dir, .tables = &*fixture.data.item_tables };
    auto hero = character("Alex");
    hero.header.merc_seed = 77;
    hero.header.merc_type = 6;
    auto helm = bag_item("uap");
    helm.uid = 501;
    helm.location = save::item_location::kEquipped;
    helm.slot = save::body_location::kHead;
    hero.merc_items.push_back(std::move(helm));
    const auto written = store.save(hero.header, hero.stats, hero.items, nullptr, &hero.merc_items);
    check(written.empty(), "could not create old hireling save");
    const auto sidecar = folder.dir / "Alex.companion";
    const std::string legacy = "D2DCOMPANION 2\nhired 1\ndead 0\nname Paladin\nlevel 8\nlife 75\n";
    {
        std::ofstream file(sidecar, std::ios::binary);
        file << legacy;
        file.close();
        check(file.good(), "could not create legacy sidecar");
    }
    for (int pass = 0; pass < 2; ++pass) {
        auto loaded = store.load("Alex", fixture.data);
        if (!loaded) throw std::runtime_error(loaded.error());
        World world(&fixture.data, -1, -1);
        world.characters = &store;
        world.enter(std::move(*loaded));
        const auto& owner = world.lead();
        const auto& gear = owner.character.merc_items;
        check(owner.merc && owner.merc_npc == &fixture.data.mercs.at(6).npc
              && owner.character.header.merc_seed == 77, "original hireling missing");
        check(gear.size() == 1 && gear.front().code == "uap" && gear.front().uid == 501
              && gear.front().location == save::item_location::kEquipped
              && gear.front().slot == save::body_location::kHead, "original helm lost or duplicated");
        const auto saved = world.save();
        check(saved.empty(), "save with old sidecar");
        std::ifstream file(sidecar, std::ios::binary);
        std::string bytes(legacy.size(), '\0');
        file.read(bytes.data(), std::streamsize(bytes.size()));
        check(file.good() && bytes == legacy && file.peek() == std::ifstream::traits_type::eof(), "sidecar changed");
    }
}

void round_trip() {
    StashData fixture;
    const StashFolder folder("test_split_party_save");
    const CharacterStore store{ .dir = folder.dir, .tables = &*fixture.data.item_tables };
    const CharacterStore party{ .dir = folder.dir / "One-party", .tables = store.tables };
    constexpr std::array names{ "One", "Two", "Three", "Four", "Five", "Six", "Seven", "Eight" };
    std::array<Level, names.size()> areas;
    World world(&fixture.data, -1, -1);
    world.characters = &store;
    world.enter(character(names.front()));
    for (std::size_t slot = 1; slot < names.size(); ++slot) world.join(character(names[slot]), false, &party);
    world.split_levels = true;
    const auto opened = world.open_stash();
    check(opened.empty(), "open");
    for (std::size_t slot = 0; slot < names.size(); ++slot) {
        auto& member = *world.players.at(slot);
        areas[slot].id = d2d::rules::level_ids::kActTowns[slot % 5] + int(slot / 5);
        member.on_level = slot ? &areas[slot] : world.level;
        auto& hero = member.character;
        hero.stats.values[save::kGold] = 100 + int(slot);
        hero.stats.values[save::kGoldBank] = 500 + int(slot);
        hero.header.quests[0][4] = std::uint8_t(slot + 1);
        hero.header.waypoints[0][2] = std::uint8_t(1 << slot);
        hero.header.merc_seed = 1000 + std::uint32_t(slot);
        hero.items.push_back(ring(100 + std::uint32_t(slot)));
        hero.merc_items.push_back(ring(200 + std::uint32_t(slot)));
        auto& body = member.corpses.emplace_back();
        body.level = member.on_level;
        body.items.push_back(ring(300 + std::uint32_t(slot)));
    }
    auto& stash = *world.shared_stash;
    stash.tabs.at(0).items.push_back(ring(400));
    auto& caller = *world.players.at(1);
    world.act_as(caller);
    caller.held = ring(501);
    const auto first = save_split_party(world);
    if (!first.empty()) throw std::runtime_error(first);
    check(world.actor == &caller && !world.shares_stash(caller), "save changed actor or stash permissions");
    const auto verify = [&](bool moved) {
        const auto disk = load_stash(folder.dir, stash.kind, *store.tables);
        check(disk && copies(*disk, 400) == int(!moved), "stash count");
        for (std::size_t slot = 0; slot < names.size(); ++slot) {
            const auto& target = slot ? party : store;
            auto loaded = target.load(names[slot], fixture.data);
            if (!loaded) throw std::runtime_error(loaded.error());
            const auto& hero = *loaded;
            check(hero.header.name == names[slot] && hero.header.quests[0][4] == slot + 1, "quest ownership");
            check(hero.header.waypoints[0][2] == (1 << slot), "waypoints");
            check(hero.stats.get(save::kGold) == 100 + int(slot) + int(moved) && hero.stats.get(save::kGoldBank) == 500 + int(slot), "gold");
            check(hero.header.merc_seed == 1000 + slot && copies(hero.merc_items, 200 + std::uint32_t(slot)) == 1, "mercenary");
            check(copies(hero.corpse, 300 + std::uint32_t(slot)) == 1, "corpse");
            check(copies(hero.items, 100 + std::uint32_t(slot)) == 1 && copies(hero.items, 400) == int(moved && slot == 1), "inventory");
            check(copies(hero.items, 501) == int(slot == 1) && caller.held && caller.held->uid == 501, "cursor");
            if (slot) check(!fs::exists(store.path(names[slot])), "flattened party folder");
        }
    };
    verify(false);
    caller.character.items.push_back(std::move(stash.tabs[0].items.front()));
    caller.character.items.back().column = 4;
    stash.tabs[0].items.clear();
    for (auto& member : world.players) ++member->character.stats.values[save::kGold];
    // Block a later replacement after earlier ones have been attempted.
    auto blocked = party.path("Six");
    blocked += ".tmp";
    fs::create_directories(blocked / "occupied");
    const auto failed = save_split_party(world);
    check(!failed.empty() && world.actor == &caller, "late failure not reported");
    verify(false);
    fs::remove(blocked / "occupied");
    fs::remove(blocked);
    const auto retry = save_split_party(world);
    check(retry.empty(), "retry");
    verify(true);
    world.close_stash();
    const auto closed = save_split_party(world);
    check(closed.empty(), "closed stash");
}

// A crash after replacing the leader but before replacing the member.
// Recovery must never flatten the member into the character list.
void recover() {
    const StashFolder folder("test_split_party_recover");
    const auto party = folder.dir / "One-party";
    fs::create_directory(party);
    std::vector<PendingFile> files;
    auto& first = files.emplace_back();
    first.path = folder.dir / "One.d2s";
    first.after.push_back(std::byte{ 1 });
    auto& second = files.emplace_back();
    second.path = party / "Two.d2s";
    second.after.push_back(std::byte{ 2 });
    const auto journal = encode_journal(files);
    const auto started = save::write_file_atomic(folder.dir / "shared-stash.journal", journal);
    check(started.empty(), "journal");
    const auto partial = save::write_file_atomic(files.front().path, files.front().after);
    check(partial.empty(), "first replacement");
    const auto result = finish_journal(folder.dir);
    check(result == JournalResult::kFinished && fs::file_size(second.path) == 1 && !fs::exists(folder.dir / "Two.d2s"), "recovery");
    const auto again = finish_journal(folder.dir);
    check(again == JournalResult::kNone, "journal was not cleared");
    files.front().path = folder.dir / "Other.d2s";
    const auto rejected = commit_files(folder.dir, files);
    check(!rejected.empty() && !fs::exists(files.front().path), "unrelated folder accepted");
}
}  // namespace

int main() try {
    legacy_hireling();
    round_trip();
    recover();
} catch (const std::exception& error) {
    std::fprintf(stderr, "split save: %s\n", error.what());
    return 1;
}
