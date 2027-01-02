// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Hell waits for a party's leader to reach level 70, killing Baal again and again, with a full purse; a party run dry there goes back to
// Nightmare for gold. A hero alone does the same till 66, with less gold (Brain::hell_run). A mercenary who keeps falling within
// minutes isn't bought back with a party's last gold, but a hero alone has him back while he can pay twice over (affords_revival).

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <quests_act5.hpp>
#include <runewords.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;
using d2d::autopilot::ClientAction;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    const auto make = [&](int cls, const char* name, int difficulty, int level, int gold) {
        d2d::rules::Rng rng(seed);
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.header.difficulty = {};
        character.header.difficulty[std::size_t(difficulty)] = 0x80;
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        auto& stats = character.stats.values;
        stats[d2d::d2s::kLevel] = level;
        stats[d2d::d2s::kMaxLife] = stats[d2d::d2s::kLife] = 900 << 8;
        stats[d2d::d2s::kGoldBank] = gold;
        if (difficulty < 2) d2d::rules::quest::set(character.header.quests[std::size_t(difficulty)], d2d::rules::EveQuest::kQuest, 0);
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    constexpr int kInsight = 88;                // its row in Runes.txt, as saved
    std::string objective;
    bool waypoints = true, fallen = false;
    // What the leader asks of the client in the first minutes from town.
    const auto asks = [&](int difficulty, int level, int gold, bool party) {
        set_map_seed(*data, seed, difficulty);
        World world(&*data, -1, -1);
        auto leader = make(d2d::d2s::kSorceress, "Leader", difficulty, level, gold);
        if (waypoints) leader.header.waypoints[std::size_t(difficulty)].fill(0xff);
        if (fallen) {                           // a guard with Insight, 27,000 gold to have back
            leader.header.merc_seed = 77;
            leader.header.merc_exp = 40000000;
            leader.header.merc_dead = true;
            auto& insight = leader.merc_items.emplace_back();
            insight.code = "vou";
            insight.identified = insight.socketed = insight.runeword = true;
            insight.runeword_id = kInsight;
        }
        world.enter(std::move(leader));
        assert(d2d::autopilot::holds_insight(world, world.lead()) == fallen);
        if (party) world.join(make(d2d::d2s::kBarbarian, "Guard", difficulty, level, gold)).offline_follower = true;
        world.act_as(world.lead());
        const auto* town = data->level(d2d::rules::level_ids::kRogueEncampment);
        assert(town);
        world.arrive(town, town->start.first, town->start.second, "town");
        d2d::autopilot::Brain brain, helper;
        brain.set_enabled(true);
        std::uint32_t now = 60 * kTickMs;
        auto action = ClientAction::none;
        for (int tick = 0; tick < 6000 && action == ClientAction::none && in_town(world.level); ++tick, now += kTickMs) {
            auto decision = brain.tick_party(world);
            action = decision.action;
            std::vector<Order> orders;
            for (auto& command : decision.commands) orders.push_back({ world.lead().id, std::move(command) });
            if (party) helper.assist(world, *world.players.back(), orders);
            world.tick(orders, now + kTickMs, now);
        }
        objective = brain.status().objective;
        std::printf("difficulty %d level %d gold %d party %d: action %d, %s\n", difficulty, level, gold, int(party), int(action), objective.c_str());
        std::fflush(stdout);
        return action;
    };
    // Baal again for the levels, and the gold from where it costs less.
    assert(asks(1, 62, 200000, true) == ClientAction::none);
    assert(objective == "The Throne of Destruction");
    assert(asks(1, 71, 15000, true) == ClientAction::none);
    assert(objective == "Earning gold");
    waypoints = false;                          // no way to him: the levels from wherever there is one
    assert(asks(1, 62, 200000, true) == ClientAction::none);
    assert(objective == "Level up to 70");
    waypoints = true;
    assert(asks(1, 71, 200000, true) == ClientAction::next_difficulty);
    assert(asks(1, 66, 200000, false) == ClientAction::next_difficulty);
    assert(asks(1, 62, 200000, false) == ClientAction::none);
    assert(objective == "The Throne of Destruction");
    assert(asks(2, 71, 500, true) == ClientAction::previous_difficulty);
    assert(asks(2, 71, 200000, true) == ClientAction::none);
    // Alone and broke he goes back too, and stays till he can pay his way.
    assert(asks(1, 48, 70, false) == ClientAction::previous_difficulty);
    assert(asks(2, 71, 70, false) == ClientAction::previous_difficulty);
    assert(asks(0, 48, 5000, false) == ClientAction::none);
    assert(objective == "Earning gold");
    assert(asks(0, 48, 20000, false) == ClientAction::next_difficulty);
    // Back in Nightmare from Hell he earns it there, not in Normal, and his guard's price with it.
    assert(asks(1, 71, 70, false) == ClientAction::none);
    assert(objective == "Earning gold");
    assert(asks(1, 71, 30000, false) == ClientAction::next_difficulty);
    fallen = data->rules.ladder_runewords = true;      // and due a Spirit whose runes are short: from the Countess, who has them
    assert(asks(1, 71, 30000, false) == ClientAction::none);
    assert(objective == "Countess");
    assert(asks(1, 71, 90000, false) == ClientAction::next_difficulty);
    fallen = data->rules.ladder_runewords = false;

    // A guard of level 60 costs 27,000 to have back.
    set_map_seed(*data, seed, 2);
    World world(&*data, -1, -1);
    auto rich = make(d2d::d2s::kSorceress, "Leader", 2, 71, 100000);
    rich.header.merc_seed = 77;
    rich.header.merc_exp = 40000000;
    rich.header.merc_dead = true;
    world.enter(std::move(rich));
    assert(d2d::autopilot::affords_revival(d2d::autopilot::snapshot_from(world), 0));
    assert(d2d::autopilot::affords_revival(d2d::autopilot::snapshot_from(world), 1));
    assert(d2d::autopilot::affords_revival(d2d::autopilot::snapshot_from(world), 2));
    world.lead().character.stats.values[d2d::d2s::kGoldBank] = 40000;
    assert(!d2d::autopilot::affords_revival(d2d::autopilot::snapshot_from(world), 2));
    world.lead().character.stats.values[d2d::d2s::kGoldBank] = 100000;
    world.join(make(d2d::d2s::kBarbarian, "Guard", 2, 71, 0)).offline_follower = true;
    world.act_as(world.lead());
    assert(d2d::autopilot::affords_revival(d2d::autopilot::snapshot_from(world), 1));
    assert(!d2d::autopilot::affords_revival(d2d::autopilot::snapshot_from(world), 2));
    world.lead().character.stats.values[d2d::d2s::kGoldBank] = 2000000;
    assert(d2d::autopilot::affords_revival(d2d::autopilot::snapshot_from(world), 2));
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_hell_ready: %s\n", error.what());
    return 1;
}
