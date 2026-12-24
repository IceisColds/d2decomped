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
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_skip_deadly: %s\n", error.what());
    return 1;
}
