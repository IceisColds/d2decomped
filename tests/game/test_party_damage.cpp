// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party's shooting (d2d's own: the autopilot's): a leading Sorceress with mana potions at hand keeps no mana
// back, and from level 24 a Necromancer shoots into a crowd that the others wait for, and blows up a corpse beside two.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <d2s_items.hpp>
#include <fighter.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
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
    world.enter(make(d2d::d2s::kSorceress, "Leader"));
    auto& leader = world.lead();
    auto& nox = world.join(make(d2d::d2s::kNecromancer, "Nox"));
    nox.offline_follower = true;

    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    const std::uint32_t now = 3000 * kTickMs;
    world.tick({}, now, now - kTickMs);
    const auto fallen = data->monsters.by_id.find("fallen1");
    assert(fallen != data->monsters.by_id.end());
    const auto put = [&](float spot_x, float spot_y) -> Monster& {
        auto& foe = world.fight.monsters.emplace_back();
        foe.type = fallen->second;
        foe.id = 1000 + int(world.fight.monsters.size());
        foe.hit_points = foe.stats.hit_points = 10000;
        foe.stats.level = 60;
        foe.mode = "NU";
        foe.unit.x = spot_x;
        foe.unit.y = spot_y;
        return foe;
    };
    const auto learn = [&](World::Player& hero, const char* skill, int points) {
        const auto& ids = data->skills.class_ids[std::size_t(hero.character.character_class)];
        hero.character.stats.skills[std::size_t(std::ranges::find(ids, data->skills.by_name.at(skill)) - ids.begin())] = std::uint8_t(points);
    };
    const auto mana = [](World::Player& hero, int most, int left) {
        hero.character.stats.values[d2d::d2s::kMaxMana] = most << 8;
        hero.character.stats.values[d2d::d2s::kMana] = left << 8;
    };
    // The first skill the hero's fighter uses, -1 none.
    const auto uses = [&](World::Player& hero) {
        world.act_as(hero);
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        for (int tick = 0; tick < 40; ++tick) fighter.tick();
        fighter.fight(world, walker, commands, 10.f);
        world.act_as(leader);
        const auto* use = commands.empty() ? nullptr : std::get_if<cmd::UseSkill>(&commands.front());
        return use ? use->skill : -1;
    };
    place(leader, 40.f, 40.f);
    place(nox, 40.f, 41.f);

    // At a third of its mana a leader keeps the rest back from what a follower is on, unless it has potions.
    world.fight.monsters.clear();
    put(44.f, 40.f);
    learn(leader, "Fire Bolt", 1);
    learn(leader, "Fire Ball", 14);
    mana(leader, 100, 34);
    std::erase_if(leader.character.items, [](const d2d::d2s::Item& item) { return d2d::autopilot::is_mana(item.code); });
    assert(uses(leader) == data->skills.by_name.at("Fire Bolt"));
    for (int index = 0; index < 4; ++index) {
        auto& potion = leader.character.items.emplace_back();
        potion.code = "mp1";
        potion.location = d2d::d2s::item_location::kStored;
        potion.panel = d2d::d2s::item_panel::kInventory;
    }
    assert(uses(leader) == data->skills.by_name.at("Fire Ball"));

    // Six about in Nightmare (in Normal nobody waits), the nearest six cells off: a follower that shoots waits for
    // them only while it's young.
    leader.character.header.difficulty = { 0, 0x80, 0 };
    const auto grown = [&](int level) { nox.character.stats.values[d2d::d2s::kLevel] = level; };
    const int spear = data->skills.by_name.at("Bone Spear");
    mana(nox, 200, 200);
    learn(nox, "Bone Spear", 1);
    world.fight.monsters.clear();
    put(46.f, 40.f);
    for (int index = 0; index < 5; ++index) put(32.f, 40.f + float(index));
    const auto shoots = [&] {
        d2d::autopilot::Brain brain;
        std::vector<Order> orders;
        for (int tick = 0; tick < 6; ++tick) brain.assist(world, nox, orders);
        return std::ranges::any_of(orders, [&](const Order& order) {
            const auto* use = std::get_if<cmd::UseSkill>(&order.command);
            return use && use->skill == spear;
        });
    };
    grown(23);
    assert(!shoots());
    grown(24);
    assert(shoots());

    // A corpse beside two goes up; one with nobody by it doesn't.
    const int explosion = data->skills.by_name.at("Corpse Explosion");
    learn(nox, "Corpse Explosion", 1);
    const auto beside_corpse = [&](float offset) {
        world.fight.monsters.clear();
        put(44.f, 40.f);
        put(44.4f, 40.4f);
        auto& corpse = put(44.f + offset, 40.4f);
        corpse.hit_points = 0;
        corpse.mode = "DD";
        return uses(nox);
    };
    assert(beside_corpse(0.f) == explosion);
    assert(beside_corpse(-3.f) == spear);
    grown(23);                                       // as soon as he has it, not only from level 24
    assert(beside_corpse(0.f) == explosion);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_damage: %s\n", error.what());
    return 1;
}
