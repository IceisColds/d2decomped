// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// An Amazon on the autopilot has her Valkyrie out though it takes near half her mana, and another once she falls
// (d2d's own: game.exe has no autopilot).

#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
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

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kAmazon, "Kira", false, true, rng);
    Character amazon;
    amazon.name = "Kira";
    amazon.character_class = d2d::d2s::kAmazon;
    amazon.header = std::move(fresh.header);
    amazon.stats = fresh.stats;
    amazon.items = std::move(fresh.items);
    auto& stats = amazon.stats.values;
    stats[d2d::d2s::kLevel] = 30;
    stats[d2d::d2s::kGold] = 20000;
    stats[d2d::d2s::kMaxLife] = stats[d2d::d2s::kLife] = 380 << 8;
    stats[d2d::d2s::kMaxMana] = stats[d2d::d2s::kMana] = 62 << 8;                 // hers at 30
    const int valkyrie = data->skills.by_name.at("Valkyrie");
    const auto& own = data->skills.class_ids[d2d::d2s::kAmazon];
    amazon.stats.skills[std::size_t(std::ranges::find(own, valkyrie) - own.begin())] = 1;
    amazon.panel = panel_stats(*data, amazon.header, amazon.items, amazon.stats);
    amazon.fresh = true;
    amazon.expansion = true;
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(amazon));
    auto& kira = world.lead();
    const Level* moor = data->level(d2d::rules::level_ids::kBloodMoor);
    assert(moor);
    const auto [spot_x, spot_y] = moor->nearest_free(float(moor->ds1.width()) / 2, float(moor->ds1.height()) / 2);
    world.arrive(moor, spot_x, spot_y, "the test");
    d2d::autopilot::Brain brain;
    brain.set_enabled(true);
    std::uint32_t now = 1000;
    const auto out = [&] { return std::ranges::count_if(kira.pets, [&](const auto& pet) { return pet.skill == valkyrie && pet.monster.alive(); }); };
    // How often she's called in so many seconds, no foe about.
    const auto calls = [&](int seconds) {
        int called = 0;
        for (int tick = 0; tick < 25 * seconds; ++tick, now += kTickMs) {
            world.fight.monsters.clear();
            auto decision = brain.tick_party(world);
            std::vector<Order> orders;
            for (auto& command : decision.commands) {
                const auto* used = std::get_if<cmd::UseSkill>(&command);
                called += int(used && used->skill == valkyrie);
                orders.push_back({ kira.id, std::move(command) });
            }
            world.tick(orders, now + kTickMs, now);
        }
        std::printf("%d calls in %d seconds, %d out\n", called, seconds, int(out()));
        std::fflush(stdout);
        return called;
    };
    assert(calls(10) >= 1 && out() == 1);
    assert(calls(30) == 0 && out() == 1);
    kira.pets.clear();
    assert(calls(30) >= 1 && out() == 1);
    std::puts("OK: her Valkyrie is out, and out again when she falls");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_valkyrie: %s\n", error.what());
    return 1;
}
