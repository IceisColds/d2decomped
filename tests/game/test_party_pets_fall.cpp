// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// A dead player's summons die once his death has played (FUN_0057fca0 -> FUN_00575bc0 -> FUN_00574570 ->
// FUN_00574450), Oak Sage's life with its spirit, and his mercenary, to be paid for; another's stand.

#include <ai.hpp>
#include <character.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <fight.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <skills.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int kSeed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, kSeed);
    assert(data);
    if (!data->patched) return D2D_TEST_SKIPPED;                // the rows are 1.14d's
    d2d::rules::Rng rng(kSeed);
    const auto skill_id = [&](const std::string& name) { return data->skills.by_name.at(name); };
    using Points = std::map<std::string, int>;
    const auto make = [&](int cls, const char* name, const Points& points) {
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.header.merc_seed = 77;
        character.header.merc_type = 0;                          // Act 1's rogue
        character.stats = fresh.stats;
        character.stats.values[d2d::d2s::kLevel] = 40;
        character.stats.values[d2d::d2s::kMaxLife] = character.stats.values[d2d::d2s::kLife] = 400 << 8;
        character.stats.values[d2d::d2s::kMaxMana] = character.stats.values[d2d::d2s::kMana] = 900 << 8;
        const auto& ids = data->skills.class_ids[std::size_t(cls)];
        for (const auto& [skill, many] : points) character.stats.skills[std::size_t(std::ranges::find(ids, skill_id(skill)) - ids.begin())] = std::uint8_t(many);
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, kSeed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kSorceress, "Lyra", {}));
    world.join(make(d2d::d2s::kDruid, "Rowan", { { "Oak Sage", 5 }, { "Summon Grizzly", 5 }, { "Summon Fenris", 1 }, { "Summon Spirit Wolf", 1 }, { "Raven", 3 } })).offline_follower = true;
    world.join(make(d2d::d2s::kNecromancer, "Nox", { { "Clay Golem", 5 } })).offline_follower = true;
    auto& sorceress = *world.players[0];
    auto& druid = *world.players[1];
    auto& necromancer = *world.players[2];
    world.act_as(world.lead());
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    open.warps.clear();
    world.level = &open;
    world.fight.enter(&open);
    auto& fight = world.fight;
    fight.monsters.clear();
    const auto place = [](World::Player& who, float x, float y) {
        who.player.x = who.target_x = who.player.goal_x = x;
        who.player.y = who.target_y = who.player.goal_y = y;
        who.player.walking = false;
        who.player.path.clear();
    };
    place(sorceress, 40.5f, 40.5f); place(druid, 41.5f, 40.5f); place(necromancer, 41.5f, 41.5f);
    world.act_as(druid);
    world.spawn_merc();
    world.act_as(world.lead());
    assert(druid.merc);
    std::uint32_t now = 3000 * kTickMs;
    const auto run = [&](int frames, const std::vector<Order>& orders = {}) {
        for (int frame = 0; frame < frames; ++frame) {
            now += kTickMs;
            fight.monsters.clear();
            world.tick(frame == 0 ? orders : std::vector<Order>{}, now, now - kTickMs);
        }
    };
    const auto cast = [&](World::Player& caster, const char* name, float x, float y, int unit = -1, int frames = 40) {
        caster.character.stats.values[d2d::d2s::kMana] = caster.character.stats.values[d2d::d2s::kMaxMana];
        run(frames, { { caster.id, cmd::UseSkill{ skill_id(name), x, y, unit, false } } });
    };
    const auto pet_of = [&](World::Player& owner, const char* name) -> Fight::Pet* {
        const auto found = std::ranges::find_if(owner.pets, [&](const Fight::Pet& pet) { return pet.skill == skill_id(name) && pet.monster.alive(); });
        return found == owner.pets.end() ? nullptr : &*found;
    };
    const auto max_life = [](const World::Player& who) { return who.character.stats.values[d2d::d2s::kMaxLife]; };

    const auto bare = max_life(sorceress);
    cast(necromancer, "Clay Golem", 42.5f, 42.5f);
    cast(druid, "Summon Grizzly", 42.5f, 39.5f);
    cast(druid, "Raven", 42.5f, 39.5f);
    cast(druid, "Oak Sage", 40.5f, 39.5f, -1, 30);
    assert(pet_of(druid, "Oak Sage") && pet_of(druid, "Summon Grizzly") && pet_of(druid, "Raven") && max_life(sorceress) > bare);
    druid.character.stats.values[d2d::d2s::kLife] = 1;
    druid.self_hurt = 100 << 8;
    run(10);
    assert(druid.pmode == kModeDT || druid.pmode == kModeDD);
    run(150);                                                      // the death played out, and theirs
    assert(!pet_of(druid, "Oak Sage") && !pet_of(druid, "Summon Grizzly") && !pet_of(druid, "Raven"));
    assert(!(druid.merc && druid.merc->alive()));
    assert(pet_of(necromancer, "Clay Golem"));
    assert(max_life(sorceress) == bare);
    std::puts("OK: a dead player's summons and mercenary fall");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_pets_fall: %s\n", error.what());
    return 1;
}
