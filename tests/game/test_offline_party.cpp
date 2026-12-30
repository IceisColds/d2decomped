// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Local co-op with one route and independent character decisions.
#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <world.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string_view>
#include <utility>
#include <vector>

using namespace d2d::game;

int main(int argc, char** argv) try {
    namespace fs = std::filesystem;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto make = [&](int cls, const char* name) {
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
    world.enter(make(1, "Lyra"));
    world.join(make(3, "Galen"));
    world.join(make(4, "Rurik"));
    world.join(make(2, "Nox"));
    world.join(make(0, "Kira"));
    assert(world.players.size() == 5);
    for (auto& player : world.players) player->offline_follower = player.get() != &world.lead();
    std::array<d2d::autopilot::Brain, 5> brains;
    brains.front().set_enabled(true);
    std::uint32_t now = 60 * kTickMs;
    const bool extended = argc == 2 && std::string_view(argv[1]) == "--extended";
    namespace areas = d2d::rules::level_ids;
    int den_entries = 0;
    int drinks = 0;
    // --act1 follows the client across games for up to four simulated hours; --campaign
    // until the leader starts Nightmare, for up to fifty, printing where the time went.
    const std::string_view mode = argc == 2 ? std::string_view(argv[1]) : std::string_view{};
    const bool act1 = mode == "--act1";
    const bool to_nightmare = mode == "--campaign";
    const bool campaign = act1 || to_nightmare;
    const int limit = to_nightmare ? 4500000 : act1 ? 360000 : extended ? 18000 : 3000;
    const auto reached = [&] {
        return act1 ? world.level->id == areas::kLutGholein : world.lead().character.header.active_difficulty() >= 1;
    };
    std::array<int, 256> area_ticks{};
    constexpr int ticks_a_minute = int(60000 / kTickMs);
    int last_area = -1;
    int restarts = 0;
    int ticks_run = 0;
    for (int tick = 0; tick < limit; ++tick, now += kTickMs) {
        if (campaign && reached()) break;
        ticks_run = tick;
        ++area_ticks[std::size_t(std::clamp(world.level->id, 0, 255))];
        auto decision = brains.front().tick_party(world);
        const bool leaving = decision.action != d2d::autopilot::ClientAction::none;
        if ((extended || campaign) && (tick % 1500 == 0 || leaving || last_area != world.level->id)) {
            std::printf("Tick %d level %d area %d objective %s\n", tick, int(world.lead().character.stats.get(d2d::d2s::kLevel)),
                        world.level->id, decision.status.objective.c_str());
            std::fflush(stdout);
        }
        last_area = world.level->id;
        if (leaving) {
            if (!campaign) break;
            const int playing = world.lead().character.header.active_difficulty();
            int difficulty = playing;
            if (decision.action == d2d::autopilot::ClientAction::next_difficulty) ++difficulty;
            else if (decision.action == d2d::autopilot::ClientAction::previous_difficulty) --difficulty;
            else assert(decision.action == d2d::autopilot::ClientAction::save_and_restart);
            // World::enter drops the other players. Save all five before replacing the world.
            // The client saves followers in the game they leave; World::join moves them to the leader's.
            std::vector<Character> saved;
            saved.reserve(world.players.size());
            for (const auto& member : world.players) {
                world.act_as(*member);
                saved.push_back(d2d::autopilot::rejoining_member(world, member.get() == &world.lead() ? difficulty : playing));
            }
            world.act_as(world.lead());
            set_map_seed(*data, seed, difficulty);
            data->game_seed = std::uint32_t(seed + restarts + 1);   // ClientSession::enter's, the same each run here
            world.enter(saved.front());
            brains.front().new_game();
            for (std::size_t slot = 1; slot < saved.size(); ++slot) {
                world.join(saved[slot]).offline_follower = true;
                brains[slot] = d2d::autopilot::Brain{};   // OfflineParty::join gives each follower a fresh brain.
            }
            ++restarts;
            continue;
        }
        std::vector<Order> orders;
        for (auto& command : decision.commands) orders.push_back({ world.lead().id, std::move(command) });
        for (std::size_t slot = 1; slot < brains.size(); ++slot) {
            brains[slot].assist(world, *world.players[slot], orders);
            assert(world.actor == &world.lead());
        }
        const int previous = world.level->id;
        for (const auto& order : orders) {
            const auto* player = world.player_by_id(order.player);
            assert(player);
            if (const auto* move = std::get_if<cmd::Move>(&order.command); player != &world.lead() && move && move->fresh)
                for (const auto& warp : world.level->warps) assert(!World::warp_clicked(warp, move->x, move->y));
            if (const auto* use = std::get_if<cmd::UseItem>(&order.command))
                for (const auto& item : player->character.items)
                    if (item.id == use->item && item.code == "vps") ++drinks;
        }
        world.tick(orders, now + kTickMs, now);
        if (previous == areas::kBloodMoor && world.level->id == areas::kDenOfEvil) ++den_entries;
    }
    std::printf("Den entries %d, backpack stamina drinks %d\n", den_entries, drinks);
    if (extended) assert(den_entries == 1);
    if (campaign) {
        std::printf("Final area %d difficulty %d after %d restarts and %d minutes\n", world.level->id,
                    world.lead().character.header.active_difficulty(), restarts, ticks_run / ticks_a_minute);
        std::array<int, 256> order{};
        for (std::size_t index = 0; index < order.size(); ++index) order[index] = int(index);
        std::ranges::sort(order, [&](int left, int right) { return area_ticks[std::size_t(left)] > area_ticks[std::size_t(right)]; });
        for (std::size_t rank = 0; rank < 12 && area_ticks[std::size_t(order[rank])] > 0; ++rank)
            std::printf("Area %d: %d minutes\n", order[rank], area_ticks[std::size_t(order[rank])] / ticks_a_minute);
        std::fflush(stdout);
        if (!reached() || world.players.size() != brains.size()) return 1;
    }
    for (const auto& player : world.players)
        std::printf("%s exp %lld at %.1f %.1f\n", player->character.name.c_str(), static_cast<long long>(player->character.stats.get(d2d::d2s::kExp)),
                    double(player->player.x), double(player->player.y));
    std::fflush(stdout);
    for (const auto& player : world.players) {
        assert(player->character.stats.get(d2d::d2s::kExp) > 0);
        assert(player->character.stats.get(d2d::d2s::kLevel) >= 2);
        assert(player->character.stats.get(d2d::d2s::kStatPts) == 0);
    }
    if (campaign) return 0;
    const int previous_mode = world.lead().pmode;
    world.lead().pmode = kModeDD;
    assert(d2d::autopilot::waiting_for_rescue(world));
    world.become_ghost(world.lead());
    d2d::autopilot::Brain stranded;
    stranded.set_enabled(true);
    for (int tick = 0; tick < 750; ++tick) {
        world.lead().body->raisers = tick == 500 ? 1 : 0;
        const auto waiting = stranded.tick_party(world);
        assert(waiting.action == d2d::autopilot::ClientAction::none && waiting.commands.empty());
    }
    for (int tick = 0; tick < 500; ++tick) {
        const auto waiting = stranded.tick_party(world);
        assert(waiting.action == d2d::autopilot::ClientAction::none);
    }
    const auto timeout = stranded.tick_party(world);
    assert(timeout.action == d2d::autopilot::ClientAction::save_and_restart);
    world.lead().body.reset();
    world.lead().ghost = false;
    world.lead().pmode = previous_mode;
    world.join(make(5, "Rowan"));
    world.join(make(6, "Vex"));
    world.join(make(1, "Ember"));
    assert(world.players.size() == 8);
    auto& fallen = *world.players.back();
    world.act_as(fallen);
    world.become_ghost(fallen);
    world.act_as(world.lead());
    // A distant follower must not reserve the body before getting into range.
    auto& distant = *world.players[1];
    const auto original_x = distant.player.x;
    const auto original_y = distant.player.y;
    const int original_mode = distant.pmode;
    assert(fallen.body);
    distant.player.x = fallen.body->x + World::kRaiseReach + 1.f;
    distant.player.y = fallen.body->y;
    distant.pmode = -1;
    d2d::autopilot::Brain approaching;
    std::vector<Order> approach;
    approaching.assist(world, distant, approach);
    for (const auto& order : approach) {
        const auto* use = std::get_if<cmd::UseSkill>(&order.command);
        assert(!use || use->skill != kResurrectSkill);
    }
    distant.player.x = original_x;
    distant.player.y = original_y;
    distant.pmode = original_mode;
    world.fight.monsters.clear();             // with some about no follower is raised yet (test_party_rescue.cpp)
    std::array<d2d::autopilot::Brain, 8> defenders;
    std::vector<Order> rescue;
    for (std::size_t slot = 1; slot < defenders.size(); ++slot)
        defenders[slot].assist(world, *world.players[slot], rescue);
    int raisers = 0;
    for (const auto& order : rescue) {
        if (const auto* use = std::get_if<cmd::UseSkill>(&order.command); use && use->skill == kResurrectSkill) {
            assert(order.player != fallen.id && use->unit == fallen.id);
            const auto* chosen = world.player_by_id(order.player);
            assert(chosen && chosen->pmode < 0);
            ++raisers;
        }
    }
    assert(raisers == 1 && world.actor == &world.lead());
    for (const auto& order : rescue) {
        const auto* use = std::get_if<cmd::UseSkill>(&order.command);
        if (!use || use->skill != kResurrectSkill) continue;
        auto* rescuer = world.player_by_id(order.player);
        assert(rescuer && fallen.body);
        world.act_as(*rescuer);
        world.apply(order.command, now);
        assert(rescuer->raising == fallen.id);
        world.act_as(world.lead());
        rescuer->player.x = fallen.body->x;
        rescuer->player.y = fallen.body->y;
        for (int frame = 0; frame < 260 && fallen.ghost; ++frame) {
            std::vector<Order> channel;
            for (std::size_t slot = 1; slot < defenders.size(); ++slot)
                defenders[slot].assist(world, *world.players[slot], channel);
            for (const auto& action : channel) assert(action.player != rescuer->id);
            world.raise_step(0.04f, now += kTickMs);
            if (fallen.body && fallen.body->raisers > 0) assert(d2d::autopilot::waiting_for_rescue(world));
        }
        assert(!fallen.ghost && !fallen.body && rescuer->raising < 0);
        assert(!d2d::autopilot::waiting_for_rescue(world));
    }
    // A leader's portal must invalidate every local attack, even mid-swing.
    world.fight.monsters.emplace_back();
    for (auto& member : world.players) {
        member->attack_mon = int(world.fight.monsters.size()) - 1;
        member->merc_target = member->attack_mon;
    }
    const auto* destination = data->level(world.level->id == 1 ? 2 : 1);
    assert(destination);
    world.fight.enter(destination);
    for (const auto& member : world.players) assert(member->attack_mon == -1 && member->merc_target == -1);
    // Separate shopping trip with money for both heroes. The progression
    // run above always uses the initial purse from the character tables.
    World trip(&*data, -1, -1);
    trip.enter(make(1, "Runner"));
    trip.join(make(3, "Guard")).offline_follower = true;
    for (auto& member : trip.players) member->character.stats.values[d2d::d2s::kGold] = 500;
    d2d::autopilot::Brain runner, guard;
    runner.set_enabled(true);
    const auto step = [&] {
        auto decision = runner.tick(d2d::autopilot::snapshot_from(trip));
        std::vector<Order> orders;
        for (auto& command : decision.commands) orders.push_back({ trip.lead().id, std::move(command) });
        guard.assist(trip, *trip.players.back(), orders);
        trip.tick(orders, now + kTickMs, now);
        now += kTickMs;
    };
    for (int tick = 0; tick < 2000 && in_town(trip.level); ++tick) step();
    assert(!in_town(trip.level));
    for (auto& member : trip.players) {
        const auto count = std::ranges::count(member->character.items, "vps", &d2d::d2s::Item::code);
        assert(count == 3);
        assert(member->character.stats.get(d2d::d2s::kGold) < 500);
        member->character.stats.values[d2d::d2s::kStamina] = 0;
    }
    // It comes back once they stop walking, which is when the leader's in range of something.
    const auto rested = [&] {
        return std::ranges::all_of(trip.players, [](const auto& member) { return member->character.stats.get(d2d::d2s::kStamina) > 0; });
    };
    // The follower fights beside the leader or further out, so his rest comes later than the leader's.
    for (int tick = 0; tick < 400 && !rested(); ++tick) step();
    for (const auto& member : trip.players) {
        assert(std::ranges::count(member->character.items, "vps", &d2d::d2s::Item::code) == 2);
        assert(member->character.stats.get(d2d::d2s::kStamina) > 0);
        assert(member->stamina_pot.until > now || std::ranges::any_of(member->potion_states, [&](const auto& state) {
            return state.state == "staminapot" && state.until > now;
        }));
    }
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_offline_party: %s\n", error.what());
    return 1;
}
