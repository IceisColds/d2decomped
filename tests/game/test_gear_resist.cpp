// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The autopilot's gear score values elemental resistance as the next
// difficulty's in Acts 4 and 5 (gear.cpp prop_score, d2d's own weighting):
// a ring of 30 fire resistance is worth more to a Normal character in the
// Pandemonium Fortress than in the Rogue Encampment, and as much as Nightmare's.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <quests.hpp>
#include <world.hpp>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>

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
    auto fresh = new_character(*data, 3, "Galen", false, true, rng);
    Character character;
    character.name = "Galen";
    character.character_class = 3;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = true;
    character.expansion = true;
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    d2d::d2s::Item ring;
    ring.code = "rin";
    ring.quality = 4;
    ring.identified = true;
    ring.props.push_back({ .stat = d2d::d2s::kFireResist, .value = 30 });
    const float act1 = d2d::autopilot::gear_score(world, ring);
    const Level* fortress = data->level(d2d::rules::level_ids::kPandemoniumFortress);
    assert(fortress);
    world.level = fortress;
    const float act4 = d2d::autopilot::gear_score(world, ring);
    std::printf("fire ring: %.1f in Act 1, %.1f in Act 4\n", double(act1), double(act4));
    assert(std::abs((act4 - act1) - 30.f * (1.1f - 0.6f)) < 0.01f);
    // Back in an easier place it's worth what it was: in Normal's Act 1 once its Baal is dead, and after Nightmare's Act 4.
    world.level = data->level(d2d::rules::level_ids::kRogueEncampment);
    auto& header = world.lead().character.header;
    assert(std::abs(d2d::autopilot::gear_score(world, ring) - act1) < 0.01f);
    d2d::rules::quest::set(header.quests[0], d2d::rules::EveQuest::kQuest, 0);
    assert(std::abs(d2d::autopilot::gear_score(world, ring) - act4) < 0.01f);
    header.difficulty[1] = 3;
    const float later = d2d::autopilot::gear_score(world, ring);
    std::printf("fire ring: %.1f in Act 1 again after Nightmare's Act 4\n", double(later));
    assert(std::abs((later - act1) - 30.f * (1.8f - 0.6f)) < 0.01f);
    // A rune gives what it gives in that item: Ral in a shield, 35 fire resistance (gems.txt), though it has no
    // properties of its own.
    d2d::d2s::Item shield;
    shield.code = "kit";
    shield.quality = 2;
    shield.identified = true;
    const float bare = d2d::autopilot::gear_score(world, shield);
    d2d::d2s::Item rune;
    rune.code = "r08";
    rune.identified = true;
    shield.socketed_items.push_back(std::move(rune));
    const float filled = d2d::autopilot::gear_score(world, shield);
    std::printf("kite shield: %.1f bare, %.1f with a Ral\n", double(bare), double(filled));
    assert(filled > bare + 20.f);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_gear_resist: %s\n", error.what());
    return 1;
}
