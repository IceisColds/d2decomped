// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The leader's mercenary (d2d's own: hiring): in Nightmare's Lut Gholein the autopilot takes on Act 2's guard with
// Holy Freeze in place of a rogue, once; a rogue who wears something of its own stays.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <runewords.hpp>
#include <world.hpp>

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
    const auto visit = [&](bool helm) {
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
        character.stats.values[d2d::d2s::kGoldBank] = 400000;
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
        world.enter(std::move(character));
        world.arrive(town, town->start.first, town->start.second, "Lut Gholein");
        world.spawn_merc();
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        std::uint32_t now = 1000;
        int hired = 0;
        for (int tick = 0; tick < 6000; ++tick) {
            std::vector<Order> orders;
            for (auto& command : brain.tick_party(world).commands) {
                if (std::holds_alternative<cmd::Hire>(command)) ++hired;
                orders.push_back({ world.lead().id, std::move(command) });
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
        return freezes;
    };
    assert(visit(false));
    assert(!visit(true));
    std::puts("OK: Holy Freeze hired in Nightmare");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_guard: %s\n", error.what());
    return 1;
}
