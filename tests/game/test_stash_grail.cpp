// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// The shared stash's grail in the World (world/stash.cpp): the item itself
// fills its slot, once, and comes back as it was.
#include "stash_fixture.hpp"

#include <character_store.hpp>
#include <d2s_items.hpp>
#include <protocol.hpp>
#include <shared_stash.hpp>
#include <world.hpp>

#include <cassert>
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
    explicit Game(const std::string& name) : folder("test_stash_grail_" + name), store{ .dir = folder.dir, .tables = &*fixture.data.item_tables }, world(&fixture.data, -1, -1) {
        auto& uniques = fixture.data.rules.uniques;
        uniques.resize(20);
        for (auto& row : uniques) row.code = "uap";
        world.characters = &store;
        world.enter(character("One"));
        const auto why = world.open_stash();
        assert(why.empty());
        show(0);
    }
    void show(int index) { world.apply(cmd::StashShow{ StashPage::kGrail, index }, kNow); }
    void put() { world.apply(cmd::StashPut{ StashPage::kGrail, 0, 0, 0 }, kNow); }
    void take(int item, bool to_bag = false) { world.apply(cmd::StashTake{ StashPage::kGrail, item, "", to_bag }, kNow); }
    std::vector<Item>& grail() { return world.shared_stash->grail; }
    std::vector<Item>& bag() { return world.actor->character.items; }
    int hold(Item item) {
        item.id = world.loot.next_id++;
        world.actor->held = item;
        return item.id;
    }
};

Item helm(int row, std::uint32_t uid) {
    auto item = bag_item("uap");
    item.quality = 7;
    item.unique_id = row;
    item.uid = uid;
    item.defense = 98;
    item.durability = item.max_durability = 12;
    return item;
}

void fills_once() {
    Game game("once");
    game.hold(helm(3, 1));
    game.put();
    assert(!game.world.actor->held && game.grail().size() == 1);
    auto other = helm(3, 2);
    other.ethereal = true;                                  // the same slot
    game.hold(other);
    game.put();
    assert(game.world.actor->held && game.world.actor->held->uid == 2 && game.grail().size() == 1 && game.grail()[0].uid == 1);
    const auto view = game.world.stash_view();
    assert(view.page == StashPage::kGrail && view.grail_found == 1 && view.grail_total == 22);   // the helms and two runes
    assert(view.items.size() == 1 && view.items[0].uid == 1);
}

void a_page_at_a_time() {
    Game game("pages");
    for (const int row : { 0, 14, 15 }) { game.hold(helm(row, std::uint32_t(row) + 1)); game.put(); }
    assert(game.world.stash_view().items.size() == 2);
    game.show(1);
    assert(game.world.stash_view().items.size() == 1 && game.world.stash_view().grail_found == 3);
    game.show(9999);
    assert(game.world.stash_view().items.empty());
}

void take_empties() {
    Game game("take");
    auto socketed = helm(4, 9);
    socketed.socketed = true;
    socketed.sockets = 1;
    socketed.socketed_items = { bag_item("gcv") };
    const int id = game.hold(socketed);
    game.put();
    game.take(id);
    const auto& held = game.world.actor->held;
    assert(held && held->uid == 9 && held->unique_id == 4 && held->defense == 98 && held->socketed_items.size() == 1 && held->socketed_items[0].code == "gcv");
    assert(game.grail().empty() && game.world.stash_view().grail_found == 0);
    game.put();
    game.take(id, true);
    assert(game.grail().empty() && game.bag().size() == 1 && game.bag()[0].uid == 9);
    game.world.apply(cmd::StashSend{ StashPage::kGrail, 0, id }, kNow);
    assert(game.bag().empty() && game.grail().size() == 1);
}

void full_bag() {
    Game game("full_bag");
    const int id = game.hold(helm(1, 5));
    game.put();
    for (int row = 0; row < 4; ++row)
        for (int column = 0; column < 10; ++column) game.bag().push_back(bag_item("rin", column, row));
    game.take(id, true);
    assert(game.grail().size() == 1 && game.bag().size() == 40);
}

void rune() {
    Game game("rune");
    auto one = bag_item("r02");
    one.id = game.world.loot.next_id++;
    game.bag() = { one };
    game.world.apply(cmd::StashSend{ StashPage::kGrail, 0, one.id }, kNow);
    assert(game.bag().empty() && game.grail().size() == 1 && game.world.shared_stash->materials.empty());
    auto two = bag_item("r02");
    two.id = game.world.loot.next_id++;
    game.bag() = { two };
    game.world.apply(cmd::StashSend{ StashPage::kGrail, 0, two.id }, kNow);
    assert(game.bag().size() == 1 && game.grail().size() == 1);
    game.world.apply(cmd::StashSend{ StashPage::kMaterials, 0, two.id }, kNow);
    assert(game.bag().empty() && game.world.shared_stash->materials["r02"].size() == 1);
}

void no_slot() {
    Game game("no_slot");
    auto plain = helm(1, 1);
    plain.quality = 2;
    plain.unique_id = -1;
    auto unread = helm(1, 2);
    unread.identified = false;
    for (const auto& item : { plain, unread, helm(99, 3), bag_item("hp1") }) {
        game.hold(item);
        game.put();
        assert(game.world.actor->held && game.grail().empty());
    }
}

// An item whose row the tables lost (a mod taken out) has no slot, and stays in the file.
void unknown_kept() {
    Game game("unknown");
    game.hold(helm(19, 7));
    game.put();
    auto why = game.world.save();
    assert(why.empty());
    game.fixture.data.rules.uniques.resize(5);
    why = game.world.open_stash();
    assert(why.empty());
    game.show(0);
    assert(game.grail().size() == 1 && game.world.stash_view().grail_found == 0 && game.world.stash_view().items.empty());
    why = game.world.save();
    assert(why.empty());
    why = game.world.open_stash();
    assert(why.empty() && game.grail().size() == 1 && game.grail()[0].uid == 7);
}

}  // namespace

int main() try {
    fills_once();
    a_page_at_a_time();
    take_empties();
    full_bag();
    rune();
    no_slot();
    unknown_kept();
    std::puts("test_stash_grail: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_stash_grail: %s\n", error.what());
    return 1;
}
