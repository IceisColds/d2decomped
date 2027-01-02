// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// An offline party's hero is tireless (World::Player::offline_follower, d2d's own):
// running outside town doesn't drain their stamina, so a leader with more of
// it doesn't leave them walking behind. A player who isn't runs dry as in
// game.exe (World::stamina_frame: at 0 the run is a walk).

#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <world.hpp>

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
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
    auto& hero = world.join(make(3, "Galen"));
    hero.offline_follower = true;
    const auto* moor = data->level(d2d::rules::level_ids::kBloodMoor);
    assert(moor);
    // An open straight stretch to run along: 10 cells east of the start with nothing in the way.
    constexpr float kStretch = 10.f;
    const auto open = [&](float from_x, float from_y) {
        for (float step = 0; step <= kStretch + 1.f; step += 0.25f)
            for (const float aside : { -1.f, 0.f, 1.f })
                if (moor->unit_blocked(from_x + step, from_y + aside)) return false;
        return true;
    };
    float start_x = -1, start_y = -1;
    for (int cell_y = 2; cell_y < moor->ds1.height() - 2 && start_x < 0; ++cell_y)
        for (int cell_x = 2; cell_x < moor->ds1.width() - 14 && start_x < 0; ++cell_x)
            if (open(float(cell_x) + 0.5f, float(cell_y) + 0.5f)) { start_x = float(cell_x) + 0.5f; start_y = float(cell_y) + 0.5f; }
    assert(start_x >= 0 && "no open stretch in the Blood Moor");
    world.act_as(world.lead());
    world.arrive(moor, start_x, start_y, "test");
    assert(world.level == moor && !in_town(world.level));
    for (const auto& player : world.players) {
        player->player.x = player->target_x = player->player.goal_x = start_x;
        player->player.walking = false;
        player->player.path.clear();
    }

    constexpr std::int64_t kLittle = 40 * 256;   // a few frames of running
    for (const auto& player : world.players) player->character.stats.values[d2d::d2s::kStamina] = kLittle;
    std::uint32_t now = 60 * kTickMs;
    for (int tick = 0; tick < 150; ++tick, now += kTickMs) {
        std::vector<Order> orders;
        if (tick % 25 == 0) {   // up and down the stretch, each on their own line
            float row = start_y - 1.f;
            for (const auto& player : world.players) {
                player->player.y = row;
                orders.push_back({ player->id, cmd::Run{ true } });
                orders.push_back({ player->id, cmd::Move{ tick % 50 == 0 ? start_x + kStretch : start_x, row, true } });
                row += 1.f;
            }
        }
        world.tick(orders, now + kTickMs, now);
    }
    const auto lead_stamina = world.lead().character.stats.get(d2d::d2s::kStamina);
    const auto hero_stamina = hero.character.stats.get(d2d::d2s::kStamina);
    std::printf("stamina after running: leader %lld, party hero %lld (started %lld)\n",
                static_cast<long long>(lead_stamina), static_cast<long long>(hero_stamina), static_cast<long long>(kLittle));
    assert(lead_stamina < kLittle);     // the leader's runs drained it
    assert(hero_stamina >= kLittle);    // the hero's didn't
    std::printf("party_stamina: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "party_stamina: %s\n", error.what());
    return 1;
}
