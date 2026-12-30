// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A hero on the way home for potions gets out when life runs low, monsters or not (d2d's own). Out of potions he
// meant to go once no one was near, and that alone kept him from fleeing: a Barbarian fought Nightmare's Baal without
// one for up to a minute, till a new game had Baal whole again. Needs the game's MPQs (D2_MPQ_DIR).

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <variant>
#include <vector>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    set_map_seed(*data, seed, 0);
    auto fresh = new_character(*data, d2d::d2s::kBarbarian, "Rurik", false, true, rng);
    Character character;
    character.name = "Rurik";
    character.character_class = d2d::d2s::kBarbarian;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    character.expansion = true;
    character.stats.values[d2d::d2s::kGold] = 5000;
    // Not a potion left, and one of the starting ones a scroll home.
    auto scroll = std::ranges::find_if(character.items, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_healing(item.code); });
    assert(scroll != character.items.end());
    scroll->code = "tsc";
    scroll->location = d2d::d2s::item_location::kStored;
    scroll->panel = d2d::d2s::item_panel::kInventory;
    std::erase_if(character.items, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_healing(item.code); });
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    auto& rurik = world.lead();
    rurik.autopiloted = true;
    const int scroll_id = std::ranges::find(rurik.character.items, "tsc", &d2d::d2s::Item::code)->id;
    const auto read = *std::ranges::find(rurik.character.items, "tsc", &d2d::d2s::Item::code);
    auto& open = const_cast<Level&>(*data->level(d2d::rules::level_ids::kBlackMarsh));
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    rurik.player.x = rurik.target_x = rurik.player.goal_x = 40.f;
    rurik.player.y = rurik.target_y = rurik.player.goal_y = 41.f;
    world.fight.monsters.clear();
    world.fight.monsters.emplace_back(make_monster(*data, data->monsters.by_id.at("fallen1"), 41.f, 41.f, rng, 0)).id = 1000;

    d2d::autopilot::Brain brain;
    brain.set_enabled(true);
    const auto most = rurik.character.stats.get(d2d::d2s::kMaxLife);
    bool homeward = false;
    // Whether the scroll is read within a second at that much life.
    const auto leaves_at = [&](int percent) {
        rurik.character.stats.values[d2d::d2s::kLife] = most * percent / 100;
        for (int tick = 0; tick < 25; ++tick) {
            const auto decision = brain.tick_party(world);
            homeward = homeward || decision.status.objective == "Back to town";
            if (std::ranges::any_of(decision.commands, [&](const Command& command) {
                    const auto* used = std::get_if<cmd::UseItem>(&command);
                    return used && used->item == scroll_id; })) return true;
        }
        return false;
    };
    assert(!leaves_at(90) && homeward);                    // he means to go, but fights the one beside him first
    assert(leaves_at(38));
    // And through his portal at once: he stood by it up to 20 ticks, in 1,400 of 2,400 emergency exits till his life was gone.
    std::uint32_t now = 100000;
    for (int trip = 0; trip < 6; ++trip) {
        world.level = &open;
        world.fight.enter(&open);
        rurik.player.x = rurik.target_x = rurik.player.goal_x = 40.f;
        rurik.player.y = rurik.target_y = rurik.player.goal_y = 41.f;
        rurik.player.path.clear();
        rurik.player.walking = false;
        rurik.pmode = -1;
        rurik.just_portaled_until = 0;
        if (std::ranges::none_of(rurik.character.items, [&](const d2d::d2s::Item& item) { return item.id == scroll_id; })) rurik.character.items.push_back(read);
        int opened = -1, left = -1;
        for (int tick = 0; tick < 200 && left < 0; ++tick, now += kTickMs) {
            world.fight.monsters.clear();
            if (world.level == &open) world.fight.monsters.emplace_back(make_monster(*data, data->monsters.by_id.at("fallen1"), 48.f, 41.f, rng, 0)).id = 1000;
            rurik.character.stats.values[d2d::d2s::kLife] = most * 38 / 100;
            std::vector<Order> orders;
            for (const auto& command : brain.tick_party(world).commands) {
                if (std::holds_alternative<cmd::UseItem>(command) && opened < 0) opened = tick;
                orders.push_back({ rurik.id, command });
            }
            world.tick(orders, now + kTickMs, now);
            if (in_town(world.level)) left = tick;
        }
        std::printf("trip %d: portal at tick %d, home at %d\n", trip, opened, left);
        std::fflush(stdout);
        assert(left >= 0 && left - std::max(opened, 0) <= 4);
        if (trip % 2 == 0) world.portal[0] = world.portal[1] = {};      // the next one through a new portal, or the one still open
        for (int tick = 0; tick < 80 + trip * 3; ++tick) static_cast<void>(brain.tick_party(world));      // some of the town's errands
    }
    std::puts("OK: on his way home already, he still runs when his life is low, and doesn't wait by his portal");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_way_home: %s\n", error.what());
    return 1;
}
