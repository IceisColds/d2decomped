// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party in Nightmare's last two acts (d2d's own: game.exe has no offline party): it doesn't go
// back for a level after three close calls,
// a long fight that wears a boss down is no standstill,
// a seal's guardian about is gone for by name,
// the waypoint of a level it clears is lit first,
// freed prisoners are gone up to before what's left on the level,
// and there's a way home again once off Arreat Summit.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <errands.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <monsters.hpp>
#include <quests.hpp>
#include <quests_act5.hpp>
#include <route.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iterator>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    namespace areas = d2d::rules::level_ids;
    using d2d::autopilot::Brain;
    using d2d::autopilot::ClientAction;
    using d2d::autopilot::Errand;
    using d2d::rules::TerrorQuest;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660, kNightmare = 1, kLevel = 50;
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
        std::ranges::copy_if(fresh.items, std::back_inserter(character.items), [](const auto& item) { return item.location == d2d::d2s::item_location::kEquipped; });
        character.header.difficulty = { 0, 0x80 | 4, 0 };
        for (int quest = 1; quest <= d2d::rules::HellforgeQuest::kQuest; ++quest)      // Diablo's next
            if (quest != TerrorQuest::kQuest) d2d::rules::quest::set(character.header.quests[kNightmare], quest, 0);
        auto& stats = character.stats.values;
        stats[d2d::d2s::kLevel] = kLevel;
        stats[d2d::d2s::kGold] = 200000;
        stats[d2d::d2s::kMaxLife] = stats[d2d::d2s::kLife] = 900 << 8;
        stats[d2d::d2s::kMaxMana] = stats[d2d::d2s::kMana] = 500 << 8;
        for (int box = 0; box < 4; ++box) {             // no trip home for potions
            auto& potion = character.items.emplace_back();
            potion.code = box % 2 ? "mp5" : "hp5";
            potion.id = 9000 + box;
            potion.location = d2d::d2s::item_location::kBelt;
            potion.column = box;
        }
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, kNightmare);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kSorceress, "Leader"));
    world.join(make(d2d::d2s::kPaladin, "Guard")).offline_follower = true;
    auto& lead = world.lead();
    assert(lead.character.header.active_difficulty() == kNightmare);
    const auto send_to = [&](int id) {
        const Level* level = data->level(id);
        assert(level);
        world.act_as(lead);
        const auto [spot_x, spot_y] = level->nearest_free(float(level->ds1.width()) / 2, float(level->ds1.height()) / 2);
        world.arrive(level, spot_x, spot_y, "the test");
        for (const auto& member : world.players) std::tie(member->player.x, member->player.y) = std::pair{ lead.player.x, lead.player.y };
        world.fight.monsters.clear();
    };
    const auto foe = [&](float off) -> Monster& {
        auto beast = make_monster(*data, 0, lead.player.x + off, lead.player.y, rng, 0, true, 1, world.level->id);
        beast.aware = true;
        world.fight.add_monster(std::move(beast), world.level);
        return world.fight.monsters.back();
    };

    // Out of the game three times over: back on the way in Act 4, a level first in Act 3.
    const auto after_setbacks = [&](int field) {
        Brain brain;
        brain.set_enabled(true);
        for (int times = 0; times < 3; ++times) {
            send_to(field);
            foe(1.f);
            lead.character.stats.values[d2d::d2s::kLife] = lead.character.stats.get(d2d::d2s::kMaxLife) / 10;
            bool left = false;
            for (int tick = 0; tick < 30 && !left; ++tick) left = brain.tick(d2d::autopilot::snapshot_from(world)).action == ClientAction::save_and_restart;
            assert(left);
            brain.new_game();
        }
        lead.character.stats.values[d2d::d2s::kLife] = lead.character.stats.get(d2d::d2s::kMaxLife);
        send_to(field);
        static_cast<void>(brain.tick(d2d::autopilot::snapshot_from(world)));
        return std::string(brain.status().objective);
    };
    const auto last = after_setbacks(areas::kRiverOfFlame);
    std::printf("after three close calls in Act 4: %s\n", last.c_str());
    assert(!last.starts_with("Level up"));
    lead.character.header.difficulty = { 0, 0x80 | 2, 0 };
    const auto earlier = after_setbacks(76 /* the Spider Forest */);
    std::printf("in Act 3: %s\n", earlier.c_str());
    assert(earlier.starts_with("Level up"));
    lead.character.header.difficulty = { 0, 0x80 | 4, 0 };

    // Three minutes on one spot with a boss: a new game, unless it's worn down meanwhile.
    const auto stays = [&](bool hurt) {
        Brain brain;
        brain.set_enabled(true);
        send_to(areas::kRiverOfFlame);
        auto& boss = foe(1.f);
        boss.super = TerrorQuest::kSealBosses.front();
        boss.hit_points = boss.stats.hit_points = 100000;
        for (int tick = 0; tick < 4500; ++tick) {
            if (auto& life = world.fight.monsters.back().hit_points; hurt && tick % 25 == 0) life -= life / 50;
            if (brain.tick(d2d::autopilot::snapshot_from(world)).action == ClientAction::save_and_restart) return tick;
        }
        return -1;
    };
    const int idle = stays(false), wearing = stays(true);
    std::printf("a boss unhurt: a new game at tick %d, one worn down: at %d\n", idle, wearing);
    std::fflush(stdout);
    assert(idle > 0 && wearing < 0);

    // The five seals open: round the rooms for the guardians, straight for one that's about.
    send_to(areas::kChaosSanctuary);
    world.terror.seals.fill(true);
    const auto hunt = d2d::autopilot::diablo_errand(world);
    assert(hunt.kind == Errand::Kind::clear);
    const auto id = foe(5.f).id;
    const auto guardian = std::ranges::find(world.fight.monsters, id, &Monster::id);
    guardian->super = TerrorQuest::kSealBosses.back();
    const auto kill = d2d::autopilot::diablo_errand(world);
    assert(kill.kind == Errand::Kind::kill && kill.level == areas::kChaosSanctuary && kill.label == hunt.label && kill.monster != hunt.monster);
    guardian->hit_points = 0;
    guardian->mode = "DD";
    assert(d2d::autopilot::diablo_errand(world).kind == Errand::Kind::clear);
    std::puts("OK: a guardian about is gone for");

    // The Frigid Highlands' cages: the waypoint there first.
    auto& bits = lead.character.header.quests[kNightmare];
    for (const int quest : { TerrorQuest::kQuest, d2d::rules::SiegeQuest::kQuest }) d2d::rules::quest::set(bits, quest, 0);
    d2d::rules::quest::set(bits, d2d::rules::RescueQuest::kQuest, 2);
    send_to(areas::kFrigidHighlands);
    Brain brain;
    brain.set_enabled(true);
    std::uint32_t now = 3000 * kTickMs;
    int tick = 0;
    for (; tick < 3000 && !d2d::autopilot::waypoint_lit(world, areas::kFrigidHighlands); ++tick, now += kTickMs) {
        world.fight.monsters.clear();
        std::tie(world.players.back()->player.x, world.players.back()->player.y) = std::pair{ lead.player.x, lead.player.y };     // or she waits for him
        std::vector<Order> orders;
        for (const auto& command : brain.tick(d2d::autopilot::snapshot_from(world)).commands) orders.push_back({ lead.id, command });
        world.tick(orders, now + kTickMs, now);
    }
    std::printf("%s: the waypoint lit after %d ticks\n", std::string(brain.status().objective).c_str(), tick);
    assert(d2d::autopilot::waypoint_lit(world, areas::kFrigidHighlands));

    // A cage's door broken from afar: up to the freed, whose portal opens only then.
    using d2d::rules::RescueQuest;
    const auto [cage_x, cage_y] = world.level->nearest_free(lead.player.x > float(world.level->ds1.width()) / 2 ? lead.player.x - 25 : lead.player.x + 25, lead.player.y);
    const auto put = [&](int base) -> Monster& {
        world.fight.add_monster(make_monster(*data, int(data->mon_bin[std::size_t(base)]), cage_x, cage_y, rng, 0, true, 1, world.level->id), world.level);
        return world.fight.monsters.back();
    };
    world.fight.monsters.clear();
    auto& door = put(RescueQuest::kDoor);
    door.hit_points = 0;
    door.mode = "DD";
    auto& prisoner = put(RescueQuest::kPrisoner);
    prisoner.align = 1;
    const int cage = world.rescue.cage(int(cage_x * 5), int(cage_y * 5));
    world.rescue.prisoner_made(cage, 0, prisoner.id);
    world.rescue.freed_ids.push_back(prisoner.id);
    assert(world.rescue.portal_due(cage));
    // Before a monster far off, which is gone for once nobody waits.
    const auto fights = [&] {
        static_cast<void>(brain.tick(d2d::autopilot::snapshot_from(world)));
        return brain.status().phase == d2d::autopilot::Phase::combat;
    };
    static_cast<void>(foe(lead.player.x > float(world.level->ds1.width()) / 2 ? -20.f : 20.f));
    assert(!fights());
    const auto freed = std::exchange(world.rescue.freed_ids, {});
    assert(fights());
    world.rescue.freed_ids = freed;
    for (tick = 0; tick < 1000 && world.rescue.portal_due(cage); ++tick, now += kTickMs) {
        std::erase_if(world.fight.monsters, [](const Monster& monster) { return monster.align == 0 && monster.alive(); });
        std::tie(world.players.back()->player.x, world.players.back()->player.y) = std::pair{ lead.player.x, lead.player.y };
        std::vector<Order> orders;
        for (const auto& command : brain.tick(d2d::autopilot::snapshot_from(world)).commands) orders.push_back({ lead.id, command });
        world.tick(orders, now + kTickMs, now);
    }
    std::printf("the freed prisoners' portal after %d ticks\n", tick);
    std::fflush(stdout);
    assert(!world.rescue.portal_due(cage));

    // No way home from the altar till off the Summit: the Rite's `fighting` stays set after the Ancients.
    for (const auto& [level, done, shut] : { std::tuple{ areas::kArreatSummit, false, true }, std::tuple{ areas::kArreatSummit, true, true }, std::tuple{ areas::kThroneOfDestruction, true, false } }) {
        send_to(level);
        world.rite.fighting = true;
        world.rite.done = done;
        assert(d2d::autopilot::no_way_home(world) == shut);
    }
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_nightmare_acts: %s\n", error.what());
    return 1;
}
