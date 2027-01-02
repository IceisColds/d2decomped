// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// An offline party hero who fell behind finds the way back round what's in
// the way (Brain::assist's follow). The leader stands still; the hero starts
// within the party's leash, out of a straight line's reach of the leader,
// where the path round is well over the straight distance. They must be back
// beside the leader within 15 seconds. So must a ghost, whose mode stays the
// dead one: left behind a wall it held the whole party on its screen.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <ds1.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <route.hpp>
#include <world.hpp>

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <optional>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

namespace {

struct Start { float x, y, straight, around; };

struct Pair { float leader_x, leader_y; Start hero; };

// A leader's spot round (centre_x, centre_y) and a hero's within the leash of
// it with no clear line between them, whose way round is longest against the
// straight line (and at least 1.6 times it).
std::optional<Pair> behind_something(const Level& level, float centre_x, float centre_y) {
    std::optional<Pair> best;
    d2d::autopilot::PathFinder finder;
    int paths = 0;
    for (int leader_across = -30; leader_across <= 30 && paths < 400; leader_across += 3) {
        for (int leader_down = -30; leader_down <= 30 && paths < 400; leader_down += 3) {
            const float leader_x = centre_x + float(leader_across), leader_y = centre_y + float(leader_down);
            if (level.unit_blocked(leader_x, leader_y)) continue;
            for (int across = -7; across <= 7; ++across) {
                for (int down = -7; down <= 7; ++down) {
                    if (std::abs(float(across - down)) * 80 > 560 || std::abs(float(across + down)) * 40 > 340) continue;
                    const float straight = std::hypot(float(across), float(down));
                    const float start_x = leader_x + float(across), start_y = leader_y + float(down);
                    if (straight < 3.5f || level.unit_blocked(start_x, start_y)) continue;
                    if (d2d::autopilot::clear_line(level, start_x, start_y, leader_x, leader_y, d2d::autopilot::kWalkMask)) continue;
                    ++paths;
                    const auto path = finder.to_spot(level, start_x, start_y, leader_x, leader_y, 1.5f);
                    if (!path.reached || path.points.empty()) continue;
                    float around = 0, from_x = start_x, from_y = start_y;
                    for (const auto& [point_x, point_y] : path.points) {
                        around += std::hypot(point_x - from_x, point_y - from_y);
                        from_x = point_x;
                        from_y = point_y;
                    }
                    if (around < straight * 1.6f) continue;
                    if (!best || around / straight > best->hero.around / best->hero.straight)
                        best = Pair{ leader_x, leader_y, Start{ start_x, start_y, straight, around } };
                }
            }
        }
    }
    return best;
}

// A wall on the old map blocks the straight line. A path starting at
// the boundary would miss it and send the follower into the wall.
void across_border() {
    Level gate{}, cloister{};
    gate.id = d2d::rules::level_ids::kMonasteryGate;
    cloister.id = d2d::rules::level_ids::kOuterCloister;
    gate.ds1 = d2d::ds1::Map(10, 10, 1, 1);
    cloister.ds1 = d2d::ds1::Map(10, 10, 1, 1);
    gate.walk.resize(50 * 50);
    cloister.walk.resize(50 * 50);
    gate.nearby.push_back({ &cloister, 10, 0 });
    cloister.nearby.push_back({ &gate, -10, 0 });
    for (int row = 0; row < 32; ++row) gate.walk[std::size_t(row * 50 + 35)] = 1;
    d2d::autopilot::PathFinder finder;
    const auto path = finder.to_spot(cloister, -5.5f, 4.5f, 2.5f, 4.5f, 0.5f);
    assert(path.reached && !path.points.empty());
    float last_x = -5.5f, last_y = 4.5f;
    for (const auto& [spot_x, spot_y] : path.points) {
        assert(std::hypot(spot_x - last_x, spot_y - last_y) < 0.3f);
        assert(!cloister.unit_blocked(spot_x, spot_y));
        last_x = spot_x;
        last_y = spot_y;
    }
    assert(std::hypot(last_x - 2.5f, last_y - 4.5f) <= 0.51f);
}

}  // namespace

int main() try {
    across_border();
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) { std::printf("SKIP: no d2data.mpq\n"); return D2D_TEST_SKIPPED; }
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
    world.enter(make(6, "Leader"));
    auto& member = world.join(make(3, "Galen"));
    auto& leader = world.lead();
    const auto found = behind_something(*world.level, leader.player.x, leader.player.y);
    assert(found && "no spot behind an obstacle near the leader");
    const auto& start = found->hero;
    std::printf("level %d: hero %.1f cells away in a straight line, %.1f round\n", world.level->id, double(start.straight), double(start.around));
    const auto place = [](World::Player& player, float spot_x, float spot_y) {
        player.player.x = spot_x;
        player.player.y = spot_y;
        player.player.walking = false;
        player.player.path.clear();
        player.target_x = player.player.goal_x = spot_x;
        player.target_y = player.player.goal_y = spot_y;
    };
    std::uint32_t now = 60 * kTickMs;
    constexpr int kLimit = 15 * 25;   // ticks: 15 seconds
    // A town raises its ghosts: the same map, taken for the moor.
    Level field = *world.level;
    for (const bool ghost : { false, true }) {
        if (ghost) {
            field.id = d2d::rules::level_ids::kBloodMoor;
            world.level = &field;
            world.fight.enter(&field);
            world.fight.monsters.clear();
        }
        place(leader, found->leader_x, found->leader_y);
        place(member, start.x, start.y);
        if (ghost) {
            world.become_ghost(member);
            member.pmode = kModeDD;
        }
        d2d::autopilot::Brain brain;
        int back = -1;
        for (int tick = 0; tick < 4 * kLimit; ++tick, now += kTickMs) {
            if (std::hypot(member.player.x - leader.player.x, member.player.y - leader.player.y) <= 3.f) { back = tick; break; }
            std::vector<Order> orders;
            brain.assist(world, member, orders);
            assert(world.actor == &world.lead());
            world.tick(orders, now + kTickMs, now);
        }
        std::printf("%s back beside the leader after %d ticks (limit %d); now %.1f cells away\n", ghost ? "a ghost" : "a hero", back, kLimit,
                    double(std::hypot(member.player.x - leader.player.x, member.player.y - leader.player.y)));
        assert(back >= 0 && back <= kLimit);
        assert(member.ghost == ghost);
    }
    std::printf("party_follow: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "party_follow: %s\n", error.what());
    return 1;
}
