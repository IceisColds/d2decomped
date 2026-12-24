// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Hell's mummies that raise the others are immune to magic (MonStats.txt's ResMa(H)), which is all a Necromancer of the
// party casts: he leaves one to who can hurt it, instead of going for it first with his wand (d2d's own: game.exe has no
// offline party).

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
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
#include <variant>
#include <vector>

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
    const auto make = [&](int cls, const char* name, const char* spell) {
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        character.stats.values[d2d::d2s::kLevel] = 60;
        character.stats.values[d2d::d2s::kMaxLife] = character.stats.values[d2d::d2s::kLife] = 600 << 8;
        character.stats.values[d2d::d2s::kMaxMana] = character.stats.values[d2d::d2s::kMana] = 300 << 8;
        const auto& ids = data->skills.class_ids[std::size_t(cls)];
        const auto found = std::ranges::find(ids, data->skills.by_name.at(spell));
        assert(found != ids.end());
        character.stats.skills[std::size_t(found - ids.begin())] = 20;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kSorceress, "Leader", "Frozen Orb"));
    world.join(make(d2d::d2s::kNecromancer, "Bones", "Bone Spear")).offline_follower = true;
    world.join(make(d2d::d2s::kPaladin, "Hammers", "Blessed Hammer")).offline_follower = true;
    auto& lead = world.lead();
    auto& bones = *world.players[1];
    auto& hammers = *world.players[2];
    const Level* steppes = data->level(d2d::rules::level_ids::kOuterSteppes);
    assert(steppes);
    const auto [spot_x, spot_y] = steppes->nearest_free(float(steppes->ds1.width()) / 2, float(steppes->ds1.height()) / 2);
    world.act_as(lead);
    world.arrive(steppes, spot_x, spot_y, "the test");
    const int spear = data->skills.by_name.at("Bone Spear");
    const auto put = [&](const char* row, float off, int difficulty) {
        auto beast = make_monster(*data, data->monsters.by_id.at(row), bones.player.x + off, bones.player.y, rng, difficulty, true, 1, steppes->id);
        beast.aware = true;
        world.fight.add_monster(std::move(beast), world.level);
    };
    const auto stand = [&](World::Player& hero, float off) {
        hero.player.x = bones.player.x + off;
        hero.player.y = bones.player.y;
    };
    // Bones' first command, empty when he does nothing for twenty ticks.
    const auto first = [&] {
        world.act_as(bones);
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        for (int tick = 0; tick < 20 && commands.empty(); ++tick) {
            fighter.tick();
            fighter.fight(world, walker, commands, 9.f);
        }
        return commands;
    };
    const auto casts_at = [&](const std::vector<Command>& commands, std::size_t index) {
        const auto* use = commands.empty() ? nullptr : std::get_if<cmd::UseSkill>(&commands.front());
        return use && use->skill == spear && use->unit == world.fight.monsters[index].id;
    };
    const auto clear = [&] { world.fight.monsters.clear(); };

    clear();
    put("unraveler2", 4.f, 1);
    stand(lead, -4.f);
    stand(hammers, -4.f);
    assert(casts_at(first(), 0));
    std::puts("OK: in Nightmare he throws his spear at the mummy");
    clear();
    put("unraveler2", 4.f, 2);
    assert(world.fight.monsters[0].target(*data).res[1] >= 100);
    assert(first().empty());
    std::puts("OK: Hell's he leaves to the Sorceress behind him");
    put("fallen1", 7.f, 2);
    assert(casts_at(first(), 1));
    std::puts("OK: and takes what his spear hurts, though it's further and raises no one");
    clear();
    put("unraveler2", 4.f, 2);
    stand(lead, -14.f);
    stand(hammers, 3.f);
    assert(!first().empty());
    std::puts("OK: a Paladin with only his hammers can't have it left to him");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_magic_immune: %s\n", error.what());
    return 1;
}
