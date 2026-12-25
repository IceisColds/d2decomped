// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The autopilot plays a character through the World alone, as fast as it
// ticks: what it gets done in some hours of game time. As a test, a few
// minutes each of a fresh Paladin and Sorceress. By hand,
//   test_autopilot_play <class 0..6> <minutes> <seed> [name=number]...
// level=, difficulty= (0..2) and act= (1..5): a character that far along,
// with that act's gold and no gear but its first. at=: the level it stands on.
// done_from=, done_to=: quests (QuestBits words) it has behind it.
// farm=: the farming run (farm_targets) from the start; gold=: in the bank,
// times the level squared.
// commands=: from that minute on, what it does each tick.
#include "../case_input.hpp"

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

static int play(int argc, char** argv, int default_class) {
    const char* mpq_dir = std::getenv("D2_MPQ_DIR");
    const char* home = std::getenv("HOME");
    const fs::path data_dir = mpq_dir ? fs::path(mpq_dir) : fs::path(home ? home : "") / "Workspace/private/diablo2";
    if (!fs::exists(data_dir / "d2data.mpq")) {
        std::printf("SKIP: no d2data.mpq in %s\n", data_dir.string().c_str());
        return D2D_TEST_SKIPPED;
    }
    const auto number = [&](int index, int low, int high, int otherwise) { return argc > index ? int(d2d::test::arg_in(argv[index], low, high)) : otherwise; };
    const int character_class = number(1, 0, 6, default_class), minutes = number(2, 1, 6000, 12);
    const auto seed = std::uint32_t(number(3, 1, 1000000, 4660));
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    auto data = load_game_data(data_dir, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);

    d2d::rules::Rng rng(seed);
    auto made = new_character(*data, character_class, "Pilot", false, true, rng);
    Character character;
    character.character_class = character_class;
    character.name = "Pilot";
    character.header = std::move(made.header);
    character.stats = made.stats;
    character.items = std::move(made.items);
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = true;

    const auto option = [&](std::string_view name, int low, int high, int otherwise) {
        for (int index = 4; index < argc; ++index)
            if (const std::string_view word = argv[index]; word.starts_with(name) && word.size() > name.size() && word[name.size()] == '=') return d2d::test::arg_in(word.substr(name.size() + 1), low, high);
        return otherwise;
    };
    const int start_level = option("level", 1, 99, 1), start_difficulty = option("difficulty", 0, 2, 0), start_act = option("act", 1, 5, 1), start_at = option("at", 0, 136, 0);
    const int commands_from = option("commands", 0, 6000, 6001);
    if (start_level > 1) {
        const auto save_class = std::size_t(character_class);
        d2d::rules::gain_exp(character.stats, data->exp_next[std::size_t(start_level - 1)], data->exp_next, data->class_gains[save_class], data->max_level);
        character.stats.values[std::size_t(d2d::d2s::kGoldBank)] = std::int64_t(start_level) * start_level * option("gold", 1, 1000, 100);
        character.header.level = std::uint8_t(start_level);
    }
    for (int index = 0; index < 3; ++index)
        character.header.difficulty[std::size_t(index)] = std::uint8_t(index == start_difficulty ? 0x80 | (start_act - 1) : index < start_difficulty ? 4 : 0);
    for (int quest = option("done_from", 0, 47, 1); quest <= option("done_to", 0, 47, 0); ++quest) character.header.quests[std::size_t(start_difficulty)][std::size_t(quest * 2)] |= 1;
    for (int act = 0; act < start_act; ++act)               // it came the long way
        for (const auto& entry : data->waypoint_levels[std::size_t(act)])
            if (const int index = waypoint_index(*data, entry.level); index >= 0 && (act + 1 < start_act || &entry == data->waypoint_levels[std::size_t(act)].data()) && (index > 0))
                character.header.waypoints[std::size_t(start_difficulty)][std::size_t(index >> 3)] |= std::uint8_t(1 << (index & 7));
    set_map_seed(*data, seed, start_difficulty);

    World world(&*data, -1, -1);
    world.enter(character);
    if (start_at > 0) {
        const auto* there = data->level(start_at);
        const auto [spot_x, spot_y] = there->nearest_free(float(there->ds1.width()) / 2, float(there->ds1.height()) / 2);
        world.arrive(there, spot_x, spot_y, "the test's start");
    }
    d2d::autopilot::Brain brain;
    brain.set_enabled(true);
    brain.set_build(d2d::autopilot::Build(option("build", 0, 2, 0)));
    if (const int farm = option("farm", 0, 9, -1); farm >= 0) {
        brain.set_mode(d2d::autopilot::Mode::farming);
        brain.set_farm_target(d2d::autopilot::farm_targets()[std::size_t(farm)]);
    }
    std::uint32_t now_ms = 60 * kTickMs;
    std::string objective;
    int level_id = -1, games = 1;
    const bool trace = argc > 2;
    const int ticks = minutes * 60 * 25;
    for (int tick = 0; tick < ticks; ++tick, now_ms += kTickMs) {
        const auto decision = brain.tick(d2d::autopilot::snapshot_from(world));
        if (trace && (decision.status.objective != objective || world.level->id != level_id || tick % (60 * 25) == 0)) {
            objective = decision.status.objective;
            level_id = world.level->id;
            const auto& stats = world.lead().character.stats;
            std::printf("%3d:%02d L%-2d d%d %-18s %-28s (%.0f,%.0f) life %lld/%lld gold %lld deaths %d chickens %d mana %lld slain %d hostiles %d\n", tick / 1500, tick / 25 % 60, decision.status.character_level,
                        decision.status.difficulty, world.level->name.c_str(), objective.c_str(), double(world.lead().player.x), double(world.lead().player.y),
                        static_cast<long long>(stats.get(d2d::d2s::kLife)), static_cast<long long>(stats.get(d2d::d2s::kMaxLife)),
                        static_cast<long long>(stats.get(d2d::d2s::kGold) + stats.get(d2d::d2s::kGoldBank)), decision.status.deaths, decision.status.chickens,
                        static_cast<long long>(stats.get(d2d::d2s::kMana)), int(std::ranges::count_if(world.fight.monsters, [](const auto& monster) { return monster.align == 0 && monster.hit_points <= 0; })),
                        int(std::ranges::count_if(world.fight.monsters, [](const auto& monster) { return monster.align == 0 && monster.hit_points > 0; })));
            std::fflush(stdout);
        }
        if (tick / 1500 >= commands_from) {
            std::printf("%d:%02d.%02d %s phase %d (%.2f,%.2f) life %lld:", tick / 1500, tick / 25 % 60, tick % 25, world.level->name.c_str(), int(decision.status.phase), double(world.lead().player.x),
                        double(world.lead().player.y), static_cast<long long>(world.lead().character.stats.fixed(d2d::d2s::kLife) >> 8));
            for (const auto& command : decision.commands) {
                std::printf(" %d", int(command.index()));
                if (const auto* asked = std::get_if<d2d::game::cmd::Interact>(&command); asked && asked->npc >= 0 && std::size_t(asked->npc) < world.level->npcs.size()) {
                    const auto& object = world.level->npcs[std::size_t(asked->npc)];
                    std::printf("=#%d:%d(%.1f,%.1f)", asked->npc, object.operate_fn, double(object.x), double(object.y));
                }
                if (const auto* move = std::get_if<cmd::Move>(&command)) std::printf("=move(%.2f,%.2f)", double(move->x), double(move->y));
                if (const auto* use = std::get_if<cmd::UseSkill>(&command)) std::printf("=skill%d(%.2f,%.2f)@%d", use->skill, double(use->x), double(use->y), use->unit);
            }
            std::printf("\n");
        }
        if (decision.action != d2d::autopilot::ClientAction::none) {
            const int difficulty = world.lead().character.header.active_difficulty() + (decision.action == d2d::autopilot::ClientAction::next_difficulty ? 1 : decision.action == d2d::autopilot::ClientAction::previous_difficulty ? -1 : 0);
            const auto again = d2d::autopilot::rejoining(world, difficulty);
            set_map_seed(*data, seed, difficulty);
            world.enter(again);
            brain.new_game();
            ++games;
            continue;
        }
        std::vector<Order> orders;
        orders.reserve(decision.commands.size());
        for (const auto& command : decision.commands) orders.push_back({ world.lead().id, command });
        world.tick(orders, now_ms + kTickMs, now_ms);
    }
    const auto& status = brain.status();
    std::printf("autopilot play: class %d level %d after %d minutes in %d games, %d deaths, %d chickens, %d runs, %s\n", character_class, status.character_level, minutes, games, status.deaths, status.chickens, status.runs,
                status.objective.c_str());
    if (trace) {
        const auto& lead = world.lead().character;
        const auto panel = panel_stats(*data, lead.header, lead.items, lead.stats);
        std::printf("  experience %lld gold %lld\n", static_cast<long long>(lead.stats.get(d2d::d2s::kExp)), static_cast<long long>(lead.stats.get(d2d::d2s::kGold) + lead.stats.get(d2d::d2s::kGoldBank)));
        std::printf("  resists %lld %lld %lld %lld defense %lld\n", static_cast<long long>(panel.res[0]), static_cast<long long>(panel.res[1]), static_cast<long long>(panel.res[2]),
                    static_cast<long long>(panel.res[3]), static_cast<long long>(panel.defense));
    }
    for (std::size_t index = 0; trace && index < data->skills.class_ids[std::size_t(character_class)].size(); ++index)
        if (const int points = world.lead().character.stats.skills[index]; points > 0) std::printf("  skill %d: %d\n", data->skills.class_ids[std::size_t(character_class)][index], points);
    if (argc > 1) return 0;
    const auto& den = world.lead().character.header.quests[0];
    assert((den[2] & 3) != 0);                 // the Den of Evil cleared (word 1): its last monster killed once every room was up
    // Alone, a Sorceress made level 5 on 11 of 48 maps and 4 on the rest: one map's 5 was luck.
    assert(status.character_level >= (character_class == d2d::d2s::kSorceress ? 4 : 5));
    assert(status.deaths <= 2);
    return 0;
}

int main(int argc, char** argv) try {
    const int result = play(argc, argv, d2d::d2s::kPaladin);
    if (result != 0 || argc > 1) return result;
    return play(argc, argv, d2d::d2s::kSorceress);
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_play: %s\n", error.what());
    return 1;
}
