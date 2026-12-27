// SPDX-License-Identifier: GPL-3.0-or-later
// lab_saved <folder> <minutes> <seed> [lead=<name>] [out=<new folder>]: the autopilot plays on from a folder of saves,
// one hero or a party of up to eight, under the flight recorder. The folder is only read. With `out` the heroes as
// they are at the end are written to a new folder, to start from in their turn.
#undef NDEBUG
#include "case_input.hpp"
#include "recorder.hpp"

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using d2d::autopilot::Brain;
using d2d::autopilot::ClientAction;
using d2d::game::Character;
using d2d::game::CharacterStore;
using d2d::game::World;

constexpr std::size_t kMostHeroes = 8;

std::vector<Character> load_all(const fs::path& folder, std::string_view lead, const d2d::game::GameData& data) {
    std::vector<std::string> names;
    for (const auto& entry : fs::directory_iterator(folder))
        if (entry.path().extension() == ".d2s") names.push_back(entry.path().stem().string());
    std::ranges::sort(names);
    if (names.empty() || names.size() > kMostHeroes) throw std::invalid_argument("one to eight .d2s files are wanted in the folder");
    if (!lead.empty()) {
        const auto found = std::ranges::find(names, lead);
        if (found == names.end()) throw std::invalid_argument("no save of the lead's name");
        std::rotate(names.begin(), found, found + 1);
    }
    const CharacterStore store{ folder, &*data.item_tables };
    std::vector<Character> heroes;
    for (const auto& name : names) {
        auto hero = store.load(name, data);
        if (!hero) throw std::invalid_argument(name + ": " + hero.error());
        heroes.push_back(std::move(*hero));
    }
    return heroes;
}

void enter(World& world, std::vector<Brain>& brains, const std::vector<Character>& heroes) {
    world.enter(heroes.front());
    for (std::size_t slot = 1; slot < heroes.size(); ++slot) {
        world.join(heroes[slot]).offline_follower = true;
        brains[slot] = Brain{};
    }
}

std::vector<Character> leave(World& world, int difficulty) {
    const int playing = world.lead().character.header.active_difficulty();
    std::vector<Character> heroes;
    for (const auto& member : world.players) {
        world.act_as(*member);
        heroes.push_back(d2d::autopilot::rejoining_member(world, member.get() == &world.lead() ? difficulty : playing));
    }
    world.act_as(world.lead());
    return heroes;
}

} // namespace

int main(int argc, char** argv) try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    if (argc < 4) throw std::invalid_argument("lab_saved <folder> <minutes> <seed> [lead=<name>] [out=<new folder>]");
    const fs::path folder = argv[1];
    constexpr int kTicksAMinute = int(60000 / d2d::game::kTickMs);
    const int ticks = d2d::test::arg_in(argv[2], 1, 6000) * kTicksAMinute;
    const int seed = d2d::test::arg_in(argv[3], 1, 1'000'000);
    std::string lead;
    fs::path kept;
    for (int index = 4; index < argc; ++index) {
        const std::string_view option = argv[index];
        if (option.starts_with("lead=")) lead = option.substr(5);
        else if (option.starts_with("out=")) kept = option.substr(4);
        else throw std::invalid_argument("unknown option " + std::string(option));
    }
    if (!kept.empty() && fs::exists(kept)) throw std::invalid_argument("out= wants a folder that isn't there yet");
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    auto data = d2d::game::load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    auto heroes = load_all(folder, lead, *data);
    d2d::game::set_map_seed(*data, seed, heroes.front().header.active_difficulty());
    World world(&*data, -1, -1);
    std::vector<Brain> brains(heroes.size());
    brains.front().set_enabled(true);
    enter(world, brains, heroes);
    std::uint32_t now = 60 * d2d::game::kTickMs;
    int restarts = 0, last_area = -1;
    d2d::test::lab::Recorder recorder("saved", unsigned(seed));
    for (int tick = 0; tick < ticks; ++tick, now += d2d::game::kTickMs) {
        const auto decision = brains.front().tick_party(world);
        if (tick % kTicksAMinute == 0 || last_area != world.level->id) {
            std::printf("Tick %d level %d area %d objective %s\n", tick, int(world.lead().character.stats.get(d2d::d2s::kLevel)), world.level->id, decision.status.objective.c_str());
            std::fflush(stdout);
        }
        last_area = world.level->id;
        if (decision.action != ClientAction::none) {
            recorder.observe(world, tick, decision);
            const int difficulty = world.lead().character.header.active_difficulty() + (decision.action == ClientAction::next_difficulty ? 1 : decision.action == ClientAction::previous_difficulty ? -1 : 0);
            heroes = leave(world, difficulty);
            d2d::game::set_map_seed(*data, seed, difficulty);
            data->game_seed = std::uint32_t(seed + ++restarts);
            brains.front().new_game();
            enter(world, brains, heroes);
            continue;
        }
        std::vector<d2d::game::Order> orders;
        for (const auto& command : decision.commands) orders.push_back({ world.lead().id, command });
        for (std::size_t slot = 1; slot < brains.size(); ++slot) brains[slot].assist(world, *world.players[slot], orders);
        recorder.observe(world, tick, decision, orders);
        world.tick(orders, now + d2d::game::kTickMs, now);
    }
    recorder.finish();
    heroes = leave(world, world.lead().character.header.active_difficulty());
    for (const auto& hero : heroes) std::printf("%s level %d exp %lld\n", hero.name.c_str(), int(hero.stats.get(d2d::d2s::kLevel)), static_cast<long long>(hero.stats.get(d2d::d2s::kExp)));
    if (kept.empty()) return 0;
    fs::create_directories(kept);
    const CharacterStore store{ kept, &*data->item_tables };
    for (const auto& hero : heroes)
        if (const auto why = store.save(hero.header, hero.stats, hero.items, &hero.corpse, &hero.merc_items); !why.empty()) throw std::runtime_error(hero.name + ": " + why);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "lab_saved: %s\n", error.what());
    return 1;
}
