// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A hero goes for a monster that raises the dead before what stands nearer:
// the party killed the same Fallen again and again with their Shaman looking
// on, and one alone did in the Catacombs and the Den of Evil. Not for one far off, or one it can't see, nor in the
// Throne, nor alone on an errand to clear a level, but for a Barbarian and a Druid.

#include <autopilot.hpp>
#include <character_store.hpp>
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
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

namespace {

bool raises(const GameData& data, const char* id) {
    const auto& skills = data.monsters.types[std::size_t(data.monsters.by_id.at(id))].skill;
    return std::ranges::any_of(skills, [](std::string_view skill) { return skill == "Resurrect" || skill == "Resurrect2"; });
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
    // Each act's own that raises has the skill, and what it raises hasn't.
    for (const char* id : { "fallenshaman1", "fallenshaman5", "unraveler1", "unraveler5", "fetishshaman1" }) assert(raises(*data, id));
    for (const char* id : { "fallen1", "skeleton1", "fetish1" }) assert(!raises(*data, id));

    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(make(4, "Hero"));
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    world.level = &open;
    world.fight.enter(&open);
    const std::uint32_t now = 3000 * kTickMs;
    world.tick({}, now, now - kTickMs);
    // One close by to the right, another to the left; true when it goes left.
    const auto goes_left = [&](const char* left, float off, bool sweep = false) {
        world.fight.monsters.clear();
        for (const auto& [id, spot] : { std::pair{ "fallen1", 41.f }, std::pair{ left, 40.f - off } }) {
            auto& foe = world.fight.monsters.emplace_back();
            foe.type = data->monsters.by_id.at(id);
            foe.id = 1000 + int(world.fight.monsters.size());
            foe.hit_points = foe.stats.hit_points = 10000;
            foe.mode = "NU";
            foe.unit.x = spot;
            foe.unit.y = 40.f;
        }
        auto& hero = world.lead();
        hero.player.x = hero.target_x = hero.player.goal_x = 40.f;
        hero.player.y = hero.target_y = hero.player.goal_y = 40.f;
        hero.player.walking = false;
        hero.player.path.clear();
        d2d::autopilot::Fighter fighter;
        d2d::autopilot::Walker walker;
        std::vector<Command> commands;
        fighter.tick();
        const bool engaged = fighter.fight(world, walker, commands, 10.f, -1, sweep);
        assert(engaged && commands.size() == 1);
        const auto* move = std::get_if<cmd::Move>(&commands.front());
        const auto* use = std::get_if<cmd::UseSkill>(&commands.front());
        assert(move || use);
        return (move ? move->x : use->x) < 40.f;
    };
    // Alone.
    for (int character_class = d2d::d2s::kAmazon; character_class <= d2d::d2s::kAssassin; ++character_class) {
        const bool wades_in = character_class == d2d::d2s::kBarbarian || character_class == d2d::d2s::kDruid;
        world.lead().character.character_class = character_class;
        assert(goes_left("fallenshaman1", 5.f) && goes_left("fallenshaman1", 5.f, true) == wades_in);
    }
    world.lead().character.character_class = d2d::d2s::kBarbarian;
    world.join(make(4, "Friend")).offline_follower = true;
    world.act_as(world.lead());
    assert(goes_left("fallenshaman1", 5.f));
    assert(goes_left("fallenshaman1", 5.f, true));
    assert(goes_left("unraveler1", 5.f));
    assert(goes_left("fetishshaman1", 5.f));
    assert(!goes_left("fallen1", 5.f));
    assert(!goes_left("fallenshaman1", 9.f));
    open.id = d2d::rules::level_ids::kThroneOfDestruction;
    assert(!goes_left("fallenshaman1", 5.f));
    open.id = d2d::rules::level_ids::kBloodMoor;
    assert(goes_left("fallenshaman1", 5.f));
    // A wall between them.
    for (int row = 0; row < open.ds1.height() * 5; ++row) open.walk[std::size_t(row * open.ds1.width() * 5 + 38 * 5)] = 0xffff;
    assert(!goes_left("fallenshaman1", 5.f));
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_raisers: %s\n", error.what());
    return 1;
}
