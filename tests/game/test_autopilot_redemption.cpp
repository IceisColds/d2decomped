// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A Paladin alone rests on Redemption (d2d's own: game.exe has no autopilot): low on mana among the dead he stands with
// it on till he's whole or they're used up. Not with a monster about, nor in a party.

#include <ai.hpp>
#include <autopilot.hpp>
#include <d2s.hpp>
#include <fighter.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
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
    // Seconds he stands with the aura on, a tenth of his mana left, among `dead` corpses.
    const auto rests = [&](int dead) {
        world.portal[0] = world.portal[1] = {};
        const auto [spot_x, spot_y] = moor->nearest_free(float(moor->ds1.width()) / 2, float(moor->ds1.height()) / 2);
        world.arrive(moor, spot_x, spot_y, "the test");
        world.fight.monsters.clear();
        galen.aura = 0;
        values[d2d::d2s::kLife] = galen.character.stats.get(d2d::d2s::kMaxLife);
        values[d2d::d2s::kMana] = galen.character.stats.get(d2d::d2s::kMaxMana) / 10;
        for (int number = 0; number < dead; ++number) {
            auto corpse = make_monster(*data, data->monsters.row("zombie1"), spot_x + 0.2f * float(number % 5), spot_y + 0.2f * float(number / 5), rng, 0);
            corpse.hit_points = 0;
            corpse.mode = "DD";
            world.fight.add_monster(std::move(corpse), moor);
        }
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        int still = 0;
        for (int tick = 0; tick < 25 * 60; ++tick, now += kTickMs) {
            auto decision = brain.tick_party(world);
            std::vector<Order> orders;
            for (auto& command : decision.commands) orders.push_back({ galen.id, std::move(command) });
            world.tick(orders, now + kTickMs, now);
            if (galen.aura == redemption && !galen.player.walking) ++still;
            else if (still > 0) break;
        }
        std::printf("%d dead: %.1f seconds, mana %d of %d\n", dead, double(still) / 25., int(galen.character.stats.get(d2d::d2s::kMana) >> 8),
                    int(galen.character.stats.get(d2d::d2s::kMaxMana) >> 8));
        std::fflush(stdout);
        return still;
    };
    assert(rests(6) > 25);
    assert(galen.character.stats.get(d2d::d2s::kMana) * 10 >= galen.character.stats.get(d2d::d2s::kMaxMana) * 9);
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
    world.join(make(d2d::d2s::kNecromancer, "Nox")).offline_follower = true;
    world.act_as(world.lead());
    assert(!ready(1, false));
    std::puts("OK: the dead are the others' in a party");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_redemption: %s\n", error.what());
    return 1;
}
