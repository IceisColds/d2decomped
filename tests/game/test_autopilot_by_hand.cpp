// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Gear a person picked up, bought, wore or stashed isn't the autopilot's to sell, drop, craft with or fill: it goes to
// the stash, or on somebody it's better for, and the record is there when the game starts again. The same gear the
// autopilot found itself is sold. What a character has in its stash when a person first plays it counts too.

#include <autopilot.hpp>
#include <by_hand.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <runewords.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

using namespace d2d::game;
using d2d::autopilot::ItemFate;
namespace fs = std::filesystem;
namespace panel = d2d::d2s::item_panel;
namespace place = d2d::d2s::item_location;

namespace {

int next_id = 90000;

d2d::d2s::Item find(const GameData& data, const std::string& code, int quality, int unique_id = -1) {
    d2d::d2s::Item item;
    item.id = ++next_id;
    item.uid = std::uint32_t(item.id);
    item.code = code;
    item.quality = quality;
    item.identified = true;
    item.ilvl = 80;
    item.location = place::kStored;
    item.panel = panel::kInventory;
    item.durability = item.max_durability = 20;
    if (quality == 7) item.unique_id = unique_id;
    item.defense = data.rules.item_base.at(code).maxac;
    return item;
}

void pack(World& world, World::Player& hero, d2d::d2s::Item item, int where) {
    world.act_as(hero);
    const auto [column, row] = d2d::autopilot::room_in(world, where, item);
    assert(column >= 0);
    item.panel = where;
    item.column = column;
    item.row = row;
    hero.character.items.push_back(std::move(item));
}

struct Party {
    d2d::autopilot::Brain runner, helper;
    std::uint32_t now = 1000;
    // Till `done` or the visit is over.
    template <typename Done>
    void visit(World& world, Done&& done, int ticks = 3000) {
        for (int tick = 0; tick < ticks && !done(); ++tick) {
            auto decision = runner.tick_party(world);
            std::vector<Order> orders;
            for (auto& command : decision.commands) orders.push_back({ world.lead().id, std::move(command) });
            for (const auto& hero : world.players)
                if (hero->offline_follower) helper.assist(world, *hero, orders);
            world.tick(orders, now + kTickMs, now);
            world.act_as(world.lead());
            now += kTickMs;
        }
    }
};

const d2d::d2s::Item* held(const World::Player& hero, int id) {
    const auto found = std::ranges::find(hero.character.items, id, &d2d::d2s::Item::id);
    return found == hero.character.items.end() ? nullptr : &*found;
}

}  // namespace

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    const auto folder = fs::temp_directory_path() / "d2d_test_autopilot_by_hand";
    fs::remove_all(folder);
    fs::create_directories(folder);
    const CharacterStore store{ .dir = folder, .tables = &*data->item_tables };
    d2d::rules::Rng rng(seed);
    const auto make = [&](int cls, const char* name) {
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        std::erase_if(character.items, [](const auto& item) { return item.location == place::kStored; });
        character.stats.values[d2d::d2s::kLevel] = 30;
        character.stats.values[d2d::d2s::kGold] = 5000;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    const auto* camp = data->level(d2d::rules::level_ids::kRogueEncampment);
    assert(camp);
    const auto begin = [&](World& world, const char* name) {
        world.characters = &store;
        world.enter(make(d2d::d2s::kSorceress, name));
        world.lead().autopiloted = true;
        world.arrive(camp, camp->start.first, camp->start.second, "Rogue Encampment");
    };
    // Nothing a Sorceress would wear, and nothing a vendor pays much for.
    const auto junk = [&] { auto axe = find(*data, "hax", 4); axe.prefix = 1; return axe; };

    World world(&*data, -1, -1);
    begin(world, "Leader");
    auto& lead = world.lead();
    open_by_hand(world, true);
    assert(world.by_hand.gear.empty() && fs::exists(folder / "Leader.byhand"));

    // The autopilot's own find is sold, the one a person took from the bags to the stash and back isn't.
    const auto found = junk(), theirs = junk(), worn_once = junk();
    pack(world, lead, found, panel::kInventory);
    pack(world, lead, theirs, panel::kInventory);
    pack(world, lead, worn_once, panel::kInventory);
    world.act_as(lead);
    for (const int id : { found.id, theirs.id, worn_once.id }) assert(d2d::autopilot::fate_of(world, *held(lead, id)) == ItemFate::sell);
    note_by_hand(world, lead.id, cmd::ToCursor{ theirs.id });
    note_by_hand(world, lead.id, cmd::ToGrid{ panel::kInventory, 0, 0 });
    assert(!world.by_hand.has(theirs));                                       // only moved about
    note_by_hand(world, lead.id, cmd::ToCursor{ theirs.id });
    note_by_hand(world, lead.id, cmd::ToGrid{ panel::kStash, 0, 0 });
    note_by_hand(world, lead.id, cmd::EquipFromBag{ worn_once.id });
    assert(world.by_hand.has(theirs) && world.by_hand.has(worn_once) && !world.by_hand.has(found));
    Party party;
    party.runner.set_enabled(true);
    party.visit(world, [&] { return !held(lead, found.id) && held(lead, theirs.id) && held(lead, theirs.id)->panel == panel::kStash && held(lead, worn_once.id)->panel == panel::kStash; });
    assert(!held(lead, found.id));
    for (const int id : { theirs.id, worn_once.id }) assert(held(lead, id) && held(lead, id)->panel == panel::kStash);
    std::puts("OK: its own find sold, a person's put in the stash");

    // Picked up off the floor.
    auto lying = find(*data, "7ha", 4);                                        // too heavy for either of the two
    lying.prefix = 1;
    world.loot.ground.push_back({ .id = lying.id, .item = lying });
    note_by_hand(world, lead.id, cmd::Pickup{ lying.id });
    assert(world.by_hand.has(lying));
    world.loot.ground.clear();

    // Not made into a runeword, nor given to the mercenary.
    auto poleaxe = find(*data, "7s8", 2);
    poleaxe.ethereal = poleaxe.socketed = true;
    poleaxe.sockets = 4;
    pack(world, lead, poleaxe, panel::kInventory);
    world.act_as(lead);
    assert(d2d::autopilot::prize_base(world, *held(lead, poleaxe.id)));
    note_by_hand(world, lead.id, cmd::StashSend{ .item = poleaxe.id });
    assert(!d2d::autopilot::base_wanted(world, *held(lead, poleaxe.id)) && !d2d::autopilot::for_mercenary(world, *held(lead, poleaxe.id)));
    assert(d2d::autopilot::fate_of(world, *held(lead, poleaxe.id)) == ItemFate::stash);
    std::puts("OK: not used up");

    // In the hand with the bags full: it changes places with something that may go.
    std::erase_if(lead.character.items, [](const auto& item) { return item.location == place::kStored && item.panel == panel::kInventory; });
    for (auto axe = junk(); d2d::autopilot::room_in(world, panel::kInventory, axe).first >= 0; axe = junk()) pack(world, lead, axe, panel::kInventory);
    lead.held = lying;
    std::vector<Command> orders;
    assert(d2d::autopilot::lay_down(world, orders) && orders.size() == 1 && std::holds_alternative<cmd::ToGrid>(orders[0]));
    world.apply(orders[0], party.now);
    assert(held(lead, lying.id) && lead.held && lead.held->id != lying.id);
    orders.clear();
    assert(d2d::autopilot::lay_down(world, orders) && std::holds_alternative<cmd::Drop>(orders[0]));
    lead.held.reset();
    std::puts("OK: not dropped");

    // A follower who has no use for it any more gives it back to the leader.
    std::erase_if(lead.character.items, [](const auto& item) { return item.location == place::kStored && item.panel == panel::kInventory; });
    auto& follower = world.join(make(d2d::d2s::kNecromancer, "Second"));
    follower.offline_follower = true;
    pack(world, follower, lying, panel::kInventory);
    world.act_as(lead);
    party.runner = {};
    party.runner.set_enabled(true);
    party.visit(world, [&] { return held(lead, lying.id) != nullptr; });
    assert(held(lead, lying.id) && !held(follower, lying.id));
    std::puts("OK: back from a follower");

    // With the shop shut nothing's sold, and a drop of something else than what's in hand is no drop: it stays theirs.
    const int shop = std::exchange(lead.store.npc, -1);
    note_by_hand(world, lead.id, cmd::Sell{ lying.id });
    note_by_hand(world, lead.id, cmd::ToCursor{ lying.id });
    note_by_hand(world, lead.id, cmd::Drop{ lying.id + 1000 });
    assert(world.by_hand.has(lying));
    // Sold by hand it's nobody's.
    lead.store.npc = std::max(shop, 0);
    note_by_hand(world, lead.id, cmd::Sell{ lying.id });
    assert(!world.by_hand.has(lying) && world.by_hand.has(theirs));

    // The next game: the record's read back, by what the save keeps of the item.
    world.act_as(lead);
    assert(world.save().empty());
    auto loaded = store.load("Leader", *data);
    assert(loaded);
    World later(&*data, -1, -1);
    later.characters = &store;
    later.enter(*loaded);
    open_by_hand(later, true);
    assert(std::ranges::count_if(later.lead().character.items, [&](const auto& item) { return later.by_hand.has(item) && item.panel == panel::kStash; }) == 2);
    assert(!later.by_hand.has(found) && !later.by_hand.has(lying));
    std::puts("OK: remembered");

    // A character from before there was a record.
    for (const bool played : { false, true }) {
        World first(&*data, -1, -1);
        begin(first, "Older");
        const auto stashed = junk(), carried = junk();
        pack(first, first.lead(), stashed, panel::kStash);
        pack(first, first.lead(), carried, panel::kInventory);
        open_by_hand(first, played);
        assert(first.by_hand.has(stashed) == played && !first.by_hand.has(carried) && fs::exists(folder / "Older.byhand") == played);
    }
    std::puts("OK: what the stash had counts");
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_by_hand: %s\n", error.what());
    return 1;
}
