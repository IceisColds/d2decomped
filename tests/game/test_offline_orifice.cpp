// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Seed 4660's true tomb is Tal Rasha's third (level 68). The offline party
// has to put the Horadric Staff in that orifice from the tomb entrance.

#include <autopilot.hpp>
#include <character.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <quests.hpp>
#include <world.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    const char* root = std::getenv("D2_MPQ_DIR");
    const char* home = std::getenv("HOME");
    const fs::path data_dir = root ? fs::path(root) : fs::path(home ? home : "") / "Workspace/private/diablo2";
    if (!fs::exists(data_dir / "d2data.mpq")) {
        std::printf("SKIP: no d2data.mpq in %s\n", data_dir.string().c_str());
        return D2D_TEST_SKIPPED;
    }
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(data_dir, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    if (!data->patched) {
        std::printf("SKIP: these checks are 1.14d's (set D2_PATCH_INSTALLER)\n");
        return D2D_TEST_SKIPPED;
    }

    d2d::rules::Rng rng(seed);
    const auto make = [&](int character_class, const char* name) {
        auto fresh = new_character(*data, character_class, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = character_class;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        character.stats.values[d2d::d2s::kLevel] = 27;
        character.stats.values[d2d::d2s::kMaxLife] = 800 << 8;
        character.stats.values[d2d::d2s::kLife] = 800 << 8;
        character.stats.values[d2d::d2s::kGold] = 0;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };

    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(1, "Lyra"));
    world.join(make(3, "Galen"));
    world.join(make(4, "Rurik"));
    world.join(make(2, "Nox"));
    world.join(make(0, "Kira"));
    world.act_as(world.lead());
    assert(world.players.size() == 5);
    for (const auto& player : world.players) player->offline_follower = player.get() != &world.lead();

    assert(world.tombs.true_tomb == d2d::rules::level_ids::kFirstTalRashasTomb + 2);
    const Level* tomb = data->level(world.tombs.true_tomb);
    assert(tomb);
    const auto orifice = std::ranges::find_if(tomb->units, [](const auto& unit) {
        return unit.type == d2d::rules::unit_type::kObject && unit.id == 152;
    });
    assert(orifice != tomb->units.end());

    namespace quest = d2d::rules::quest;
    for (auto& player : world.players) {
        auto& bits = player->character.header.quests[0];
        quest::set(bits, d2d::rules::ActTwoOpening::kQuest, 0);
        quest::set(bits, d2d::rules::ActTwoOpening::kQuest, 13);
        quest::set(bits, d2d::rules::RadamentQuest::kQuest, 0);
        quest::set(bits, d2d::rules::RadamentQuest::kQuest, 13);
        d2d::d2s::Item staff;
        staff.code = "hst";
        staff.identified = true;
        staff.location = d2d::d2s::item_location::kStored;
        staff.panel = d2d::d2s::item_panel::kCube;
        player->character.items.push_back(std::move(staff));
        world.act_as(*player);
        world.item_ids();
    }
    world.act_as(world.lead());

    const auto& entrance = tomb->warps.at(0);
    world.arrive(tomb, entrance.x, entrance.y, "the entrance");
    for (std::size_t slot = 1; slot < world.players.size(); ++slot) {
        auto& member = *world.players[slot];
        std::tie(member.player.x, member.player.y) = tomb->nearest_free(world.lead().player.x + float(slot), world.lead().player.y);
        member.target_x = member.player.x;
        member.target_y = member.player.y;
    }

    std::array<d2d::autopilot::Brain, 5> brains;
    brains.front().set_enabled(true);
    std::uint32_t now = 60 * kTickMs;
    constexpr int limit = 30000;
    int last_area = world.level->id;
    std::string last_objective;
    for (int tick = 0; tick < limit && !world.tombs.staff_placed; ++tick, now += kTickMs) {
        auto decision = brains.front().tick_party(world);
        if (decision.action != d2d::autopilot::ClientAction::none) {
            std::fprintf(stderr, "restart at tick %d area %d objective %s\n", tick, world.level->id, decision.status.objective.c_str());
            return 1;
        }
        if (tick % 1500 == 0 || last_area != world.level->id || last_objective != decision.status.objective) {
            std::printf("Tick %d area %d objective %s\n", tick, world.level->id, decision.status.objective.c_str());
            std::fflush(stdout);
        }
        last_area = world.level->id;
        last_objective = decision.status.objective;
        std::vector<Order> orders;
        for (auto& command : decision.commands) orders.push_back({ world.lead().id, std::move(command) });
        for (std::size_t slot = 1; slot < brains.size(); ++slot) {
            brains[slot].assist(world, *world.players[slot], orders);
            assert(world.actor == &world.lead());
        }
        world.tick(orders, now + kTickMs, now);
    }

    if (!world.tombs.staff_placed) {
        const auto* held = world.lead().held ? world.lead().held->code.c_str() : "";
        std::fprintf(stderr, "staff not placed: area %d at %.1f %.1f held %s objective %s\n",
                     world.level->id, double(world.lead().player.x), double(world.lead().player.y), held, last_objective.c_str());
        return 1;
    }
    std::printf("OK: staff placed in true tomb %d\n", world.tombs.true_tomb);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_offline_orifice: %s\n", error.what());
    return 1;
}
