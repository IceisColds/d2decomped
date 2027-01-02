// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A quest weapon in hand (d2d's own: game.exe has no autopilot). An Amazon with full bags takes Khalim's Will to the
// Compelling Orb: room is made for her spear first, which was laid down in Travincal and left there, and it's back in
// her hands once the orb's broken.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <quests.hpp>
#include <route.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    const std::string spear_code = "tri";
    namespace ids = d2d::rules::level_ids;
    namespace place = d2d::d2s::item_location;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kAmazon, "Kira", false, true, rng);
    Character character;
    character.name = "Kira";
    character.character_class = d2d::d2s::kAmazon;
    character.header = std::move(fresh.header);
    character.header.difficulty = {};
    character.header.difficulty[0] = 0x80 | 2;                      // Normal, in Act 3
    character.stats = fresh.stats;
    character.stats.values[d2d::d2s::kLevel] = 20;
    character.stats.values[d2d::d2s::kGold] = 20000;
    character.stats.values[d2d::d2s::kStr] = character.stats.values[d2d::d2s::kDex] = 80;
    const auto give = [&](const char* code, int column, int row) -> d2d::d2s::Item& {
        auto& item = character.items.emplace_back();
        item.code = code;
        item.quality = 2;
        item.identified = true;
        item.location = place::kStored;
        item.panel = d2d::d2s::item_panel::kInventory;
        item.column = column;
        item.row = row;
        return item;
    };
    auto& spear = give(spear_code.c_str(), 0, 0);
    spear.location = place::kEquipped;
    spear.slot = d2d::d2s::body_location::kRightArm;
    spear.durability = spear.max_durability = 35;
    give("qf2", 0, 0).durability = 1;                               // two by three, and potions in every other cell
    for (int column = 0; column < 10; ++column)
        for (int row = 0; row < 4; ++row)
            if (column >= 2 || row == 3) give(column % 2 ? "hp3" : "mp3", column, row);
    for (int quest = 0; quest < d2d::rules::KhalimQuest::kQuest; ++quest) d2d::rules::quest::set(character.header.quests[0], quest, 0);
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = true;
    character.expansion = true;
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    auto& kira = world.lead();
    const Level* travincal = data->level(ids::kTravincal);
    assert(travincal);
    const auto orb = d2d::autopilot::placed_object(*travincal, 404);
    assert(orb);
    world.arrive(travincal, orb->first - 6.f, orb->second + 6.f, "the test");

    d2d::autopilot::Brain brain;
    brain.set_enabled(true);
    const auto spear_at = [&] {
        const auto found = std::ranges::find(kira.character.items, spear_code, &d2d::d2s::Item::code);
        return found == kira.character.items.end() ? -1 : found->location;
    };
    bool wielded = false, laid_down = false;
    std::uint32_t now = 1000;
    std::string objective;
    for (int tick = 0; tick < 3000 && !(world.temple.orb_broken && spear_at() == place::kEquipped); ++tick, now += kTickMs) {
        world.fight.monsters.clear();
        kira.character.stats.values[d2d::d2s::kLife] = kira.character.stats.get(d2d::d2s::kMaxLife);
        auto decision = brain.tick_party(world);
        objective = decision.status.objective;
        std::vector<Order> orders;
        for (auto& command : decision.commands) orders.push_back({ kira.id, std::move(command) });
        world.tick(orders, now + kTickMs, now);
        wielded = wielded || std::ranges::any_of(kira.character.items, [](const auto& item) { return item.code == "qf2" && item.location == place::kEquipped; });
        laid_down = laid_down || std::ranges::any_of(world.loot.ground, [&](const auto& lying) { return lying.item.code == spear_code; });
    }
    std::printf("Khalim's Will held %d, the orb broken %d, the spear laid down %d and now at %d, %s\n", int(wielded), int(world.temple.orb_broken), int(laid_down), spear_at(), objective.c_str());
    std::fflush(stdout);
    assert(wielded && world.temple.orb_broken);
    assert(!laid_down && spear_at() == place::kEquipped);
    std::puts("OK: full bags make room for her spear, and she has it back");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_quest_weapon: %s\n", error.what());
    return 1;
}
