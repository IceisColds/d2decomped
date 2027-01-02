// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// Mind Blast (FUN_005d76e0) stuns what it doesn't turn for its row's ELen though its element rolls 0: FUN_0056e0c0
// calls FUN_0056c8e0 untested, whose stun case adds roll + length to the record's +0x44 (0x56c9c5). A champion shrugs
// nine in ten off and a boss all (FUN_0057aae0); neither turns. Needs the game data.

#include <ai.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;
using namespace d2d::d2s;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    set_map_seed(*data, seed, 0);
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    const auto skill = [&](std::string_view name) { return data->skills.by_name.at(std::string(name)); };
    const auto& ids = data->skills.class_ids[std::size_t(kAssassin)];
    // Every Assassin skill the test casts, at ten points.
    const auto make = [&](int cls, const char* name) {
        d2d::rules::Rng rng(seed);
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        character.stats.values[kMaxLife] = character.stats.values[kLife] = 900 << 8;
        character.stats.values[kMaxMana] = character.stats.values[kMana] = 900 << 8;
        if (cls == kAssassin)
            for (const auto name_of : { std::string_view("Mind Blast") })
                character.stats.skills[std::size_t(std::ranges::find(ids, skill(name_of)) - ids.begin())] = 10;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    World world(&*data, -1, -1);
    world.enter(make(kSorceress, "Leader"));
    world.join(make(kAssassin, "Vex")).offline_follower = true;
    world.join(make(kAmazon, "Last")).offline_follower = true;       // the World's actor in the fight's frame
    world.act_as(world.lead());
    world.level = &open;
    world.fight.enter(&open);
    auto& vex = *world.players[1];
    for (const auto& member : world.players) {
        member->player.x = member->target_x = member->player.goal_x = 40.5f;
        member->player.y = member->target_y = member->player.goal_y = member.get() == &vex ? 40.5f : 47.5f;
    }
    d2d::rules::Rng rng(seed);
    std::uint32_t now = 3000 * kTickMs;
    struct Count { int stunned = 0, frames = 0, turned = 0; };
    const auto blast = [&](std::string_view kind, d2d::rules::Boss boss) {
        Count count;
        for (int cast = 0; cast < 40; ++cast) {
            world.fight.monsters.clear();
            auto foe = make_monster(*data, data->monsters.by_id.at(std::string(kind)), 43.5f, 40.5f, rng, 0);
            foe.id = 900000;
            foe.boss = boss;
            foe.hit_points = foe.stats.hit_points = 100000;
            world.fight.monsters.push_back(std::move(foe));
            vex.character.stats.values[kMana] = 900 << 8;
            std::vector<Order> orders{ { vex.id, cmd::UseSkill{ skill("Mind Blast"), 43.5f, 40.5f, -1, true } } };
            bool stunned = false, turned = false;
            for (int tick = 0; tick < 150; ++tick) {
                now += kTickMs;
                world.tick(orders, now, now - kTickMs);
                orders.clear();
                const auto struck = std::ranges::find(world.fight.monsters, 900000, &Monster::id);
                assert(struck != world.fight.monsters.end());
                if (now < struck->stunned_until) { stunned = true; ++count.frames; }
                turned = turned || struck->align == 2;
            }
            assert(!(stunned && turned));
            count.stunned += stunned;
            count.turned += turned;
        }
        std::printf("%s: stunned %d of 40, %d frames each, turned %d\n", std::string(kind).c_str(), count.stunned, count.stunned ? count.frames / count.stunned : 0, count.turned);
        return count;
    };
    using d2d::rules::Boss;
    const auto plain = blast("zombie1", Boss::none);
    assert(plain.stunned > 0 && plain.turned > 0 && plain.stunned + plain.turned == 40);
    const auto& row = *data->skills.get(skill("Mind Blast"));
    const int length = d2d::rules::elem_length(data->skills, row, {}, 10);
    assert(length == 95 && std::abs(plain.frames / plain.stunned - length) <= 1);
    const auto champion = blast("zombie1", Boss::champion);
    assert(champion.stunned < 15 && champion.turned == 0);
    const auto boss = blast("andariel", Boss::none);
    assert(boss.stunned == 0 && boss.turned == 0);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_mind_blast_stun: %s\n", error.what());
    return 1;
}
