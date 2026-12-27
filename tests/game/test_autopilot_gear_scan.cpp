// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <character_store.hpp>
#include <gamedata_load.hpp>
#include <gear_advisor.hpp>
#include <party_gear.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <utility>

int main() {
    namespace fs = std::filesystem;
    namespace save = d2d::d2s;
    using namespace d2d::game;
    const auto* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const auto* patch = std::getenv("D2_PATCH_INSTALLER");
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, 4660);
    assert(data);
    d2d::rules::Rng rng(4660);
    auto fresh = new_character(*data, save::kSorceress, "Lyra", false, true, rng);
    Character ch;
    ch.name = "Lyra";
    ch.character_class = save::kSorceress;
    ch.header = std::move(fresh.header);
    ch.stats = fresh.stats;
    ch.stats.values[save::kLevel] = 30;
    ch.panel = panel_stats(*data, ch.header, ch.items, ch.stats);
    World world(&*data, -1, -1);
    world.enter(std::move(ch));
    auto& hero = world.lead();
    world.act_as(hero);
    auto& items = hero.character.items;
    items.clear();
    save::Item ring;
    ring.id = 90100;
    ring.uid = 101;
    ring.code = "rin";
    ring.identified = true;
    ring.location = save::item_location::kStored;
    ring.panel = save::item_panel::kInventory;
    ring.props = { { .stat = save::kMagicFind, .value = 25 }, { .stat = save::kMaxLife, .value = 20 } };
    items.push_back(ring);
    const auto single = d2d::autopilot::advise_gear(world);
    assert(single.size() == 1 && single.front().after.find == 25);
    assert(single.front().after.life - single.front().before.life == 20);
    const auto plan = d2d::autopilot::plan_party_gear(world, "Lyra");
    assert(plan.moves.size() == 1 && plan.moves.front().tip.hero == "Lyra");
    assert(plan.priority == "Lyra" && plan.moves.front().after == 0);
    world.by_hand.gear.insert(ring.uid);
    assert(d2d::autopilot::plan_party_gear(world).moves.empty());
    world.by_hand.gear.clear();
    ring.id++;
    ring.uid++;
    ring.panel = save::item_panel::kStash;
    items.push_back(ring);
    const auto pair = d2d::autopilot::advise_gear(world);
    assert(pair.size() == 2 && pair.front().slot == "Both rings" && pair.front().after.find == 50);
    assert(world.actor == &hero && items.size() == 2);
    assert(items[0].panel == save::item_panel::kInventory && items[1].panel == save::item_panel::kStash);
    assert(std::ranges::all_of(items, [](const auto& item) { return item.location == save::item_location::kStored; }));
    items[0].identified = false;
    items[1].durability = 0;
    items[1].max_durability = 20;
    assert(d2d::autopilot::advise_gear(world).empty());
}
