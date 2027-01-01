// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <character.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <independent_party.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <world.hpp>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <stdexcept>
#include <utility>

// The one sent to the Countess is called back while the leader is out in the
// field on autopilot: the leader goes home too, and the party is one again.
int main() try {
    using namespace d2d::game;
    namespace ids = d2d::rules::level_ids;
    const auto* root = std::getenv("D2_MPQ_DIR");
    if (!root || !std::filesystem::exists(std::filesystem::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const auto* patch = std::getenv("D2_PATCH_INSTALLER");
    auto data = load_game_data(root, patch ? std::filesystem::path(patch) : std::filesystem::path{}, 4660);
    if (!data) throw std::runtime_error("data");
    d2d::rules::Rng random(7);
    const auto create = [&](const char* name) {
        auto fresh = new_character(*data, 1, name, false, true, random);
        Character hero;
        hero.name = name;
        hero.expansion = true;
        hero.character_class = 1;
        hero.header = std::move(fresh.header);
        hero.stats = std::move(fresh.stats);
        hero.items = std::move(fresh.items);
        hero.panel = panel_stats(*data, hero.header, hero.items, hero.stats);
        return hero;
    };
    World world(&*data, -1, -1);
    world.enter(create("One"));
    auto& runner = world.join(create("Two"));
    auto& escort = world.join(create("Three"));
    runner.offline_follower = escort.offline_follower = true;
    auto& leader = world.lead();
    const auto* town = world.level;
    d2d::autopilot::IndependentParty party;
    if (!party.start_countess(world, runner.id)) throw std::runtime_error("not sent");
    party.prepare(world, true, false, {});
    const auto* field = data->level(ids::kBloodMoor);
    if (!field) throw std::runtime_error("no field");
    world.go_alone(field, field->start.first, field->start.second, "test");
    if (leader.on_level != field || escort.on_level != field || runner.on_level != town) throw std::runtime_error("not apart");
    party.request(false);
    for (std::uint32_t now = 50000; now < 50000 + 1500 * kTickMs; now += kTickMs) {
        party.prepare(world, true, false, {});
        if (!party.active()) {
            if (world.level != town || world.split_levels || world.runner_id != -1) throw std::runtime_error("regrouped wrongly");
            return 0;
        }
        party.tick(world, {}, now + kTickMs, now, true);
    }
    throw std::runtime_error("the leader never came home");
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
