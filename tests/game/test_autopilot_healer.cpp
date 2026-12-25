// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A hurt hero gets to the healer from any side (d2d's own): with Akara's fire between them the talk's own walk round
// it was called back each tick, at the last of her stops. An Amazon at 22 life of 89 left town as she came, 900 times in one game.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <world.hpp>

#include <cassert>
#include <cmath>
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
    constexpr int seed = 16;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    set_map_seed(*data, seed, 0);
    const auto fresh = new_character(*data, d2d::d2s::kAmazon, "Hurt", false, true, rng);
    int tried = 0, healed = 0;
    for (int around = 0; around < 16; ++around) {
        Character character;
        character.name = "Hurt";
        character.character_class = d2d::d2s::kAmazon;
        character.header = fresh.header;
        character.stats = fresh.stats;
        character.items = fresh.items;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        World world(&*data, -1, -1);
        world.enter(std::move(character));
        auto& lead = world.lead();
        lead.autopiloted = true;
        std::size_t akara = 0;
        while (akara < world.level->npcs.size() && world.level->npcs[akara].hc_idx != d2d::rules::monster_ids::kAkara) ++akara;
        assert(akara < world.level->npcs.size());
        assert(!world.level->npcs[akara].path.empty());
        const auto [stop_x, stop_y] = world.level->npcs[akara].path.back();                // behind the fire
        const float angle = float(around) * 0.3927f;
        const float spot_x = stop_x + 2.3f * std::cos(angle), spot_y = stop_y + 2.3f * std::sin(angle);
        if (world.level->blocked(spot_x, spot_y, 0x1c09)) continue;
        lead.player.x = spot_x;
        lead.player.y = spot_y;
        lead.player.path.clear();
        const auto most = lead.character.stats.get(d2d::d2s::kMaxLife);
        lead.character.stats.values[d2d::d2s::kLife] = most / 4;
        d2d::autopilot::Brain runner;
        runner.set_enabled(true);
        std::uint32_t now = 60 * kTickMs;
        bool whole = false;
        for (int tick = 0; tick < 250 && !whole; ++tick, now += kTickMs) {
            world.npc_states[akara].x = stop_x;
            world.npc_states[akara].y = stop_y;
            std::vector<Order> orders;
            auto decision = runner.tick_party(world);
            for (auto& command : decision.commands) orders.push_back({ lead.id, std::move(command) });
            world.tick(orders, now + kTickMs, now);
            whole = lead.character.stats.get(d2d::d2s::kLife) >= most;
        }
        ++tried;
        healed += int(whole);
        if (!whole) std::printf("not healed from %.1f,%.1f: Akara at %.1f,%.1f\n", double(spot_x), double(spot_y), double(world.npc_states[akara].x), double(world.npc_states[akara].y));
    }
    std::printf("healed from %d of %d sides\n", healed, tried);
    std::fflush(stdout);
    assert(tried >= 6 && healed == tried);
    std::puts("OK: a hurt hero is healed from every side of the healer");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_healer: %s\n", error.what());
    return 1;
}
