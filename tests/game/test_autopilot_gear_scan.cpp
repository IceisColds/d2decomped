// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <character_store.hpp>
#include <gamedata_load.hpp>
#include <gear_advisor.hpp>
#include <party_gear.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>

int main() try {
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
    Character own;
    own.name = "Lyra";
    own.character_class = save::kSorceress;
    own.header = std::move(fresh.header);
    own.stats = fresh.stats;
    own.stats.values[save::kLevel] = 30;
    own.panel = panel_stats(*data, own.header, own.items, own.stats);
    World world(&*data, -1, -1);
    world.enter(std::move(own));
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
    // A shield isn't offered in place of the only weapon, a two-handed one, whatever its bonuses.
    hero.character.stats.values[save::kStr] = 50;
    save::Item staff = ring;
    staff.id = 90110;
    staff.uid = 110;
    staff.code = "sst";
    staff.props.clear();
    staff.location = save::item_location::kEquipped;
    staff.panel = 0;
    staff.slot = save::body_location::kRightArm;
    save::Item shield = ring;
    shield.id = 90111;
    shield.uid = 111;
    shield.code = "buc";
    shield.props = { { .stat = save::kMaxLife, .value = 200 } };
    items.push_back(shield);
    const auto offers_shield = [&] {
        return std::ranges::any_of(d2d::autopilot::advise_gear(world), [](const auto& tip) { return tip.slot == "Left hand" || tip.slot == "Right hand"; });
    };
    assert(offers_shield());
    items.push_back(staff);
    assert(gear_active(items.back()) && !offers_shield());
    items.resize(2);
    items[0].identified = false;
    items[1].durability = 0;
    items[1].max_durability = 20;
    assert(d2d::autopilot::advise_gear(world).empty());
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_gear_scan: %s\n", error.what());
    return 1;
}
