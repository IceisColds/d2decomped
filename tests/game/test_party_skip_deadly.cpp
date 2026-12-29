// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party's leader on an errand's way (d2d's own: game.exe has no offline party): she teleports past a
// champion or a big pack, and walks by a few plain monsters. Not with party_teleport off, alone, or at the errand's
// own level.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
#include <ds1.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <quests.hpp>
#include <route.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <variant>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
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
        character.stats.values[d2d::d2s::kLevel] = 22;
        character.stats.values[d2d::d2s::kMaxLife] = character.stats.values[d2d::d2s::kLife] = 180 << 8;
        character.stats.values[d2d::d2s::kGold] = 5000;            // neither poor nor thirsty: no other errand first
        character.stats.values[d2d::d2s::kMaxMana] = character.stats.values[d2d::d2s::kMana] = 200 << 8;
        for (int potion = 0; potion < 4; ++potion) {
            auto& drink = character.items.emplace_back();
            drink.code = "hp3";
            drink.location = d2d::d2s::item_location::kStored;
            drink.panel = d2d::d2s::item_panel::kInventory;
            drink.column = 9;
            drink.row = potion;
        }
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kSorceress, "Leader"));
    world.join(make(d2d::d2s::kPaladin, "Guard")).offline_follower = true;
    auto& lead = world.lead();
    auto& guard = *world.players[1];
    d2d::d2s::Item eye;                                  // Khalim's Eye had, his Brain is next
    eye.code = "qey";
    lead.character.items.push_back(std::move(eye));

    const int teleport = data->skills.by_name.at("Teleport");
    const auto& ids = data->skills.class_ids[d2d::d2s::kSorceress];
    lead.character.stats.skills[std::size_t(std::ranges::find(ids, teleport) - ids.begin())] = 1;

    // Whether she teleports on the way with so many skeletons that far off.
    bool fought = false;                                 // went for one instead
    const auto jumps = [&](int level_id, int count, d2d::rules::Boss boss, float off = 9.f) {
        fought = false;
        const Level* level = data->level(level_id);
        assert(level);
        const auto [spot_x, spot_y] = level->nearest_free(float(level->ds1.width()) / 2, float(level->ds1.height()) / 2);
        world.act_as(lead);
        world.arrive(level, spot_x, spot_y, "the test");
        guard.player.x = lead.player.x;
        guard.player.y = lead.player.y;
        world.fight.monsters.clear();
        for (int beast = 0; beast < count; ++beast) {
            world.fight.add_monster(make_monster(*data, 0, lead.player.x + off, lead.player.y, rng, 0, true, 1, level->id), world.level);
            world.fight.monsters.back().boss = boss;
        }
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        for (int tick = 0; tick < 40; ++tick) {
            const auto decision = brain.tick_party(world);
            assert(decision.status.objective == "Khalim's Brain");
            fought = fought || decision.status.phase == d2d::autopilot::Phase::combat;
            for (const auto& command : decision.commands)
                if (const auto* use = std::get_if<cmd::UseSkill>(&command); use && use->skill == teleport) return true;
        }
        return false;
    };
    using d2d::rules::Boss;
    constexpr int kFlayerJungle = 78, kFlayerDungeon3 = 91;
    assert(!jumps(kFlayerJungle, 0, Boss::none) && !jumps(kFlayerJungle, 4, Boss::none));
    std::puts("OK: she walks by a few");
    assert(jumps(kFlayerJungle, 1, Boss::champion) && jumps(kFlayerJungle, 12, Boss::none));
    std::puts("OK: past a champion or a dozen she teleports");
    // With a hero down there's no jumping: she stays and fights.
    static_cast<void>(jumps(kFlayerJungle, 1, Boss::champion, 5.f));
    assert(!fought);
    guard.ghost = true;
    assert(!jumps(kFlayerJungle, 1, Boss::champion, 5.f) && fought);
    guard.ghost = false;
    assert(!jumps(kFlayerDungeon3, 1, Boss::champion));
    world.party_teleport = false;
    assert(!jumps(kFlayerJungle, 1, Boss::champion));
    world.party_teleport = true;
    guard.offline_follower = false;
    assert(!jumps(kFlayerJungle, 1, Boss::champion));
    std::puts("OK: not where the errand is, switched off or alone");

    // Alone in Hell she goes so to the Viper Amulet, few or many there, on the altar's own level too, and lands clear of
    // them; not with too little mana for it.
    std::erase(world.fight.heroes, static_cast<Fight::Hero*>(&guard));             // as World::leave, without its save
    const auto away = std::move(world.players.back());
    world.players.pop_back();
    lead.character.header.difficulty = { 0x04, 0x04, 0x81 };
    d2d::rules::quest::set(lead.character.header.quests[2], d2d::rules::ActTwoOpening::kQuest, 0);
    std::erase_if(lead.character.items, [](const auto& item) { return item.code == "qey"; });
    for (const char* code : { "box", "msf" }) {
        auto& part = lead.character.items.emplace_back();
        part.code = code;
        part.location = d2d::d2s::item_location::kStored;
        part.panel = d2d::d2s::item_panel::kStash;
    }
    const auto dashes = [&](int level_id, int count, int mana, int kind = 0) {
        lead.character.stats.values[d2d::d2s::kMana] = mana << 8;
        const Level* level = data->level(level_id);
        assert(level);
        world.act_as(lead);
        world.arrive(level, level->start.first, level->start.second, "the test");
        world.fight.monsters.clear();
        for (int beast = 0; beast < count; ++beast) world.fight.add_monster(make_monster(*data, kind, lead.player.x + 3.f, lead.player.y, rng, 0, true, 1, level->id), world.level);
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        for (int tick = 0; tick < 40; ++tick) {
            const auto decision = brain.tick_party(world);
            if (tick == 0) std::printf("level %d: %s\n", level_id, decision.status.objective.c_str());
            std::fflush(stdout);
            for (const auto& command : decision.commands)
                if (const auto* use = std::get_if<cmd::UseSkill>(&command); use && use->skill == teleport) {
                    assert(std::ranges::none_of(world.fight.monsters, [&](const auto& monster) { return monster.alive() && std::hypot(monster.unit.x - use->x, monster.unit.y - use->y) < 2.5f; }));
                    return true;
                }
        }
        return false;
    };
    namespace areas = d2d::rules::level_ids;
    assert(dashes(areas::kLostCity, 0, 200) && dashes(areas::kClawViperTempleLevel1, 3, 200) && dashes(areas::kClawViperTempleLevel2, 3, 200));
    assert(!dashes(areas::kClawViperTempleLevel1, 0, 20));
    // Beset, on three sides, all over the temple's first floor: she's off before she fights, five in six fights there lost.
    {
        const Level* temple = data->level(areas::kClawViperTempleLevel1);
        const float across = float(temple->ds1.width()), down = float(temple->ds1.height());
        int off = 0, stood = 0;
        for (int spot = 0; spot < 64; ++spot) {
            const auto [from_x, from_y] = temple->nearest_free(across * (float(spot % 8) + 0.5f) / 8, down * (float(spot / 8) + 0.5f) / 8);
            lead.character.stats.values[d2d::d2s::kMana] = 200 << 8;
            world.arrive(temple, from_x, from_y, "the test");
            world.act_as(lead);
            world.fight.monsters.clear();
            for (const auto& [step_x, step_y] : { std::pair{ 1.f, 0.f }, std::pair{ -1.f, 0.f }, std::pair{ 0.f, 1.f } })
                world.fight.add_monster(make_monster(*data, 0, lead.player.x + step_x, lead.player.y + step_y, rng, 0, true, 1, temple->id), world.level);
            d2d::autopilot::Brain brain;
            brain.set_enabled(true);
            int first = -1;
            for (int tick = 0; tick < 20 && first < 0; ++tick)
                for (const auto& command : brain.tick_party(world).commands)
                    if (const auto* use = std::get_if<cmd::UseSkill>(&command); use && first < 0) first = use->skill;
            off += int(first == teleport);
            stood += int(first >= 0 && first != teleport);
        }
        std::printf("beset: %d off, %d fought\n", off, stood);
        std::fflush(stdout);
        assert(off > stood * 8 && off > 32);
    }
    // To Khalim's Brain too, out of a soul's sight when she can.
    auto& eye_held = lead.character.items.emplace_back();
    eye_held.code = "qey";
    lead.character.header.difficulty = { 0x04, 0x04, 0x82 };
    assert(dashes(kFlayerJungle, 0, 200) && dashes(kFlayerDungeon3, 0, 200));
    const int soul = int(std::ranges::find(data->monsters.types, "WillOWisp", [](const auto& row) { return row.ai_name; }) - data->monsters.types.begin());
    const Level* dungeon = data->level(kFlayerDungeon3);
    // From all over the dungeon, a soul six cells off: the first hop out of its sight more often than not.
    int hidden = 0, hops = 0;
    const float wide = float(dungeon->ds1.width()), high = float(dungeon->ds1.height());
    for (int spot = 0; spot < 64; ++spot) {
        const auto [from_x, from_y] = dungeon->nearest_free(wide * (float(spot % 8) + 0.5f) / 8, high * (float(spot / 8) + 0.5f) / 8);
        lead.character.stats.values[d2d::d2s::kMana] = 200 << 8;
        world.arrive(dungeon, from_x, from_y, "the test");
        world.act_as(lead);
        world.fight.monsters.clear();
        const auto [soul_x, soul_y] = dungeon->nearest_free(lead.player.x + (spot % 2 ? 6.f : -6.f), lead.player.y);
        world.fight.add_monster(make_monster(*data, soul, soul_x, soul_y, rng, 0, true, 1, dungeon->id), world.level);
        d2d::autopilot::Brain brain;
        brain.set_enabled(true);
        bool hopped = false;
        for (int tick = 0; tick < 20 && !hopped; ++tick)
            for (const auto& command : brain.tick_party(world).commands)
                if (const auto* use = std::get_if<cmd::UseSkill>(&command); use && use->skill == teleport && !hopped) {
                    hopped = true;
                    ++hops;
                    hidden += int(!d2d::autopilot::clear_line(*dungeon, soul_x, soul_y, use->x, use->y, d2d::autopilot::kMissileMask));
                }
    }
    std::printf("%d hops, %d out of its sight\n", hops, hidden);
    std::fflush(stdout);
    assert(hops > 0 && hidden * 2 > hops);
    std::puts("OK: alone to the Viper Amulet and Khalim's Brain by Teleport");

    // And through the palace and the Sanctuary to the Summoner, but he's fought once he's near.
    lead.character.header.difficulty = { 0x04, 0x04, 0x81 };
    auto& staff = lead.character.items.emplace_back();
    staff.code = "hst";
    staff.location = d2d::d2s::item_location::kStored;
    staff.panel = d2d::d2s::item_panel::kStash;
    assert(dashes(areas::kPalaceCellarLevel1, 0, 200) && dashes(areas::kArcaneSanctuary, 0, 200) && dashes(areas::kArcaneSanctuary, 3, 200));
    assert(!dashes(areas::kArcaneSanctuary, 1, 200, d2d::rules::monster_ids::kSummoner));
    std::puts("OK: so to the Summoner");

    // Beset on the Sanctuary's walks, all over it, she's off as well.
    {
        const Level* sanctuary = data->level(areas::kArcaneSanctuary);
        const float across = float(sanctuary->ds1.width()), down = float(sanctuary->ds1.height());
        int off = 0, stood = 0;
        for (int spot = 0; spot < 64; ++spot) {
            const auto [from_x, from_y] = sanctuary->nearest_free(across * (float(spot % 8) + 0.5f) / 8, down * (float(spot / 8) + 0.5f) / 8);
            lead.character.stats.values[d2d::d2s::kMana] = 200 << 8;
            world.arrive(sanctuary, from_x, from_y, "the test");
            world.act_as(lead);
            world.fight.monsters.clear();
            for (const auto& [step_x, step_y] : { std::pair{ 1.f, 0.f }, std::pair{ -1.f, 0.f }, std::pair{ 0.f, 1.f } })
                world.fight.add_monster(make_monster(*data, 0, lead.player.x + step_x, lead.player.y + step_y, rng, 0, true, 1, sanctuary->id), world.level);
            d2d::autopilot::Brain brain;
            brain.set_enabled(true);
            bool gone = false;
            for (int tick = 0; tick < 20 && !gone; ++tick)
                for (const auto& command : brain.tick_party(world).commands)
                    if (const auto* use = std::get_if<cmd::UseSkill>(&command); use && use->skill == teleport) gone = true;
            off += int(gone);
            stood += int(!gone);
        }
        std::printf("beset in the Sanctuary: %d off, %d stood\n", off, stood);
        std::fflush(stdout);
        assert(off > stood * 8);
    }
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_skip_deadly: %s\n", error.what());
    return 1;
}
