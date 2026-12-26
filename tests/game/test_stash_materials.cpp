// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// The shared stash's materials in the World (world/stash.cpp): piles with
// no top, each item whole and given back as it was put in.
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
#include <string>
#include <utility>
#include <vector>

using namespace d2d::game;
using namespace d2d::test;
using d2d::d2s::Item;

namespace {

struct Game {
    StashData fixture;
    StashFolder folder;
    CharacterStore store;
    World world;
    explicit Game(const std::string& name, std::vector<Item> items = {})
        : folder("test_stash_materials_" + name), store{ .dir = folder.dir, .tables = &*fixture.data.item_tables }, world(&fixture.data, -1, -1) {
        world.characters = &store;
        world.enter(character("One", std::move(items)));
        const auto why = world.open_stash();
        assert(why.empty());
        world.apply(cmd::StashShow{ StashPage::kMaterials, 0 }, kNow);
    }
    [[nodiscard]] std::size_t pile(const std::string& code) const {
        const auto found = world.shared_stash->materials.find(code);
        return found == world.shared_stash->materials.end() ? 0 : found->second.size();
    }
    [[nodiscard]] std::uint32_t shown(const std::string& code) const {
        const auto view = world.stash_view();
        for (const auto& [name, count] : view.materials) if (name == code) return count;
        return 0;
    }
    std::vector<Item>& bag() { return world.actor->character.items; }
    void take(const std::string& code, bool to_bag = false) { world.apply(cmd::StashTake{ StashPage::kMaterials, -1, code, to_bag }, kNow); }
    void put() { world.apply(cmd::StashPut{ StashPage::kMaterials, 0, 0, 0 }, kNow); }
    void send(const std::string& code, std::uint32_t uid) {
        auto item = bag_item(code);
        item.uid = uid;
        item.id = world.loot.next_id++;
        bag().push_back(item);
        world.apply(cmd::StashSend{ StashPage::kMaterials, 0, item.id }, kNow);
    }
};

void piles() {
    Game game("piles");
    for (std::uint32_t i = 0; i < 60; ++i) game.send("r01", i);
    game.send("gcv", 99);
    assert(game.bag().empty() && game.pile("r01") == 60 && game.shown("r01") == 60 && game.shown("gcv") == 1);
    game.world.apply(cmd::StashShow{ StashPage::kPersonal, 0 }, kNow);
    assert(game.world.stash_view().materials.empty());
}

void take() {
    Game game("take");
    game.send("r01", 1);
    game.send("r01", 2);
    game.take("r01");
    assert(game.world.actor->held && game.world.actor->held->uid == 2 && game.pile("r01") == 1);
    game.take("r01");                                       // the hand is full
    assert(game.pile("r01") == 1);
    game.take("r01", true);
    assert(game.pile("r01") == 0 && game.bag().size() == 1 && game.bag()[0].uid == 1);
    assert(game.bag()[0].panel == d2d::d2s::item_panel::kInventory);
    game.put();
    assert(!game.world.actor->held && game.pile("r01") == 1);
}

void full_bag() {
    Game game("full_bag");
    game.send("r01", 7);
    for (int row = 0; row < 4; ++row)
        for (int column = 0; column < 10; ++column) game.bag().push_back(bag_item("rin", column, row));
    game.take("r01", true);
    assert(game.pile("r01") == 1 && game.bag().size() == 40);
}

void empty_pile() {
    Game game("empty");
    game.take("r01");
    game.take("r01", true);
    game.take("");
    game.take("nonsense");
    assert(!game.world.actor->held && game.bag().empty() && game.world.shared_stash->materials.empty());
}

void not_a_material() {
    Game game("not_one");
    game.send("hp1", 1);
    assert(game.bag().size() == 1 && game.world.shared_stash->materials.empty());
    game.world.actor->held = bag_item("rin");
    game.put();
    assert(game.world.actor->held && game.world.shared_stash->materials.empty());
}

// A material a mod's tables gave a count or stats keeps them, across a save too.
void item_whole() {
    Game game("whole");
    auto item = bag_item("pk1");
    item.uid = 0x1234;
    item.quality = 4;
    item.ilvl = 85;
    item.id = game.world.loot.next_id++;
    game.world.actor->held = item;
    game.put();
    auto why = game.world.save();
    assert(why.empty());
    why = game.world.open_stash();
    assert(why.empty());
    game.take("pk1");
    assert(game.world.actor->held && game.world.actor->held->uid == item.uid && game.world.actor->held->quality == 4 && game.world.actor->held->ilvl == 85);
}

// Runes and gems can lie in a tab too, a quest byte or not.
void in_a_tab() {
    Game game("tab");
    game.fixture.data.rules.item_base["pk1"].quest = 30;
    auto key = bag_item("pk1");
    key.id = game.world.loot.next_id++;
    game.world.actor->held = key;
    game.world.apply(cmd::StashPut{ StashPage::kShared, 0, 0, 0 }, kNow);
    assert(!game.world.actor->held && game.world.shared_stash->tabs[0].items.size() == 1);
}

}  // namespace

int main() try {
    piles();
    take();
    full_bag();
    empty_pile();
    not_a_material();
    item_whole();
    in_a_tab();
    std::puts("test_stash_materials: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_stash_materials: %s\n", error.what());
    return 1;
}
