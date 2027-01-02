// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// A hero who isn't the World's first takes a missile's synergies from its own points. The fight's frame goes from
// hero to hero, and asked the World's actor: a following Necromancer's Bone Spear had its Teeth's from the leader, none.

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
#include <utility>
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
    const int spear = data->skills.by_name.at("Bone Spear"), teeth = data->skills.by_name.at("Teeth");
    const auto& ids = data->skills.class_ids[std::size_t(d2d::d2s::kNecromancer)];
    const auto index_of = [&](int skill) { return std::size_t(std::ranges::find(ids, skill) - ids.begin()); };
    const auto make = [&](int cls, const char* name, int synergy) {
        d2d::rules::Rng rng(seed);
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        character.stats.values[d2d::d2s::kMaxMana] = character.stats.values[d2d::d2s::kMana] = 500 << 8;
        if (cls == d2d::d2s::kNecromancer) {
            character.stats.skills[index_of(spear)] = 10;
            character.stats.skills[index_of(teeth)] = std::uint8_t(synergy);
        }
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    // What ten seconds of Bone Spears do to one that never dies.
    const auto dealt = [&](bool follows, int synergy) {
        World world(&*data, -1, -1);
        if (follows) world.enter(make(d2d::d2s::kSorceress, "Leader", 0));
        auto necromancer = make(d2d::d2s::kNecromancer, "Caster", synergy);
        if (follows) {
            world.join(std::move(necromancer)).offline_follower = true;
            world.join(make(d2d::d2s::kAmazon, "Last", 0)).offline_follower = true;      // the World's actor in the fight's frame
        } else world.enter(std::move(necromancer));
        world.act_as(world.lead());
        world.level = &open;
        world.fight.enter(&open);
        auto& caster = *world.players[follows ? 1 : 0];
        caster.player.x = caster.target_x = caster.player.goal_x = 40.5f;
        caster.player.y = caster.target_y = caster.player.goal_y = 40.5f;
        if (follows) {
            for (const auto& other : world.players) {
                if (other.get() == &caster) continue;
                other->player.x = other->target_x = other->player.goal_x = 40.5f;
                other->player.y = other->target_y = other->player.goal_y = 47.5f;
            }
            world.fight.act_as(caster);
            assert(world.fight.skill_base(teeth) == synergy && world.fight.skill_level(spear) == 10);
            world.act_as(world.lead());
        }
        d2d::rules::Rng rng(seed);
        std::uint32_t now = 3000 * kTickMs;
        long long sum = 0;
        constexpr int life = 100000;
        for (int tick = 0; tick < 250; ++tick, now += kTickMs) {
            auto foe = make_monster(*data, data->monsters.by_id.at("zombie1"), 42.5f, 40.5f, rng, 0);
            foe.id = 900000;
            foe.hit_points = foe.stats.hit_points = life;
            foe.stun_until = now + 100000;
            world.fight.monsters.clear();
            world.fight.monsters.push_back(std::move(foe));
            caster.character.stats.values[d2d::d2s::kMana] = 500 << 8;
            const std::vector<Order> orders{ { caster.id, cmd::UseSkill{ spear, 42.5f, 40.5f, 900000, true } } };
            world.tick(orders, now + kTickMs, now);
            const auto struck = std::ranges::find(world.fight.monsters, 900000, &Monster::id);
            if (struck != world.fight.monsters.end()) sum += life - struck->hit_points;
        }
        return sum;
    };
    const auto plain = dealt(true, 0), follower = dealt(true, 20), leader = dealt(false, 20);
    std::printf("Bone Spears in ten seconds: a follower's %lld, with 20 points in Teeth %lld, a leader's %lld\n", plain, follower, leader);
    assert(plain > 0);
    assert(follower * 10 > plain * 20);                       // 7% a point
    assert(follower * 10 > leader * 9 && follower * 9 < leader * 10);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_synergies: %s\n", error.what());
    return 1;
}
