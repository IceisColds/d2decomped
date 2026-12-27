// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Potions for the mercenary (d2d's own: game.exe has no autopilot): a hero in the field gives him a healing potion at
// half his life, and keeps the last two. One who's well gets none. With the potions in the bags, not the belt, the same.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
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
    set_map_seed(*data, seed, 0);
    // The potions given in two seconds of the field by a hero with `carried` of them, his mercenary at `percent` of his life;
    // `bags`: none of them in the belt.
    const auto given = [&](int carried, int percent, bool bags = false) {
        d2d::rules::Rng rng(seed);
        auto fresh = new_character(*data, d2d::d2s::kBarbarian, "Leader", false, true, rng);
        Character character;
        character.name = "Leader";
        character.character_class = d2d::d2s::kBarbarian;
        character.header = std::move(fresh.header);
        character.header.merc_seed = 77;
        character.header.merc_type = 0;                                  // Act 1's rogue
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        std::erase_if(character.items, [](const d2d::d2s::Item& item) { return item.location != d2d::d2s::item_location::kEquipped; });
        for (int slot = 0; slot < carried; ++slot) {
            auto& potion = character.items.emplace_back();
            potion.id = 900 + slot;
            potion.code = "hp1";
            potion.quality = 2;
            potion.identified = true;
            potion.location = bags ? d2d::d2s::item_location::kStored : d2d::d2s::item_location::kBelt;
            if (bags) potion.panel = d2d::d2s::item_panel::kInventory;
            else potion.slot = slot;
            potion.column = slot;
        }
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        World world(&*data, -1, -1);
        world.enter(std::move(character));
        const auto* moor = data->level(d2d::rules::level_ids::kBloodMoor);
        assert(moor);
        world.arrive(moor, moor->start.first, moor->start.second, "Blood Moor");
        world.spawn_merc();
        auto& lead = world.lead();
        assert(lead.merc);
        lead.merc->hit_points = world.fight.merc_max_life() * percent / 100;
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        std::uint32_t now = 1000;
        world.tick({}, now, now - kTickMs);                              // the items get their ids
        int drunk = 0;
        for (int tick = 0; tick < 50; ++tick, now += kTickMs) {
            std::vector<Order> orders;
            for (auto& command : brain.tick_party(world).commands) {
                if (const auto* belt = std::get_if<cmd::UseBelt>(&command)) drunk += belt->merc;
                drunk += std::holds_alternative<cmd::MercItem>(command);
                orders.push_back({ lead.id, std::move(command) });
            }
            world.tick(orders, now + kTickMs, now);
        }
        const auto left = std::ranges::count_if(lead.character.items, [](const d2d::d2s::Item& item) { return item.code == "hp1"; });
        std::printf("%d potions%s, he at %d%%: %d given, %d left, he heals %d\n", carried, bags ? " in the bags" : "", percent, drunk, int(left), int(lead.merc_heal_until > 0));
        std::fflush(stdout);
        assert(!lead.held && int(left) == carried - drunk && (lead.merc_heal_until > 0) == (drunk > 0));
        return drunk;
    };
    const int hurt = given(4, 40), well = given(4, 90), last = given(2, 40);
    assert(hurt == 1 && well == 0 && last == 0);
    const int handed = given(4, 40, true), unneeded = given(4, 90, true), kept = given(2, 40, true);
    assert(handed == 1 && unneeded == 0 && kept == 0);
    std::puts("OK: a hurt mercenary gets a potion, one who's well or a hero's last two don't go to him");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_guard_potions: %s\n", error.what());
    return 1;
}
