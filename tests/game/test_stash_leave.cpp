// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// A partner who leaves with the shared stash open, and comes back: their
// character is the one on the disk, and a save that failed as they left
// is written with the next one, so an item they moved is in one file.
#include "stash_fixture.hpp"

#include <character_store.hpp>
#include <d2s_items.hpp>
#include <protocol.hpp>
#include <save_journal.hpp>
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
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;
using namespace d2d::test;

namespace {

constexpr std::uint32_t kSeed = 0xabcd1234;

struct Game {
    StashData fixture;
    StashFolder folder;
    CharacterStore store;
    World world;
    explicit Game(const std::string& name)
        : folder("test_stash_leave_" + name), store{ .dir = folder.dir, .tables = &*fixture.data.item_tables }, world(&fixture.data, -1, -1) {
        world.characters = &store;
        auto ring = bag_item("rin", 3, 1);
        ring.uid = kSeed;
        world.enter(character("One"));
        (void)world.join(character("Two", { ring }));
        const auto why = world.open_stash();
        assert(why.empty());
        world.act_as(world.lead());
        save(true);
        assert(on_disk("Two") == 1 && in_file() == 0);
    }
    World::Player& two() { return *world.players[1]; }
    void save(bool written) {
        const auto why = world.save();
        assert(why.empty() == written);
    }
    void stash_ring(World::Player& player) {
        world.act_as(player);
        world.apply(cmd::StashSend{ .page = StashPage::kShared, .index = 0, .item = player.character.items[0].id }, kNow);
        assert(player.character.items.empty() && copies(*world.shared_stash, kSeed) == 1);
    }
    [[nodiscard]] Character read(const std::string& name) const {
        auto loaded = store.load(name, fixture.data);
        assert(loaded);
        return std::move(*loaded);
    }
    [[nodiscard]] std::ptrdiff_t on_disk(const std::string& name) const { return copies(read(name).items, kSeed); }
    [[nodiscard]] std::ptrdiff_t in_file() const {
        const auto stash = load_stash(folder.dir, { .hardcore = false, .expansion = true }, *store.tables);
        assert(stash);
        return copies(*stash, kSeed);
    }
    // The disk refuses this character's file: its temp file's name is a folder.
    void refuse(const std::string& name) const { fs::create_directory(store.path(name).string() + ".tmp"); }
    void take_again(const std::string& name) const { fs::remove(store.path(name).string() + ".tmp"); }
};

void back_from_the_disk() {
    Game game("rejoin");
    game.stash_ring(game.two());
    const auto why = game.world.leave(game.two().id);
    assert(why.empty());
    (void)game.world.join(game.read("Two"));
    game.world.act_as(game.world.lead());
    game.save(true);
    assert(game.on_disk("Two") == 0 && game.in_file() == 1);
    // And one they took out goes with them.
    game.world.act_as(game.two());
    const int ring = game.world.shared_stash->tabs[0].items[0].id;
    game.world.apply(cmd::StashTake{ .page = StashPage::kShared, .item = ring, .code = {}, .to_bag = true }, kNow);
    const auto then = game.world.leave(game.two().id);
    assert(then.empty());
    auto& again = game.world.join(game.read("Two"));
    assert(copies(again.character.items, kSeed) == 1 && copies(*game.world.shared_stash, kSeed) == 0);
}

void left_unsaved(bool lead_goes) {
    Game game(lead_goes ? "lead" : "partner");
    if (lead_goes) {                                       // Two is the first player from here, One the partner
        const auto why = game.world.leave(game.world.lead().id);
        assert(why.empty());
        (void)game.world.join(game.read("One"));
        assert(game.world.lead().character.name == "Two");
    }
    auto& leaver = lead_goes ? game.world.lead() : game.two();
    game.stash_ring(leaver);
    game.refuse("One");                                    // the other's file fails the save of both
    const auto why = game.world.leave(leaver.id);
    assert(!why.empty() && game.on_disk("Two") == 1 && game.in_file() == 0);
    assert(game.world.save_waits("Two") && !game.world.save_waits("One"));
    game.world.act_as(game.world.lead());
    game.save(false);
    assert(game.world.save_waits("Two"));
    game.take_again("One");
    game.save(true);
    assert(game.on_disk("Two") == 0 && game.in_file() == 1);
    assert(!game.world.save_waits("Two"));
    // Written once: a later save leaves the file to whoever plays them next.
    fs::remove(game.store.path("Two"));
    game.save(true);
    assert(!fs::exists(game.store.path("Two")));
}

// Nothing is kept past the game: the disk has all of the last good save.
void forgotten_with_the_game() {
    Game game("closed");
    game.stash_ring(game.two());
    game.refuse("One");
    const auto why = game.world.leave(game.two().id);
    assert(!why.empty() && game.world.save_waits("Two"));
    game.world.close_stash();
    assert(!game.world.save_waits("Two"));
    assert(game.on_disk("Two") == 1 && game.in_file() == 0);
}

// A save cut off half way that's whole only now: who's in the World was read before it, so the stash stays shut.
void finished_too_late() {
    Game game("late");
    game.world.close_stash();
    const auto journal = encode_journal({ { .path = game.store.path("New"), .before = {}, .after = { std::byte{ 1 } } } });
    std::ofstream(game.folder.dir / "shared-stash.journal", std::ios::binary).write(reinterpret_cast<const char*>(journal.data()), std::streamsize(journal.size()));
    assert(!game.world.open_stash().empty() && !game.world.shared_stash);
    assert(fs::exists(game.store.path("New")));
    const auto why = game.world.open_stash();
    assert(why.empty());
}

// While a game has the stash open its own save may be half way: no one else finishes it.
void finish_waits_for_the_lock() {
    Game game("lock");
    const auto journal = encode_journal({ { .path = game.store.path("New"), .before = {}, .after = { std::byte{ 1 } } } });
    std::ofstream(game.folder.dir / "shared-stash.journal", std::ios::binary).write(reinterpret_cast<const char*>(journal.data()), std::streamsize(journal.size()));
    assert(finish_saves(game.folder.dir) == JournalResult::kPending && !fs::exists(game.store.path("New")));
    game.world.close_stash();
    assert(finish_saves(game.folder.dir) == JournalResult::kFinished && fs::exists(game.store.path("New")));
}

void unreadable_character() {
    Game game("unreadable");
    assert(!game.store.load("Nobody", game.fixture.data));
    std::ofstream(game.store.path("Bad"), std::ios::binary) << "garbage";
    assert(!game.store.load("Bad", game.fixture.data));
    const auto one = game.read("One");
    assert(one.name == "One" && one.expansion && one.character_class == 0 && one.appearance);
}

}  // namespace

int main() try {
    back_from_the_disk();
    left_unsaved(false);
    left_unsaved(true);
    forgotten_with_the_game();
    finished_too_late();
    finish_waits_for_the_lock();
    unreadable_character();
    std::puts("test_stash_leave: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_stash_leave: %s\n", error.what());
    return 1;
}
