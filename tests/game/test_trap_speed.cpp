// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// An Assassin's traps, Shock Web, Fire Blast and Blade Sentinel play S2 at her attack's speed (FUN_00623f50 with
// Skills.txt's UseAttackRate; tools/emu/player_attack_rate.py): Burst of Speed makes them quicker and faster cast rate
// does nothing, where Fade, a cast, is the other way round. Needs the game data.

#include <character_store.hpp>
#include <combat.hpp>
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
    constexpr std::string_view kLaid[] = { "Fire Trauma", "Shock Field", "Blade Sentinel", "Charged Bolt Sentry", "Wake of Fire Sentry", "Lightning Sentry", "Inferno Sentry", "Death Sentry" };
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, kAssassin, "Vex", false, true, rng);
    Character character;
    character.name = "Vex";
    character.character_class = kAssassin;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    character.stats.values[kMaxLife] = character.stats.values[kLife] = 900 << 8;
    character.stats.values[kMaxMana] = character.stats.values[kMana] = 900 << 8;
    const auto learn = [&](std::string_view name) { character.stats.skills[std::size_t(std::ranges::find(ids, skill(name)) - ids.begin())] = 10; };
    for (const auto name : kLaid) learn(name);
    learn("Fade");
    learn("Quickness");
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = true;
    character.expansion = true;
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    world.level = &open;
    world.fight.enter(&open);
    auto& vex = world.lead();
    std::uint32_t now = 3000 * kTickMs;
    const auto tick = [&](std::vector<Order> orders = {}) {
        world.fight.monsters.clear();
        std::ranges::fill(open.walk, std::uint16_t(0));
        now += kTickMs;
        world.tick(orders, now, now - kTickMs);
    };
    struct Laying { int mode, ticks; };
    // The mode a skill plays in and the ticks it holds her.
    const auto lay = [&](std::string_view name) {
        vex.character.stats.values[kMana] = 900 << 8;
        vex.skill_delay = 0;
        vex.pets.clear();
        for (int wait = 0; wait < 60; ++wait) tick();
        vex.player.x = vex.player.y = 40.5f;
        tick({ { vex.id, cmd::UseSkill{ skill(name), 42.5f, 40.5f, -1, true } } });
        const Laying out{ vex.pmode, int((vex.pmode_until - vex.player.mode_ms) / kTickMs) };
        for (int wait = 0; wait < 60 && vex.pmode >= 0; ++wait) tick();
        assert(vex.pmode < 0);
        return out;
    };
    const auto wear = [&](int stat, int value) {
        for (auto& item : vex.character.items)
            if (item.location == item_location::kEquipped) {
                std::erase_if(item.props, [](const ItemProp& prop) { return prop.stat == kFasterCastRate || prop.stat == kFasterAttackRate; });
                if (std::exchange(value, 0) > 0) item.props.push_back({ .stat = stat, .param = 0, .value = 60 });
            }
    };
    const Laying plain_fade = lay("Fade");
    assert(plain_fade.mode == kModeSC);
    for (const auto name : kLaid) {
        vex.self_states.clear();
        wear(kFasterCastRate, 0);
        const Laying plain = lay(name);
        wear(kFasterCastRate, 60);
        const Laying cast_rate = lay(name);
        wear(kFasterAttackRate, 60);
        const Laying attack_rate = lay(name);
        wear(kFasterCastRate, 0);
        assert(lay("Quickness").mode == kModeSC);
        const Laying burst = lay(name);
        std::printf("%s: %d ticks, %d with 60 faster cast, %d with 60 attack speed, %d in Burst of Speed\n", std::string(name).c_str(), plain.ticks, cast_rate.ticks, attack_rate.ticks, burst.ticks);
        std::fflush(stdout);
        assert(plain.mode == kModeS2 && cast_rate.ticks == plain.ticks && attack_rate.ticks < plain.ticks && burst.ticks < plain.ticks);
        // The same length as the plain attack's formula gives for the record.
        const auto& anim = world.fight.player_anim(kModeS2);
        const auto& combat = vex.player_combat;
        assert(burst.ticks == d2d::rules::attack_ticks(int(anim.frames), int(anim.speed), combat.ias, combat.wsm, combat.sias));
    }
    // One point in Burst of Speed, as the autopilot's Assassin has.
    vex.character.stats.skills[std::size_t(std::ranges::find(ids, skill("Quickness")) - ids.begin())] = 1;
    vex.self_states.clear();
    const int plain = lay("Lightning Sentry").ticks;
    static_cast<void>(lay("Quickness"));
    const int one_point = lay("Lightning Sentry").ticks;
    std::printf("Lightning Sentry: %d ticks, %d with one point in Burst of Speed\n", plain, one_point);
    assert(one_point < plain);
    vex.self_states.clear();
    wear(kFasterCastRate, 60);
    assert(lay("Fade").ticks < plain_fade.ticks);
    std::printf("test_trap_speed: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_trap_speed: %s\n", error.what());
    return 1;
}
