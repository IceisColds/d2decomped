// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A quest's chest drops one for each in the game and a hero may hold one: the leader takes one, never tries for the
// others, puts it into the Cube at once and makes the Horadric Staff and Khalim's Will of the parts where they stand (d2d's own).

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <quests.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;
namespace ids = d2d::rules::level_ids;
namespace panel = d2d::d2s::item_panel;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int kMap = 7, kCopies = 8, kTicksEach = 100;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, kMap);
    assert(data);
    set_map_seed(*data, kMap, 0);
    d2d::rules::Rng rng(kMap);
    auto fresh = new_character(*data, d2d::d2s::kBarbarian, "Leader", false, true, rng);
    Character character;
    character.name = "Leader";
    character.character_class = d2d::d2s::kBarbarian;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    character.stats.values[d2d::d2s::kLevel] = 30;
    character.stats.values[d2d::d2s::kMaxLife] = character.stats.values[d2d::d2s::kLife] = 900 << 8;
    std::erase_if(character.items, [](const auto& item) { return item.location == d2d::d2s::item_location::kStored; });
    auto& box = character.items.emplace_back();
    box.id = 9000;
    box.code = "box";
    box.location = d2d::d2s::item_location::kStored;
    box.panel = panel::kInventory;
    for (int quest = 0; quest <= 9; ++quest) d2d::rules::quest::set(character.header.quests[0], quest, 0);
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = true;
    character.expansion = true;
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    const auto arrive = [&](int level) {
        const auto* place = data->level(level);
        assert(place);
        const auto [start_x, start_y] = place->nearest_free(float(place->ds1.width()) / 2, float(place->ds1.height()) / 2);
        world.arrive(place, start_x, start_y, "the test");
    };
    arrive(ids::kLostCity);

    auto& lead = world.lead();
    d2d::autopilot::Brain brain;
    brain.set_enabled(true);
    std::uint32_t now = 1000;
    const auto has = [&](std::string_view code, bool in_cube) {
        return std::ranges::any_of(lead.character.items, [&](const auto& item) { return item.code == code && (!in_cube || item.panel == panel::kCube); }); };
    int next_id = 9100, spare_tries = 0;
    // Till `done`: how many ticks it took.
    const auto play = [&](std::string_view code, auto&& done) {
        for (int copy = 0; copy < kCopies; ++copy) {
            Loot::GroundItem lying;
            lying.id = lying.item.id = next_id++;
            lying.item.code = code;
            lying.x = float(lead.player.x) + float(copy % 3);
            lying.y = float(lead.player.y) + float(copy) / 3.f;
            world.loot.ground.push_back(std::move(lying));
        }
        int ticks = 0;
        for (; ticks < kTicksEach && !done(); ++ticks, now += kTickMs) {
            world.fight.monsters.clear();
            auto decision = brain.tick_party(world);
            std::vector<Order> orders;
            for (auto& command : decision.commands) {
                if (const auto* pickup = std::get_if<cmd::Pickup>(&command)) {
                    const auto lying = std::ranges::find(world.loot.ground, pickup->item, &Loot::GroundItem::id);
                    if (lying != world.loot.ground.end() && has(lying->item.code, false)) ++spare_tries;
                }
                orders.push_back({ lead.id, std::move(command) });
            }
            world.tick(orders, now + kTickMs, now);
        }
        std::printf("%.*s: %d ticks, %d tries for a spare one\n", int(code.size()), code.data(), ticks, spare_tries);
        std::fflush(stdout);
        assert(done() && spare_tries == 0);
    };
    play("msf", [&] { return has("msf", true); });
    play("vip", [&] { return has("hst", false); });
    std::erase_if(lead.character.items, [](const auto& item) { return item.code == "hst"; });
    for (int quest = 0; quest <= 16; ++quest) d2d::rules::quest::set(lead.character.header.quests[0], quest, 0);
    arrive(ids::kTravincal);
    for (const std::string_view part : { std::string_view("qey"), std::string_view("qbr"), std::string_view("qhr") })
        play(part, [&] { return has(part, true); });
    play("qf1", [&] { return has("qf2", false); });
    assert(!has("qey", false) && !has("qf1", false));
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_quest_copies: %s\n", error.what());
    return 1;
}
