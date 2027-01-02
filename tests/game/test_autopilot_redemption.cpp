// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A Paladin alone rests on Redemption (d2d's own: game.exe has no autopilot): low on mana among the dead he stands with
// it on till he's whole or they're used up. Not with a monster about, nor in a party.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <fighter.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <route.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    namespace ids = d2d::rules::level_ids;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    const auto make = [&](int character_class, const char* name) {
        auto fresh = new_character(*data, character_class, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = character_class;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        character.stats.values[d2d::d2s::kLevel] = 30;
        character.stats.values[d2d::d2s::kGold] = 20000;
        character.stats.values[d2d::d2s::kMaxMana] = 150 << 8;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    auto paladin = make(d2d::d2s::kPaladin, "Galen");
    const auto& own = data->skills.class_ids[d2d::d2s::kPaladin];
    const auto learn = [&](const char* name, int points) {
        const int skill = data->skills.by_name.at(name);
        paladin.stats.skills[std::size_t(std::ranges::find(own, skill) - own.begin())] = std::uint8_t(points);
        return skill;
    };
    learn("Blessed Hammer", 10);
    learn("Vigor", 1);
    const int redemption = learn("Redemption", 3);
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(paladin));
    auto& galen = world.lead();
    const Level* moor = data->level(ids::kBloodMoor);
    assert(moor);
    std::uint32_t now = 1000;
    auto& values = galen.character.stats.values;
    // Seconds he stands with the aura on, a tenth of his mana left, among `dead` corpses `off` cells away, a zombie `foe_off`.
    const auto rests = [&](int dead, float off = 0.f, float foe_off = 0.f) {
        world.portal[0] = world.portal[1] = {};
        const auto [spot_x, spot_y] = moor->nearest_free(float(moor->ds1.width()) / 2, float(moor->ds1.height()) / 2);
        world.arrive(moor, spot_x, spot_y, "the test");
        world.fight.monsters.clear();
        galen.aura = 0;
        values[d2d::d2s::kLife] = galen.character.stats.get(d2d::d2s::kMaxLife);
        values[d2d::d2s::kMana] = galen.character.stats.get(d2d::d2s::kMaxMana) / 10;
        // Some way with nothing between, the one `off` cells along first.
        float dead_x = spot_x + off, dead_y = spot_y;
        for (int turn = 1; turn < 16 && !d2d::autopilot::clear_line(*moor, spot_x, spot_y, dead_x, dead_y, d2d::autopilot::kWalkMask); ++turn) {
            dead_x = spot_x + off * float(std::cos(turn * 0.4));
            dead_y = spot_y + off * float(std::sin(turn * 0.4));
        }
        for (int number = 0; number < dead; ++number) {
            auto corpse = make_monster(*data, data->monsters.row("zombie1"), dead_x + 0.2f * float(number % 5), dead_y + 0.2f * float(number / 5), rng, 0);
            corpse.hit_points = 0;
            corpse.mode = "DD";
            world.fight.add_monster(std::move(corpse), moor);
        }
        if (foe_off > 0.f) world.fight.add_monster(make_monster(*data, data->monsters.row("zombie1"), spot_x - foe_off, spot_y, rng, 0), moor);
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        int still = 0;
        for (int tick = 0; tick < 25 * 60; ++tick, now += kTickMs) {
            auto decision = brain.tick_party(world);
            std::vector<Order> orders;
            for (auto& command : decision.commands) orders.push_back({ galen.id, std::move(command) });
            world.tick(orders, now + kTickMs, now);
            if (galen.aura == redemption && !galen.player.walking) ++still;
            else if (still > 0 && (galen.aura != redemption || galen.character.stats.get(d2d::d2s::kMana) * 10 >= galen.character.stats.get(d2d::d2s::kMaxMana) * 9)) break;
        }
        std::printf("%d dead %.0f cells off, a foe %.0f: %.1f seconds, mana %d of %d\n", dead, double(off), double(foe_off), double(still) / 25., int(galen.character.stats.get(d2d::d2s::kMana) >> 8),
                    int(galen.character.stats.get(d2d::d2s::kMaxMana) >> 8));
        std::fflush(stdout);
        return still;
    };
    assert(rests(6) > 25);
    assert(galen.character.stats.get(d2d::d2s::kMana) * 10 >= galen.character.stats.get(d2d::d2s::kMaxMana) * 9);
    const bool found = rests(6, 7.f) > 0;
    assert(found && galen.character.stats.get(d2d::d2s::kMana) * 10 >= galen.character.stats.get(d2d::d2s::kMaxMana) * 9);
    std::puts("OK: he walks over to them");
    assert(rests(6, 0.f, 9.5f) > 25);
    std::puts("OK: he rests before he goes for the next");
    const auto [spot_x, spot_y] = moor->nearest_free(float(moor->ds1.width()) / 2, float(moor->ds1.height()) / 2);
    world.arrive(moor, spot_x, spot_y, "the test");                // home for potions since
    d2d::autopilot::Fighter fighter;
    const auto ready = [&](int dead, bool foe) {
        values[d2d::d2s::kMana] = 0;
        world.fight.monsters.clear();
        for (int number = 0; number < dead + int(foe); ++number) {
            auto body = make_monster(*data, data->monsters.row("zombie1"), float(galen.player.x) + 1.f, float(galen.player.y), rng, 0);
            if (number < dead) { body.hit_points = 0; body.mode = "DD"; }
            world.fight.add_monster(std::move(body), world.level);
        }
        world.act_as(world.lead());
        const bool rested = fighter.redeems(world);
        std::printf("level %d, %d dead, a foe %d: %d\n", world.level->id, dead, int(foe), int(rested));
        std::fflush(stdout);
        return rested;
    };
    const bool alone = ready(1, false), watched = ready(1, true), bare = ready(0, false);
    assert(alone && !watched && !bare);
    std::puts("OK: he rests on Redemption among the dead, no foe about");
    // One he sees six cells off he goes to, one twelve off he leaves.
    const auto goes = [&](float off) {
        const float from_x = float(galen.player.x), from_y = float(galen.player.y);
        float dead_x = from_x + off, dead_y = from_y;
        bool open = false;
        for (int turn = 0; turn < 16 && !open; ++turn) {
            dead_x = from_x + off * float(std::cos(turn * 0.4));
            dead_y = from_y + off * float(std::sin(turn * 0.4));
            open = d2d::autopilot::clear_line(*moor, from_x, from_y, dead_x, dead_y, d2d::autopilot::kWalkMask);
        }
        assert(open);
        world.fight.monsters.clear();
        auto body = make_monster(*data, data->monsters.row("zombie1"), dead_x, dead_y, rng, 0);
        body.hit_points = 0;
        body.mode = "DD";
        world.fight.add_monster(std::move(body), moor);
        world.act_as(world.lead());
        values[d2d::d2s::kMana] = 0;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        const bool wants = fighter.redeems(world);
        fighter.to_the_dead(world, walker, commands);
        std::printf("one %.0f cells off: %d, %d orders\n", double(off), int(wants), int(commands.size()));
        std::fflush(stdout);
        return wants && !commands.empty();
    };
    assert(goes(6.f));
    assert(!goes(12.f));
    std::puts("OK: he goes over to one he sees");
    world.join(make(d2d::d2s::kNecromancer, "Nox")).offline_follower = true;
    world.act_as(world.lead());
    assert(!ready(1, false));
    std::puts("OK: the dead are the others' in a party");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_redemption: %s\n", error.what());
    return 1;
}
