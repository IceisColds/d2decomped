// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// The shared stash's tabs in the World (world/stash.cpp): an item is in one
// place after every move, and what can't go stays where it was.
#include "stash_fixture.hpp"

#include <character_store.hpp>
#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <level.hpp>
#include <protocol.hpp>
#include <shared_stash.hpp>
#include <world.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <span>
#include <string>
#include <utility>
#include <vector>

using namespace d2d::game;
using namespace d2d::test;
using d2d::d2s::Item;

namespace {

constexpr std::uint32_t kSeed = 77;

struct Game {
    StashData fixture;
    StashFolder folder;
    CharacterStore store;
    World world;
    explicit Game(const std::string& name, std::vector<Item> items = {}, bool hardcore = false)
        : folder("test_stash_tabs_" + name), store{ .dir = folder.dir, .tables = &*fixture.data.item_tables }, world(&fixture.data, -1, -1) {
        world.characters = &store;
        world.enter(character("One", std::move(items), hardcore));
        const auto why = world.open_stash();
        assert(why.empty());
        show(0);
    }
    void show(int tab) { world.apply(cmd::StashShow{ StashPage::kShared, tab }, kNow); }
    void put(int tab, int col, int row) { world.apply(cmd::StashPut{ StashPage::kShared, tab, col, row }, kNow); }
    void take(int item, bool to_bag = false) { world.apply(cmd::StashTake{ StashPage::kShared, item, "", to_bag }, kNow); }
    void hold(Item item) {
        item.id = world.loot.next_id++;
        world.actor->held = std::move(item);
    }
    std::vector<Item>& tab(int index) { return world.shared_stash->tabs[std::size_t(index)].items; }
};

Item seeded(const std::string& code, std::uint32_t uid) {
    auto item = bag_item(code);
    item.uid = uid;
    return item;
}

void put_and_take() {
    Game game("move");
    game.world.apply(cmd::StashAddTab{}, kNow);
    game.hold(seeded("uap", kSeed));
    const int id = game.world.actor->held->id;
    game.put(1, 3, 4);
    assert(!game.world.actor->held && game.tab(0).empty() && game.tab(1).size() == 1);
    const auto& stored = game.tab(1)[0];
    assert(stored.id == id && stored.column == 3 && stored.row == 4 && stored.panel == d2d::d2s::item_panel::kStash);
    const auto view = game.world.stash_view();
    assert(view.available && view.page == StashPage::kShared && view.index == 1 && view.tab_names.size() == 2 && view.items.size() == 1);
    game.take(id);
    assert(game.world.actor->held && game.world.actor->held->id == id && game.tab(1).empty());
    game.put(1, 0, 0);
    game.take(id, true);
    assert(!game.world.actor->held && game.tab(1).empty() && copies(game.world.actor->character.items, kSeed) == 1);
    const auto& carried = game.world.actor->character.items[0];
    assert(carried.panel == d2d::d2s::item_panel::kInventory && carried.location == d2d::d2s::item_location::kStored);
}

void full_bag() {
    std::vector<Item> bag;
    for (int row = 0; row < 4; ++row)
        for (int column = 0; column < 10; ++column) bag.push_back(bag_item("rin", column, row));
    Game game("full_bag", std::move(bag));
    game.hold(seeded("uap", kSeed));
    const int id = game.world.actor->held->id;
    game.put(0, 0, 0);
    game.take(id, true);
    assert(game.tab(0).size() == 1 && game.world.actor->character.items.size() == 40 && !game.world.actor->held);
}

void full_hand() {
    Game game("full_hand");
    game.hold(seeded("rin", 1));
    const int stored = game.world.actor->held->id;
    game.put(0, 0, 0);
    game.hold(seeded("rin", 2));
    game.take(stored);
    assert(game.tab(0).size() == 1 && game.world.actor->held->uid == 2);
}

void swap() {
    Game game("swap");
    game.hold(seeded("rin", 1));
    game.put(0, 0, 0);
    game.hold(seeded("rin", 2));
    game.put(0, 1, 0);
    game.hold(seeded("uap", 3));
    game.put(0, 0, 0);                                      // over both rings
    assert(game.world.actor->held->uid == 3 && game.tab(0).size() == 2);
    game.put(0, 1, 0);                                      // over the second alone
    assert(game.world.actor->held->uid == 2 && copies(game.tab(0), 3) == 1 && copies(game.tab(0), 1) == 1 && game.tab(0).size() == 2);
}

void off_the_grid() {
    Game game("off_grid");
    game.hold(seeded("uap", kSeed));
    for (const auto& [tab, col, row] : { std::array{ 0, -1, 0 }, std::array{ 0, 0, -1 }, std::array{ 0, 5, 0 }, std::array{ 0, 0, 7 }, std::array{ -1, 0, 0 }, std::array{ 1, 0, 0 } }) {
        game.put(tab, col, row);
        assert(game.world.actor->held && copies(*game.world.shared_stash, kSeed) == 0);
    }
    game.show(1);
    assert(game.world.stash_view().index == 0);
    game.show(-1);
    assert(game.world.stash_view().index == 0);
    game.take(12345);
    assert(game.world.actor->held->uid == kSeed);
}

void stacks() {
    Game game("stacks");
    auto keys = bag_item("key");
    keys.quantity = 5;
    game.hold(keys);
    const int stored = game.world.actor->held->id;
    game.put(0, 0, 0);
    game.hold(keys);
    game.world.apply(cmd::StashStack{ stored }, kNow);
    assert(!game.world.actor->held && game.tab(0).size() == 1 && game.tab(0)[0].quantity == 10);
    game.hold(keys);
    game.world.apply(cmd::StashStack{ stored }, kNow);     // 12 a stack: 3 left in the hand
    assert(game.world.actor->held && game.world.actor->held->quantity == 3 && game.tab(0)[0].quantity == 12);
    game.hold(seeded("rin", 1));
    game.world.apply(cmd::StashStack{ stored }, kNow);
    assert(game.world.actor->held->uid == 1);
}

void send() {
    Game game("send", { bag_item("rin", 4, 2) });
    const int id = game.world.actor->character.items[0].id;
    game.world.apply(cmd::StashSend{ StashPage::kShared, 0, id }, kNow);
    assert(game.world.actor->character.items.empty() && game.tab(0).size() == 1);
    game.world.apply(cmd::StashSend{ StashPage::kShared, 0, id }, kNow);
    assert(game.tab(0).size() == 1);
}

// What's worn isn't in the bag.
void send_worn() {
    auto worn = bag_item("rin");
    worn.location = d2d::d2s::item_location::kEquipped;
    worn.slot = d2d::d2s::body_location::kLeftRing;
    Game game("send_worn", { worn });
    game.world.apply(cmd::StashSend{ StashPage::kShared, 0, game.world.actor->character.items[0].id }, kNow);
    assert(game.world.actor->character.items.size() == 1 && game.tab(0).empty());
}

void same_item_twice() {
    Game game("twice");
    auto& one = *game.world.actor;
    auto& two = game.world.join(character("Two"));
    game.hold(seeded("rin", kSeed));
    const int id = one.held->id;
    game.put(0, 0, 0);
    game.take(id);
    game.world.act_as(two);
    game.show(0);
    game.take(id);
    assert(one.held && one.held->uid == kSeed && !two.held && game.tab(0).empty());
}

void refusals() {
    Game game("refusals");
    game.fixture.base("ring5", "ring", 1, 1);
    for (const char* code : { "msf", "box" }) {
        game.hold(seeded(code, kSeed));
        game.put(0, 0, 0);
        assert(game.world.actor->held && game.tab(0).empty());
        const int id = game.world.actor->held->id;
        auto item = std::move(*game.world.actor->held);
        game.world.actor->held.reset();
        game.world.actor->character.items = { item };
        game.world.apply(cmd::StashSend{ StashPage::kShared, 0, id }, kNow);
        assert(game.world.actor->character.items.size() == 1 && game.tab(0).empty());
        game.world.actor->character.items.clear();
    }
    // One its save form can't hold stays out: it would come back as another.
    auto broken = seeded("ring5", kSeed);                      // a .d2s has room for four letters
    game.hold(broken);
    game.put(0, 0, 0);
    assert(game.world.actor->held && game.tab(0).empty());
}

void one_a_player() {
    Game game("carry1");
    auto& uniques = game.fixture.data.rules.uniques;
    uniques.resize(1);
    uniques[0].code = "cm2";
    uniques[0].carry1 = true;
    auto charm = seeded("cm2", 1);
    charm.quality = 7;
    charm.unique_id = 0;
    game.hold(charm);
    const int id = game.world.actor->held->id;
    game.put(0, 0, 0);
    auto carried = charm;
    carried.uid = 2;
    carried.id = 9000;
    game.world.actor->character.items = { carried };
    game.take(id);
    game.take(id, true);
    assert(!game.world.actor->held && game.tab(0).size() == 1 && game.world.actor->character.items.size() == 1);
    // Nor by a swap.
    game.hold(seeded("rin", 3));
    game.put(0, 0, 0);
    assert(game.world.actor->held->uid == 3 && game.tab(0).size() == 1 && game.tab(0)[0].uid == 1);
    game.world.actor->character.items.clear();
    game.put(0, 0, 0);
    assert(game.world.actor->held->uid == 1);
}

void who_may() {
    Game game("who");
    game.hold(seeded("rin", kSeed));
    const auto refused = [&] {
        const auto before = encode_stash(*game.world.shared_stash, *game.fixture.data.item_tables);
        game.put(0, 0, 0);
        game.world.apply(cmd::StashAddTab{}, kNow);
        return game.world.actor->held && encode_stash(*game.world.shared_stash, *game.fixture.data.item_tables) == before && game.world.shared_stash->tabs.size() == 1;
    };
    auto& player = *game.world.actor;
    player.own_screen = true;                               // a LAN joiner
    assert(refused() && !game.world.stash_view().available);
    player.own_screen = false;
    player.ghost = true;
    assert(refused());
    player.ghost = false;
    player.pmode = kModeDD;
    assert(refused());
    player.pmode = -1;
    game.fixture.data.town.id = 2;                          // the Blood Moor
    assert(refused());
    game.fixture.data.town.id = 1;
    player.character.header.status ^= 0x04;                 // a hardcore partner at a softcore stash
    assert(refused());
    player.character.header.status ^= 0x04;
    assert(!refused());
}

void tabs() {
    Game game("tabs");
    for (int i = 0; i < 200; ++i) game.world.apply(cmd::StashAddTab{}, kNow);
    assert(game.world.shared_stash->tabs.size() == 201 && game.world.stash_view().index == 200);
    const auto named = [&](const std::string& name) {
        game.world.apply(cmd::StashNameTab{ 3, name }, kNow);
        return game.world.shared_stash->tabs[3].name;
    };
    assert(named("Rings") == "Rings");
    assert(named("abcdefghijklmnopqrstuvwxyz") == "abcdefghijklmno");
    assert(named("\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9").size() == 30);
    assert(named("a\nb\x1f\x7f""c") == "abc");
    assert(named("cut\xc3") == "cut" && named("\xa9odd") == "odd");   // half a letter
    game.world.apply(cmd::StashNameTab{ 201, "x" }, kNow);
    game.world.apply(cmd::StashNameTab{ -1, "x" }, kNow);
}

void saved_items_only_once() {
    Game game("saved", { seeded("rin", kSeed) });
    game.world.apply(cmd::ToCursor{ game.world.actor->character.items[0].id }, kNow);
    game.put(0, 5, 7);
    auto why = game.world.save();
    assert(why.empty());
    why = game.world.open_stash();                          // from the disk again
    assert(why.empty());
    assert(game.tab(0).size() == 1 && game.tab(0)[0].uid == kSeed && game.tab(0)[0].column == 5 && game.tab(0)[0].id > 0);
    assert(copies(game.world.actor->character.items, kSeed) == 0);
}

// A charm above the character's level gives nothing from the moment it's in the bag, as ToGrid's does.
void requirements_after() {
    Game game("requirements");
    auto& tables = game.fixture.data.rules;
    tables.types["misc"] = {};
    tables.types["char"] = { .equiv = { "misc", "" } };
    tables.types["lcha"] = { .equiv = { "char", "" } };
    tables.item_info["cm2"].req_lvl = 20;
    game.hold(seeded("cm2", kSeed));
    const int charm = game.world.actor->held->id;
    game.put(0, 0, 0);
    const Order order{ game.world.actor->id, cmd::StashTake{ StashPage::kShared, charm, "", true } };
    game.world.tick(std::span(&order, 1), kNow + 40, kNow);
    const auto& items = game.world.actor->character.items;
    assert(items.size() == 1 && items[0].charm_short);
}

// The stash shut goes back to the player's own page.
void shut() {
    Game game("shut");
    assert(game.world.stash_view().page == StashPage::kShared);
    game.world.apply(cmd::CloseStorage{ false }, kNow);
    assert(game.world.stash_view().page == StashPage::kPersonal && game.world.stash_view().items.empty());
}

}  // namespace

int main() try {
    put_and_take();
    full_bag();
    full_hand();
    swap();
    off_the_grid();
    stacks();
    send();
    send_worn();
    same_item_twice();
    refusals();
    one_a_player();
    who_may();
    tabs();
    shut();
    requirements_after();
    saved_items_only_once();
    std::puts("test_stash_tabs: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_stash_tabs: %s\n", error.what());
    return 1;
}
