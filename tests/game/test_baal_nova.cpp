// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Baal's nova can hit a party caster with many missiles in one frame. Make
// room before the first cast, then stand and fire from inside party range.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <quests_act5.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

namespace {

void place(World::Player& player, float spot_x, float spot_y) {
    player.player.x = spot_x;
    player.player.y = spot_y;
    player.player.walking = false;
    player.player.path.clear();
    player.target_x = player.player.goal_x = spot_x;
    player.target_y = player.player.goal_y = spot_y;
}

}  // namespace

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    const auto make = [&](int cls, const char* name) {
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(1, "Caster"));
    world.join(make(3, "Guard")).offline_follower = true;
    auto& leader = world.lead();
    auto& guard = *world.players.back();
    world.act_as(leader);

    const auto bolt = data->skills.by_name.find("Fire Bolt");
    assert(bolt != data->skills.by_name.end());
    const auto& sorceress = data->skills.class_ids[1];
    const auto slot = std::ranges::find(sorceress, bolt->second);
    assert(slot != sorceress.end());
    leader.character.stats.skills[std::size_t(slot - sorceress.begin())] = 1;
    leader.character.stats.values[d2d::d2s::kMaxMana] = 231 << 8;
    leader.character.stats.values[d2d::d2s::kMana] = 231 << 8;

    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    std::uint32_t now = 3000 * kTickMs;
    world.tick({}, now, now - kTickMs);
    world.act_as(leader);
    place(leader, 40.f, 40.f);
    open.id = d2d::rules::EveQuest::kChamber;
    place(guard, 43.f, 40.f);
    place(leader, 40.f, 40.f);
    world.fight.monsters.clear();
    world.fight.monsters.reserve(2);
    auto& foe = world.fight.monsters.emplace_back();
    foe.id = 1000;
    foe.hit_points = foe.stats.hit_points = 10000;
    foe.mode = "NU";
    foe.unit.y = 40.f;
    const auto decide = [&](int type, float offset) {
        foe.type = type;
        foe.unit.x = 40.f + offset;
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        fighter.tick();
        const bool engaged = fighter.fight(world, walker, commands, 10.f);
        assert(engaged && !commands.empty());
        return std::move(commands.front());
    };
    const auto clone = data->monsters.by_id.find("baalclone");
    assert(clone != data->monsters.by_id.end());
    for (const int type : { d2d::rules::EveQuest::kBaal, int(clone->second) }) {
        const auto distant = decide(type, 5.f);
        assert(std::holds_alternative<cmd::UseSkill>(distant));
        const auto close = decide(type, 3.f);
        const auto* move = std::get_if<cmd::Move>(&close);
        assert(move && move->x < 40.f && move->x >= 37.f);
    }
    // The closer double is also in range but killing it cannot finish the quest.
    auto& double_baal = world.fight.monsters.emplace_back();
    double_baal.type = clone->second;
    double_baal.id = 1001;
    double_baal.hit_points = double_baal.stats.hit_points = 10000;
    double_baal.mode = "NU";
    double_baal.unit.x = 44.f;
    double_baal.unit.y = 40.f;
    const auto shot = decide(d2d::rules::EveQuest::kBaal, 5.f);
    const auto* cast = std::get_if<cmd::UseSkill>(&shot);
    assert(cast && cast->unit == foe.id);

    // A Tornado hits nothing from further off: a Druid stays and throws.
    std::erase_if(world.fight.monsters, [&](const auto& monster) { return monster.id != foe.id; });
    world.join(make(d2d::d2s::kDruid, "Druid")).offline_follower = true;
    auto& druid = *world.players.back();
    const int tornado = data->skills.by_name.at("Tornado");
    const auto& own = data->skills.class_ids[std::size_t(d2d::d2s::kDruid)];
    druid.character.stats.skills[std::size_t(std::ranges::find(own, tornado) - own.begin())] = 10;
    druid.character.stats.values[d2d::d2s::kMaxMana] = druid.character.stats.values[d2d::d2s::kMana] = 231 << 8;
    world.act_as(druid);
    place(druid, 40.f, 40.f);
    const auto wind = decide(d2d::rules::EveQuest::kBaal, 2.5f);
    const auto* thrown = std::get_if<cmd::UseSkill>(&wind);
    assert(thrown && thrown->skill == tornado);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_baal_nova: %s\n", error.what());
    return 1;
}
