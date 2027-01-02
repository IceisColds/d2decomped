// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The autopilot's Assassin fights with traps (d2d's own): five at a time that reach her target, another as one is spent
// or left behind, whichever does most to it, Death Sentries only for corpses: one for a pack, two for a big one.
// Wake of Fire as she levels, Lightning Sentry with Death Sentry after. Needs the game data.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <fighter.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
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
#include <string_view>
#include <utility>
#include <variant>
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
    set_map_seed(*data, seed, 0);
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
    const auto skill = [&](std::string_view name) { return data->skills.by_name.at(std::string(name)); };
    const auto& ids = data->skills.class_ids[std::size_t(d2d::d2s::kAssassin)];
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kSorceress, "Leader"));
    world.join(make(d2d::d2s::kAssassin, "Trapper")).offline_follower = true;
    world.join(make(d2d::d2s::kPaladin, "Last")).offline_follower = true;
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    std::uint32_t now = 3000 * kTickMs;
    world.act_as(world.lead());
    world.tick({}, now, now - kTickMs);
    auto& hero = *world.players[1];
    auto& stats = hero.character.stats;
    const auto learn = [&](std::string_view name, int points) { stats.skills[std::size_t(std::ranges::find(ids, skill(name)) - ids.begin())] = std::uint8_t(points); };
    stats.values[d2d::d2s::kMana] = stats.values[d2d::d2s::kMaxMana] = 500 << 8;
    hero.player.x = hero.target_x = 40.f;
    hero.player.y = hero.target_y = 40.f;
    hero.player.walking = false;
    world.act_as(hero);
    // `count` of them `away` cells off, and `dead` more lying beside them.
    const auto stand = [&](const char* type, int count, int dead = 0, float away = 5.5f) {
        world.fight.monsters.clear();
        for (int number = 0; number < count + dead; ++number) {
            auto& foe = world.fight.monsters.emplace_back(make_monster(*data, data->monsters.by_id.at(type), 40.f + away, 40.f + 0.3f * float(number % count), rng, 2));
            foe.id = 1000 + number;
            foe.hit_points = foe.stats.hit_points = 10000;
            if (number >= count) { foe.hit_points = 0; foe.mode = "DD"; }
        }
    };
    const auto lay = [&](std::string_view name, float spot_x) {
        const auto& row = *data->skills.get(skill(name));
        world.fight.summon_one(row, data->monsters.row(row.summon), 1, world.fight.calc_env(), spot_x, 40.f, now);
    };
    d2d::autopilot::Walker walker;
    const auto fights = [&](d2d::autopilot::Fighter& fighter) {
        std::vector<Command> commands;
        fighter.tick();
        const bool engaged = fighter.fight(world, walker, commands, 10.f);
        assert(engaged);
        for (const auto& command : commands)
            if (const auto* use = std::get_if<cmd::UseSkill>(&command)) return use->skill;
        return -1;
    };
    const auto first = [&] { d2d::autopilot::Fighter fighter; return fights(fighter); };

    // Seven cells off she lays them, twelve times over while none stands: what counts is what stands, not what was cast.
    learn("Fire Trauma", 5);
    learn("Wake of Fire Sentry", 5);
    stand("zombie1", 1, 0, 7.f);
    d2d::autopilot::Fighter fighter;
    for (int cast = 0; cast < 12; ++cast) { const int used = fights(fighter); assert(used == skill("Wake of Fire Sentry")); }
    stand("zombie1", 1);
    // Five by it, and she throws Fire Blast; five that it has left behind are none.
    for (int trap = 0; trap < 5; ++trap) lay("Wake of Fire Sentry", 45.5f);
    assert(first() == skill("Fire Trauma"));
    hero.pets.pop_back();
    assert(first() == skill("Wake of Fire Sentry"));
    hero.pets.clear();
    for (int trap = 0; trap < 5; ++trap) lay("Wake of Fire Sentry", 55.f);
    assert(first() == skill("Wake of Fire Sentry"));
    hero.pets.clear();

    // A point of lightning for what fire can't hurt, and no more: five traps up, Fire Blast still does the rest.
    learn("Fire Trauma", 11);
    learn("Shock Field", 1);
    learn("Charged Bolt Sentry", 1);
    auto& tough = data->monsters.types[std::size_t(data->monsters.by_id.at("zombie1"))].diff[2].res;
    tough[2] = 115;
    stand("zombie1", 1);
    assert(first() == skill("Charged Bolt Sentry"));
    tough[2] = 0;
    stand("zombie1", 1);
    assert(first() == skill("Wake of Fire Sentry"));
    for (int trap = 0; trap < 5; ++trap) lay("Wake of Fire Sentry", 45.5f);
    assert(first() == skill("Fire Trauma"));
    hero.pets.clear();
    learn("Fire Trauma", 5);

    // The trap that does most: fire to what lightning can't hurt, Lightning Sentry at twenty to the rest.
    learn("Lightning Sentry", 20);
    assert(first() == skill("Lightning Sentry"));
    const auto resist = [&](int fire, int lightning) {
        auto& per = data->monsters.types[std::size_t(data->monsters.by_id.at("zombie1"))].diff[2].res;
        per[2] = fire;
        per[3] = lightning;
    };
    resist(0, 100);
    stand("zombie1", 1);
    assert(first() == skill("Wake of Fire Sentry"));

    // Lightning Sentries till the first of them falls, however many: a Death Sentry has five shots to their ten. Then
    // one for a pack of three, corpse and all, two for six, none for one alone.
    resist(0, 0);
    learn("Death Sentry", 10);
    stand("zombie1", 1);
    assert(first() == skill("Lightning Sentry"));
    stand("zombie1", 6);
    assert(first() == skill("Lightning Sentry"));
    stand("zombie1", 1, 1);
    assert(first() == skill("Lightning Sentry"));
    stand("zombie1", 2, 1);
    assert(first() == skill("Death Sentry"));
    lay("Death Sentry", 45.5f);
    assert(first() == skill("Lightning Sentry"));
    stand("zombie1", 5, 1);
    assert(first() == skill("Death Sentry"));
    lay("Death Sentry", 45.5f);
    assert(first() == skill("Lightning Sentry"));
    hero.pets.clear();
    // What neither element hurts but the blast does: only with a corpse there.
    resist(50, 100);
    learn("Wake of Fire Sentry", 0);
    stand("zombie1", 3);
    assert(first() == skill("Fire Trauma"));
    stand("zombie1", 3, 2);
    assert(first() == skill("Death Sentry"));

    // Burst of Speed while her resistances do, Fade when one is short without it, by her own gear and difficulty.
    {
        const auto kept_up = [&] {
            d2d::autopilot::Fighter fighter;
            std::vector<Command> commands;
            world.act_as(hero);
            fighter.buff(world, commands, false);
            world.act_as(world.lead());
            const auto* use = commands.empty() ? nullptr : std::get_if<cmd::UseSkill>(&commands.front());
            return use ? use->skill : -1;
        };
        const auto resists = [&](int each) {
            for (auto& item : hero.character.items)
                if (item.location == d2d::d2s::item_location::kEquipped) {
                    item.props.clear();
                    for (const int stat : { d2d::d2s::kFireResist, d2d::d2s::kColdResist, d2d::d2s::kLightningResist })
                        if (each > 0) item.props.push_back({ .stat = stat, .param = 0, .value = each });
                    each = 0;
                }
        };
        learn("Quickness", 1);
        resists(0);
        assert(kept_up() == skill("Quickness"));          // no Fade yet
        learn("Fade", 1);
        assert(kept_up() == skill("Fade"));
        resists(60);
        assert(kept_up() == skill("Quickness"));
        const auto difficulty = hero.character.header.difficulty;
        hero.character.header.difficulty = { 0, 0x80, 0 };   // Nightmare takes 40 of them
        assert(kept_up() == skill("Fade"));
        // With her Fade on, which gives her enough, she keeps it: it's what she has without it that counts.
        hero.self_states.push_back({ skill("Fade"), 1, now + 1000000 });
        assert(kept_up() == -1);
        resists(95);
        assert(kept_up() == skill("Quickness"));
        hero.self_states.clear();
        hero.character.header.difficulty = difficulty;
        // Her gear: attack speed is worth more to her than faster cast, as traps go down by it.
        auto gloves = std::ranges::find(hero.character.items, d2d::d2s::item_location::kEquipped, &d2d::d2s::Item::location);
        assert(gloves != hero.character.items.end());
        const auto worth = [&](int stat) {
            auto piece = *gloves;
            piece.props = { { .stat = stat, .param = 0, .value = 20 } };
            return d2d::autopilot::gear_score(world, hero, piece);
        };
        resists(0);
        assert(worth(d2d::d2s::kFasterAttackRate) > worth(d2d::d2s::kFasterCastRate));
        learn("Fade", 0);
        learn("Quickness", 0);
    }

    // The plans: Wake of Fire from level 12, a point as soon as she may, with two for lightning by 19; from 24 the lightning, and a reset for one who
    // leveled the old way.
    using namespace d2d::autopilot;
    Snapshot snap;
    snap.game_data = &*data;
    snap.character_class = d2d::d2s::kAssassin;
    const auto points = [&](std::string_view name) { return int(snap.skills[std::size_t(class_skill_index(snap, name))]); };
    const auto spend = [&](bool endgame) {
        for (int next = next_skill_index(snap, endgame); next >= 0; next = next_skill_index(snap, endgame)) { ++snap.skills[std::size_t(next)]; --snap.skill_points; }
    };
    for (snap.level = 2; snap.level <= 14; ++snap.level) { ++snap.skill_points; spend(false); }
    snap.level = 14;
    assert(points("Wake of Fire Sentry") == 3 && points("Fire Trauma") == 8 && points("Quickness") == 1);   // Burst of Speed from 10, and Claw Mastery for it
    // Before the Flayer Dungeon she has a trap for Witch Doctor Endugu, who's immune to fire: she went at him by hand.
    for (snap.level = 15; snap.level <= 19; ++snap.level) { ++snap.skill_points; spend(false); }
    assert(points("Charged Bolt Sentry") == 1 && points("Shock Field") == 1 && points("Wake of Fire Sentry") == 6);
    snap.skills = {};
    snap.level = 45;
    snap.skill_points = 50;
    spend(true);
    assert(points("Lightning Sentry") == 20 && points("Death Sentry") == 16 && points("Quickness") == 1 && points("Fade") == 1);
    assert(!gains_by_reset(snap));
    snap.skills = {};
    for (const auto& [name, count] : { std::pair{ "Fire Trauma", 5 }, std::pair{ "Shock Field", 4 }, std::pair{ "Charged Bolt Sentry", 10 }, std::pair{ "Lightning Sentry", 20 },
                                       std::pair{ "Death Sentry", 1 }, std::pair{ "Fade", 5 }, std::pair{ "Claw Mastery", 1 }, std::pair{ "Quickness", 1 } })
        snap.skills[std::size_t(class_skill_index(snap, name))] = std::uint8_t(count);
    const bool sooner = gains_by_reset(snap);
    assert(sooner);
    std::puts("test_party_traps: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
