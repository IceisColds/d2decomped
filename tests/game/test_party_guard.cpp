// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The leader's mercenary (d2d's own: hiring): in Nightmare's Lut Gholein the autopilot takes on Act 2's guard with
// Holy Freeze in place of a rogue, once; a rogue who wears something of its own stays.
// A leader with a polearm for Insight and too little gold has him paid for by the party, and brought back when he falls. What they
// chip in isn't lent to a follower short of potions before he's paid.
// In Normal a mercenary well behind its hero is let go for a new one near the hero's level, and one that keeps up isn't.
// Fallen, that one makes way too when a new one about as good costs less than bringing it back. The leader buys Normal's
// guard a spear or polearm: it's hired without one, and does next to nothing bare-handed.

#include <autopilot.hpp>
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
#include <utility>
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
    set_map_seed(*data, seed, 1);
    const auto* town = data->level(d2d::rules::level_ids::kLutGholein);
    assert(town);
    // Whether the leader has the freezing guard after a visit to town, its rogue wearing `helm` or not.
    const auto visit = [&](bool helm, bool chip_in = false, bool polearm = false) {
        d2d::rules::Rng rng(seed);
        auto fresh = new_character(*data, d2d::d2s::kSorceress, "Leader", false, true, rng);
        Character character;
        character.name = "Leader";
        character.character_class = d2d::d2s::kSorceress;
        character.header = std::move(fresh.header);
        character.header.difficulty = { 0, 0x81, 0 };
        character.header.merc_seed = 77;
        character.header.merc_type = 0;                                  // Act 1's rogue
        character.stats = fresh.stats;
        character.stats.values[d2d::d2s::kLevel] = 45;
        character.stats.values[d2d::d2s::kGoldBank] = chip_in ? 1000 : 400000;
        if (helm) {
            auto& worn = character.merc_items.emplace_back();
            worn.id = 700;
            worn.code = "hlm";
            worn.identified = true;
            worn.durability = worn.max_durability = 20;
            worn.location = d2d::d2s::item_location::kEquipped;
            worn.slot = d2d::d2s::body_location::kHead;
        }
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        World world(&*data, -1, -1);
        auto friend_of = character;
        world.enter(std::move(character));
        if (chip_in) {
            friend_of.name = "Rich";
            friend_of.items.clear();
            friend_of.header.merc_seed = 0;
            auto poor = friend_of;
            poor.name = "Poor";
            poor.stats.values[d2d::d2s::kGoldBank] = poor.stats.values[d2d::d2s::kGold] = 0;
            friend_of.stats.values[d2d::d2s::kGoldBank] = 24000;          // enough for him once
            world.join(std::move(poor)).offline_follower = true;
            world.join(std::move(friend_of)).offline_follower = true;
            world.act_as(world.lead());
        }
        world.arrive(town, town->start.first, town->start.second, "Lut Gholein");
        world.spawn_merc();
        if (polearm) {
            auto& base = world.lead().character.items.emplace_back();
            base.id = 701;
            base.code = "vou";
            base.quality = 2;
            base.ilvl = 40;
            base.identified = base.socketed = true;
            base.sockets = 4;
            base.durability = base.max_durability = 50;
            base.location = d2d::d2s::item_location::kStored;
            base.panel = d2d::d2s::item_panel::kInventory;
        }
        d2d::autopilot::Brain brain, helper, poor_helper;
        brain.set_enabled(true);
        std::uint32_t now = 1000;
        int hired = 0, fallen = -1;
        for (int tick = 0; tick < 6000; ++tick) {
            if (polearm && fallen < 0 && hired == 1 && world.lead().merc) {     // paid for: he falls, the purse empty
                fallen = tick;
                world.lead().merc->hit_points = 0;
                world.lead().character.header.merc_dead = true;
                world.lead().character.stats.values[d2d::d2s::kGoldBank] = world.lead().character.stats.values[d2d::d2s::kGold] = 0;
                world.players.back()->character.stats.values[d2d::d2s::kGoldBank] = 400000;
                brain = {};
                brain.set_enabled(true);
            }
            std::vector<Order> orders;
            for (auto& command : brain.tick_party(world).commands) {
                if (std::holds_alternative<cmd::Hire>(command)) ++hired;
                orders.push_back({ world.lead().id, std::move(command) });
            }
            if (chip_in) {
                helper.assist(world, *world.players.back(), orders);
                poor_helper.assist(world, *world.players[1], orders);
            }
            world.tick(orders, now + kTickMs, now);
            now += kTickMs;
            if (!in_town(world.level)) break;
        }
        const auto& lead = world.lead();
        const bool freezes = d2d::autopilot::guard_with(world, int(lead.character.header.merc_type), lead.merc_st.level, "Holy Freeze");
        std::printf("helm %d: hired %d, freezes %d, gold %lld\n", int(helm), hired, int(freezes),
                    static_cast<long long>(lead.character.stats.get(d2d::d2s::kGold) + lead.character.stats.get(d2d::d2s::kGoldBank)));
        std::fflush(stdout);
        assert(freezes == (hired == 1) && hired <= 1);
        assert(!polearm || (fallen > 0 && !lead.character.header.merc_dead));
        return freezes;
    };
    // The levels a Normal hero of 16's rogue gains by a visit to town, the hero with one of `level`.
    const auto gained = [&](int level, bool helm, bool fallen = false, bool guarded = false) {
        d2d::rules::Rng rng(seed);
        auto fresh = new_character(*data, d2d::d2s::kSorceress, "Leader", false, true, rng);
        Character character;
        character.name = "Leader";
        character.character_class = d2d::d2s::kSorceress;
        character.header = std::move(fresh.header);
        character.header.merc_seed = 77;
        character.header.merc_dead = fallen;
        character.header.merc_type = guarded ? 6 : 0;                     // Hireling.txt's Id
        character.header.merc_exp = std::uint32_t((level + 1) * (guarded ? 110 : 100) * level * level);     // Hireling.txt's Exp/Lvl, as merc_offer
        character.stats = fresh.stats;
        character.stats.values[d2d::d2s::kLevel] = 16;
        character.stats.values[d2d::d2s::kGoldBank] = 40000;                // it comes with nothing on, and buys that first
        if (helm) {
            auto& worn = character.merc_items.emplace_back();
            worn.id = 700;
            worn.code = "cap";
            worn.identified = true;
            worn.durability = worn.max_durability = 12;
            worn.location = d2d::d2s::item_location::kEquipped;
            worn.slot = d2d::d2s::body_location::kHead;
        }
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        World world(&*data, -1, -1);
        world.enter(std::move(character));
        world.arrive(town, town->start.first, town->start.second, "Lut Gholein");
        if (!fallen) world.spawn_merc();
        const int before = d2d::autopilot::merc_level(world, world.lead());
        std::uint32_t now = 1000;
        for (int stay = 0; stay < (guarded ? 1 : 2); ++stay) {                            // the shops come before the hire: its weapon the next time
            if (stay > 0) world.arrive(town, town->start.first, town->start.second, "Lut Gholein");
            d2d::autopilot::Brain brain;
            brain.set_enabled(true);
            for (int tick = 0; tick < 3000 && in_town(world.level); ++tick) {
                std::vector<Order> orders;
                for (auto& command : brain.tick_party(world).commands) orders.push_back({ world.lead().id, std::move(command) });
                world.tick(orders, now + kTickMs, now);
                now += kTickMs;
            }
        }
        const int after = d2d::autopilot::merc_level(world, world.lead());
        assert(!world.lead().character.header.merc_dead);
        assert(!fallen || world.lead().character.header.merc_seed != 77);
        const auto& worn = world.lead().character.merc_items;
        const auto weapon = std::ranges::find(worn, int(d2d::d2s::body_location::kRightArm), &d2d::d2s::Item::slot);
        const bool guard = d2d::autopilot::guard_with(world, int(world.lead().character.header.merc_type), after, {});
        std::printf("  a guard %d, holds %s\n", int(guard), weapon == worn.end() ? "nothing" : weapon->code.c_str());
        std::fflush(stdout);
        assert(guard == (weapon != worn.end()));
        std::printf("Normal, helm %d: mercenary of level %d, then %d\n", int(helm), before, after);
        std::fflush(stdout);
        return after - before;
    };
    assert(gained(6, false) >= 4);
    assert(gained(13, false) == 0);
    assert(gained(6, true) == 0);
    assert(gained(13, false, true) >= -1);
    assert(gained(13, false, true, true) >= -1);                         // a guard who fell: armed the visit it's back
    // Whether a hero alone keeps a poleaxe for the guard who fell, with a voulge in its hand or nothing.
    const auto keeps = [&](bool armed) {
        d2d::rules::Rng rng(seed);
        auto fresh = new_character(*data, d2d::d2s::kSorceress, "Leader", false, true, rng);
        Character character;
        character.name = "Leader";
        character.character_class = d2d::d2s::kSorceress;
        character.header = std::move(fresh.header);
        character.header.merc_seed = 77;
        character.header.merc_dead = true;
        character.header.merc_type = 6;
        character.header.merc_exp = 26 * 110 * 25 * 25;
        character.stats = fresh.stats;
        character.stats.values[d2d::d2s::kLevel] = 26;
        const auto polearm = [&](std::vector<d2d::d2s::Item>& into, const char* code, int number) -> d2d::d2s::Item& {
            auto& item = into.emplace_back();
            item.id = number;
            item.code = code;
            item.quality = 2;
            item.ilvl = 20;
            item.identified = true;
            item.durability = item.max_durability = 50;
            item.location = d2d::d2s::item_location::kStored;
            item.panel = d2d::d2s::item_panel::kInventory;
            return item;
        };
        polearm(character.items, "pax", 701);
        if (armed) {
            auto& worn = polearm(character.merc_items, "vou", 702);
            worn.location = d2d::d2s::item_location::kEquipped;
            worn.slot = d2d::d2s::body_location::kRightArm;
        }
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        World world(&*data, -1, -1);
        world.enter(std::move(character));
        world.arrive(town, town->start.first, town->start.second, "Lut Gholein");
        world.lead().autopiloted = true;
        world.act_as(world.lead());
        const auto axe = std::ranges::find(world.lead().character.items, "pax", &d2d::d2s::Item::code);
        assert(axe != world.lead().character.items.end());
        const bool kept = d2d::autopilot::fate_of(world, *axe) == d2d::autopilot::ItemFate::keep;
        std::printf("a fallen guard armed %d: the poleaxe kept %d\n", int(armed), int(kept));
        std::fflush(stdout);
        return kept;
    };
    assert(keeps(false));
    assert(!keeps(true));
    assert(visit(false));
    assert(!visit(true));
    data->rules.ladder_runewords = true;
    assert(!visit(false, true));
    assert(visit(false, true, true));
    std::puts("OK: Holy Freeze hired in Nightmare");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_guard: %s\n", error.what());
    return 1;
}
