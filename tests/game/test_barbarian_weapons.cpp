// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A Barbarian's hands (d2d's own: gain_of, goes_on): with a point in Double Swing the autopilot puts a weapon in each
// and leaves the shield, a mace before a sword as good. Without one he holds a weapon and a shield. A shield
// fills the other hand only until there's a second weapon. A Necromancer's wand is a stick to him, whatever it teaches. Alone he goes on with Frenzy where one in a party turns to shouts.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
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
#include <string>
#include <utility>
#include <vector>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    namespace body = d2d::d2s::body_location;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    set_map_seed(*data, seed, 0);
    const auto* town = data->level(d2d::rules::level_ids::kRogueEncampment);
    assert(town);
    // What he has in the right hand and the left once he has put on what he likes of `bags`.
    const int raise = data->skills.by_name.at("Raise Skeleton");
    const auto hands = [&](int points, const std::vector<std::string>& bags) {
        d2d::rules::Rng rng(seed);
        auto fresh = new_character(*data, d2d::d2s::kBarbarian, "Rurik", false, true, rng);
        Character character;
        character.name = "Rurik";
        character.character_class = d2d::d2s::kBarbarian;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.stats.values[d2d::d2s::kLevel] = 14;
        character.stats.values[d2d::d2s::kStr] = 60;
        character.stats.values[d2d::d2s::kDex] = 40;
        const auto& ids = data->skills.class_ids[std::size_t(d2d::d2s::kBarbarian)];
        character.stats.skills[std::size_t(std::ranges::find(ids, data->skills.by_name.at("Double Swing")) - ids.begin())] = std::uint8_t(points);
        int column = 0;
        for (const auto& code : bags) {
            auto& item = character.items.emplace_back();
            item.id = 700 + column;
            item.code = code;
            item.quality = 2;
            item.identified = true;
            item.defense = 10;
            item.durability = item.max_durability = 30;
            item.location = d2d::d2s::item_location::kStored;
            item.panel = d2d::d2s::item_panel::kInventory;
            if (code == "ywn") item.props = { { .stat = d2d::d2s::kSingleSkill, .param = raise, .value = 3 }, { .stat = d2d::d2s::kSingleSkill, .param = raise + 1, .value = 3 } };
            item.column = column;
            column += 2;
        }
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        World world(&*data, -1, -1);
        world.enter(std::move(character));
        world.arrive(town, town->start.first, town->start.second, "camp");
        std::uint32_t now = 1000;
        world.tick({}, now + kTickMs, now);                              // his items have ids from here on
        now += kTickMs;
        for (int turn = 0; turn < 8; ++turn) {
            std::vector<Command> commands;
            if (!d2d::autopilot::equip_upgrade(world, commands)) break;
            std::vector<Order> orders;
            for (auto& command : commands) orders.push_back({ world.lead().id, std::move(command) });
            world.tick(orders, now + kTickMs, now);
            now += kTickMs;
        }
        std::pair<std::string, std::string> held;
        for (const auto& item : world.lead().character.items) {
            if (item.location != d2d::d2s::item_location::kEquipped) continue;
            if (item.slot == body::kRightArm) held.first = item.code;
            if (item.slot == body::kLeftArm) held.second = item.code;
        }
        assert(d2d::autopilot::endgame_level(d2d::autopilot::snapshot_from(world)) > 99);
        auto other = world.lead().character;
        other.name = "Other";
        world.join(std::move(other)).offline_follower = true;
        world.act_as(world.lead());
        assert(d2d::autopilot::endgame_level(d2d::autopilot::snapshot_from(world)) == d2d::autopilot::kEndgameLevel);
        std::printf("Double Swing %d: %s and %s\n", points, held.first.c_str(), held.second.c_str());
        std::fflush(stdout);
        return held;
    };
    assert(hands(0, { "mst", "fla", "lrg" }).second == "lrg");
    const auto both = hands(1, { "mst", "fla", "lrg" });
    assert((both == std::pair<std::string, std::string>{ "mst", "fla" }) || (both == std::pair<std::string, std::string>{ "fla", "mst" }));
    const auto better = hands(1, { "lsd", "mst", "mst" });                 // the long sword does more, but his mastery is of maces
    assert(better.first == "mst" && better.second == "mst");
    const auto shop = hands(1, { "mst", "mst", "ywn" });                 // from a shop in Act 2, over a mace
    assert(shop.first == "mst" && shop.second == "mst");
    d2d::autopilot::Snapshot grown;                                      // the dexterity a flail asks for, then life
    grown.game_data = &*data;
    grown.character_class = d2d::d2s::kBarbarian;
    grown.level = 14;
    grown.stat_points = 1;
    grown.strength = 60;
    grown.dexterity = data->rules.item_info.at("fla").req_dex - 1;
    grown.vitality = 60;
    assert(d2d::autopilot::next_stat(grown) == 2);
    ++grown.dexterity;
    assert(d2d::autopilot::next_stat(grown) == 3);
    // By level 85 all four that make his blows and his life are full, with a Berserk for what no blow hurts.
    grown.skill_points = 0;
    grown.stat_points = 0;
    grown.strength = grown.dexterity = 100;
    const auto learned = [&](const char* name) {
        const auto& ids = data->skills.class_ids[std::size_t(d2d::d2s::kBarbarian)];
        return int(grown.skills[std::size_t(std::ranges::find(ids, data->skills.by_name.at(name)) - ids.begin())]); };
    constexpr int kGiven = 12;                                           // by quests, over the three difficulties
    for (int level = 1; level <= 85; ++level) {
        if (level == 48) {                                                // his resistances before the last of his Frenzy
            assert(learned("Natural Resistance") == 5);
            assert(learned("Frenzy") < 20);
        }
        grown.level = level;
        grown.skill_points += level == 1 ? 0 : level <= kGiven + 1 ? 2 : 1;
        for (int next = d2d::autopilot::next_skill_index(grown, false); next >= 0; next = d2d::autopilot::next_skill_index(grown, false)) {
            ++grown.skills[std::size_t(next)];
            --grown.skill_points;
        }
    }
    for (const char* name : { "Frenzy", "Double Swing", "Mace Mastery", "Battle Orders" }) assert(learned(name) == 20);
    for (const char* name : { "Berserk", "Battle Command" }) assert(learned(name) >= 1);
    std::puts("OK: a Barbarian's two weapons");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_barbarian_weapons: %s\n", error.what());
    return 1;
}
