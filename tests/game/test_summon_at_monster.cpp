// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// A trap, a Hydra or any other summon sent at a monster out of reach (its unit named, as a click on it does) goes out
// from where the hero stands: FUN_00461c70 walks at the unit for a melee range only (0x461d02). With shift too, and
// a held click casts again and stops when let go. Needs the game data.

#include <ai.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cmath>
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
    enum class Click { once, shift, held };
    struct Case { int character_class; std::string_view skill; Click click; };
    for (const Case tried : { Case{ kAssassin, "Wake of Fire Sentry", Click::once }, Case{ kAssassin, "Lightning Sentry", Click::shift }, Case{ kAssassin, "Lightning Sentry", Click::held },
                              Case{ kAssassin, "Shadow Master", Click::once }, Case{ kSorceress, "Hydra", Click::once }, Case{ kSorceress, "Hydra", Click::shift }, Case{ kAmazon, "Valkyrie", Click::once },
                              Case{ kAmazon, "Dopplezon", Click::once }, Case{ kNecromancer, "Clay Golem", Click::once }, Case{ kNecromancer, "FireGolem", Click::once }, Case{ kNecromancer, "Bone Prison", Click::once },
                              Case{ kDruid, "Raven", Click::once }, Case{ kDruid, "Oak Sage", Click::once }, Case{ kDruid, "Summon Grizzly", Click::once }, Case{ kDruid, "Plague Poppy", Click::once } }) {
        const int skill = data->skills.by_name.at(std::string(tried.skill));
        const auto& ids = data->skills.class_ids[std::size_t(tried.character_class)];
        d2d::rules::Rng rng(seed);
        auto fresh = new_character(*data, tried.character_class, "Caster", false, true, rng);
        Character character;
        character.name = "Caster";
        character.character_class = tried.character_class;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        character.expansion = true;
        character.fresh = true;
        character.stats.values[kMaxMana] = character.stats.values[kMana] = 900 << 8;
        character.stats.skills[std::size_t(std::ranges::find(ids, skill) - ids.begin())] = 10;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        World world(&*data, -1, -1);
        world.enter(character);
        world.level = &open;
        world.fight.enter(&open);
        auto& hero = world.lead();
        hero.player.x = hero.target_x = hero.player.goal_x = 40.5f;
        hero.player.y = hero.target_y = hero.player.goal_y = 40.5f;
        std::uint32_t now = 3000 * kTickMs;
        auto foe = make_monster(*data, data->monsters.by_id.at("zombie1"), 45.5f, 40.5f, rng, 0);
        foe.id = 900000;
        foe.hit_points = foe.stats.hit_points = 1000000;
        foe.stun_until = foe.stunned_until = now + 10000000;
        world.fight.monsters.clear();
        world.fight.monsters.push_back(std::move(foe));
        cmd::UseSkill click{ skill, 45.5f, 40.5f, 900000, true };
        click.stand = tried.click == Click::shift;
        const int held_ticks = tried.click == Click::held ? 60 : 1;
        const auto run = [&](int ticks) {
            for (int tick = 0; tick < ticks; ++tick) {
                std::vector<Order> orders;
                if (int(now / kTickMs) < 3000 + held_ticks) orders.push_back({ hero.id, click });
                std::erase_if(world.fight.monsters, [](const Monster& monster) { return monster.id != 900000; });
                now += kTickMs;
                world.tick(orders, now, now - kTickMs);
            }
        };
        const auto out = [&] { return std::ranges::count_if(hero.pets, [&](const auto& pet) { return pet.skill == skill && pet.monster.alive(); }); };
        run(held_ticks + 29);
        const auto made = out();
        const bool stood = std::hypot(hero.player.x - 40.5f, hero.player.y - 40.5f) < 0.1f;
        const bool by_it = std::ranges::any_of(hero.pets, [&](const auto& pet) { return pet.skill == skill && std::hypot(pet.monster.unit.x - 45.5f, pet.monster.unit.y - 40.5f) < 2.5f; });
        run(40);
        std::printf("%s: %lld out, by the monster %d, the caster at %.1f\n", std::string(tried.skill).c_str(), static_cast<long long>(made), int(by_it), double(hero.player.x));
        assert(stood);
        assert(made > 0 && by_it);
        assert(tried.click != Click::held || (made > 1 && out() <= made));
    }
    std::puts("test_summon_at_monster: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
