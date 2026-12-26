// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// World::save with the shared stash open (world/view.cpp): it and every
// local character are written as one, so an item that went from one
// character through the stash to another is on the disk once. Without the
// stash, a save writes the one character and no stash file.
#include "stash_fixture.hpp"

#include <character_store.hpp>
#include <d2s_items.hpp>
#include <protocol.hpp>
#include <shared_stash.hpp>
#include <world.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <span>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;
using namespace d2d::test;

namespace {

constexpr std::uint32_t kSeed = 0xabcd1234;

std::vector<d2d::d2s::Item> saved_items(const CharacterStore& store, const std::string& name) {
    std::ifstream stream(store.path(name), std::ios::binary);
    const std::vector<char> raw{ std::istreambuf_iterator<char>(stream), {} };
    return d2d::d2s::parse_items(std::as_bytes(std::span(raw)), *store.tables);
}

d2d::d2s::Item marked_ring() {
    auto ring = bag_item("rin", 3, 1);
    ring.uid = kSeed;
    return ring;
}

void saves_everyone() {
    StashData fixture;
    const StashFolder folder("test_stash_save");
    const CharacterStore store{ .dir = folder.dir, .tables = &*fixture.data.item_tables };
    World world(&fixture.data, -1, -1);
    world.characters = &store;
    world.enter(character("One", { marked_ring() }));
    auto& other = world.join(character("Two"));
    const auto why = world.open_stash();
    assert(why.empty());
    auto& one = world.lead();
    world.act_as(one);
    auto error = world.save();
    assert(error.empty());
    assert(copies(saved_items(store, "One"), kSeed) == 1 && fs::exists(store.path("Two")));

    const int ring = one.character.items[0].id;
    world.apply(cmd::StashShow{ StashPage::kShared, 0 }, kNow);
    world.apply(cmd::ToCursor{ ring }, kNow);
    world.apply(cmd::StashPut{ .page = StashPage::kShared, .index = 0, .col = 2, .row = 2 }, kNow);
    assert(copies(*world.shared_stash, kSeed) == 1 && !one.held);
    world.act_as(other);
    world.apply(cmd::StashTake{ .page = StashPage::kShared, .item = ring, .code = {}, .to_bag = true }, kNow);
    assert(copies(other.character.items, kSeed) == 1);
    // A partner's save writes both of them: the first's old save still had the ring.
    error = world.save();
    assert(error.empty());
    assert(copies(saved_items(store, "One"), kSeed) == 0);
    assert(copies(saved_items(store, "Two"), kSeed) == 1);
    const auto stash = load_stash(folder.dir, { .hardcore = false, .expansion = true }, *store.tables);
    assert(stash && copies(*stash, kSeed) == 0);
    assert(world.actor == &other);                          // still the one acting
    assert(!fs::exists(folder.dir / "shared-stash.journal"));
}

// The item in a partner's hand is saved with them, and stays in the hand: only the saver's goes back first.
void hands_kept() {
    StashData fixture;
    const StashFolder folder("test_stash_save_hands");
    const CharacterStore store{ .dir = folder.dir, .tables = &*fixture.data.item_tables };
    World world(&fixture.data, -1, -1);
    world.characters = &store;
    world.enter(character("One"));
    auto& other = world.join(character("Two", { marked_ring() }));
    const auto why = world.open_stash();
    assert(why.empty());
    world.act_as(other);
    world.apply(cmd::ToCursor{ other.character.items[0].id }, kNow);
    assert(other.held);
    world.act_as(world.lead());
    const auto error = world.save();
    assert(error.empty());
    assert(other.held && other.held->uid == kSeed && other.character.items.empty());
    assert(copies(saved_items(store, "Two"), kSeed) == 1);
}

// A LAN joiner's character is on their own machine.
void not_a_joiner() {
    StashData fixture;
    const StashFolder folder("test_stash_save_joiner");
    const CharacterStore store{ .dir = folder.dir, .tables = &*fixture.data.item_tables };
    World world(&fixture.data, -1, -1);
    world.characters = &store;
    world.enter(character("One"));
    (void)world.join(character("Away"), true);
    const auto why = world.open_stash();
    assert(why.empty());
    world.act_as(world.lead());
    const auto error = world.save();
    assert(error.empty());
    assert(fs::exists(store.path("One")) && !fs::exists(store.path("Away")));
}

// An offline party's hero is saved in the leader's party folder: apart from the stash, which they can't open.
void not_from_another_folder() {
    StashData fixture;
    const StashFolder folder("test_stash_save_party");
    const CharacterStore store{ .dir = folder.dir, .tables = &*fixture.data.item_tables };
    const CharacterStore party{ .dir = folder.dir / "One-party", .tables = &*fixture.data.item_tables };
    World world(&fixture.data, -1, -1);
    world.characters = &store;
    world.enter(character("One"));
    auto& hero = world.join(character("Hero", { marked_ring() }), false, &party);
    const auto why = world.open_stash();
    assert(why.empty());
    world.act_as(hero);
    assert(!world.stash_view().available);
    world.apply(cmd::StashSend{ .page = StashPage::kShared, .index = 0, .item = hero.character.items[0].id }, kNow);
    assert(copies(hero.character.items, kSeed) == 1 && copies(*world.shared_stash, kSeed) == 0);
    auto error = world.save();
    assert(error.empty());
    assert(copies(saved_items(party, "Hero"), kSeed) == 1 && !fs::exists(store.path("Hero")) && !fs::exists(store.path("One")));
    world.act_as(world.lead());
    assert(world.stash_view().available);
    error = world.save();
    assert(error.empty());
    assert(fs::exists(store.path("One")) && !fs::exists(store.path("Hero")));
}

// What an Iron Golem was made of goes with its maker's save.
void golem_kept() {
    StashData fixture;
    const StashFolder folder("test_stash_save_golem");
    const CharacterStore store{ .dir = folder.dir, .tables = &*fixture.data.item_tables };
    World world(&fixture.data, -1, -1);
    world.characters = &store;
    world.enter(character("One"));
    world.lead().kept_golem = marked_ring();
    const auto why = world.open_stash();
    assert(why.empty());
    const auto error = world.save();
    assert(error.empty());
    const auto back = store.load("One", fixture.data);
    assert(back && back->golem_item && back->golem_item->uid == kSeed);
}

void off_writes_no_stash() {
    StashData fixture;
    const StashFolder folder("test_stash_save_off");
    const CharacterStore store{ .dir = folder.dir, .tables = &*fixture.data.item_tables };
    World world(&fixture.data, -1, -1);
    world.characters = &store;
    world.enter(character("One", { marked_ring() }));
    const auto error = world.save();
    assert(error.empty());
    std::size_t files = 0;
    for (const auto& entry : fs::directory_iterator(folder.dir)) { ++files; assert(entry.path().filename() == "One.d2s"); }
    assert(files == 1);
}

// --no-save: no store, nothing written, nothing opened.
void no_store() {
    StashData fixture;
    World world(&fixture.data, -1, -1);
    world.enter(character("One"));
    assert(!world.open_stash().empty() && !world.shared_stash);
}

// A stash that can't be read: shut, and its file as it was.
void unreadable() {
    StashData fixture;
    const StashFolder folder("test_stash_save_unreadable");
    const CharacterStore store{ .dir = folder.dir, .tables = &*fixture.data.item_tables };
    const auto file = folder.dir / stash_file_name({ .hardcore = false, .expansion = true });
    { std::ofstream out(file, std::ios::binary); out << "garbage"; }
    World world(&fixture.data, -1, -1);
    world.characters = &store;
    world.enter(character("One"));
    assert(!world.open_stash().empty() && !world.shared_stash && !world.stash_view().available);
    const auto error = world.save();
    assert(error.empty());
    std::ifstream stream(file, std::ios::binary);
    assert((std::string{ std::istreambuf_iterator<char>(stream), {} }) == "garbage");
}

// Two games at once: the second plays on without the stash.
void second_game() {
    StashData fixture;
    const StashFolder folder("test_stash_save_second");
    const CharacterStore store{ .dir = folder.dir, .tables = &*fixture.data.item_tables };
    World first(&fixture.data, -1, -1), second(&fixture.data, -1, -1);
    first.characters = second.characters = &store;
    first.enter(character("One"));
    second.enter(character("Two"));
    const auto why = first.open_stash();
    assert(why.empty());
    assert(!second.open_stash().empty() && !second.shared_stash);
    first.close_stash();
    const auto then = second.open_stash();
    assert(then.empty() && second.shared_stash);
}

}  // namespace

int main() try {
    saves_everyone();
    hands_kept();
    not_a_joiner();
    not_from_another_folder();
    golem_kept();
    off_writes_no_stash();
    no_store();
    unreadable();
    second_game();
    std::puts("test_stash_save: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_stash_save: %s\n", error.what());
    return 1;
}
