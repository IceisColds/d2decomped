// SPDX-License-Identifier: GPL-3.0-or-later
// test-links:
// test-includes: apps/d2d components/game
// test-sources: apps/d2d/autopilot/party_meter.cpp
#include "autopilot/party_meter.hpp"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>

int main() try {
    using d2d::client::autopilot_ui::PartyMeter;
    using d2d::game::HitSource;
    using d2d::game::ongoing_loss;
    using d2d::game::ongoing_owner;
    static_assert(ongoing_owner(true, 1, false, 2) == 1);
    static_assert(ongoing_owner(false, 1, true, 2) == 2);
    static_assert(ongoing_owner(true, 1, true, 2) == -1);
    static_assert(ongoing_owner(true, 2, true, 2) == 2);
    static_assert(ongoing_owner(false, 1, false, 1) == -1);
    static_assert(ongoing_loss(384, 3) == 384);
    static_assert(ongoing_loss(0, 1) == 0);
    static_assert(ongoing_loss(300, -1) == 0);
    static_assert(ongoing_loss(300, 1) == 256);

    PartyMeter meter;
    assert(meter.read("Lyra").total() == 0);
    meter.step();
    meter.hit("Lyra", HitSource::player, 25600);
    meter.hit("Lyra", HitSource::hireling, 12800);
    meter.hit("Nox", HitSource::pet, 6400);
    meter.hit("Nox", HitSource::ongoing, 6400);
    meter.hit("Nox", HitSource::unknown, 256);
    meter.unknown(512);
    meter.hit("Lyra", HitSource::player, -100);
    meter.totals("Lyra").raising += 0.5;
    ++meter.totals("Nox").kills;
    assert(meter.read("Lyra").total() == 38400 && meter.read("Lyra").dps == 3750);
    assert(meter.read("Nox").pets == 6400 && meter.read("Nox").ongoing == 6400);
    assert(meter.read("Nox").total() == 12800 && meter.unassigned() == 768);
    for (int i = 1; i < 125; ++i) meter.step();
    assert(meter.read("Lyra").dps == 30 && meter.read("Nox").dps == 10);
    meter.step();
    assert(meter.read("Lyra").dps == 0 && meter.read("Nox").dps == 0);
    meter.hit("Nox", HitSource::player, 1280);
    assert(meter.read("Nox").dps == 1 && meter.read("Nox").kills == 1);
    assert(meter.read("Lyra").raising == 0.5);
    meter = {};
    assert(meter.unassigned() == 0 && meter.read("Nox").total() == 0);
    meter.begin("Lyra", 2);
    meter.step();
    meter.hit("Lyra", HitSource::player, 256);
    meter.hit("Nox", HitSource::pet, 512);
    meter.unknown(257);
    meter.totals("Nox").raising = 1.25;
    for (int i = 0; i < 125; ++i) meter.step();
    meter.hit("Lyra", HitSource::hireling, 256);
    meter.begin("Lyra", 2);
    const auto& last = meter.last();
    assert(last.ticks == 126 && last.difficulty == 2 && last.unassigned == 257);
    assert(last.results.size() == 2 && last.results.front().name == "Lyra");
    assert(last.results.back().raising == 1.25 && last.results.front().damage == 512);
    assert(last.results.front().burst == 256 && last.results.front().when == 1);
    assert(!last.results.front().burst_best && !last.results.front().damage_best);
    assert(meter.read("Lyra").total() == 0 && meter.unassigned() == 0);
    meter.step();
    meter.hit("Lyra", HitSource::player, 256);
    meter.hit("Lyra", HitSource::ongoing, 512);
    ++meter.totals("Lyra").kills;
    meter.finish();
    meter.finish();
    assert(last.ticks == 1 && last.results.size() == 1 && last.results.front().burst == 768);
    assert(last.results.front().burst_best && last.results.front().damage_best && last.results.front().kills_best);
    meter.begin("Lyra", 1);
    meter.step();
    meter.hit("Lyra", HitSource::player, 1024);
    meter.begin("Lyra", 2);
    assert(!last.results.front().damage_best && last.difficulty == 1);
    meter.step();
    meter.hit("Lyra", HitSource::player, 768);
    meter.finish();
    assert(!last.results.front().damage_best && !last.results.front().burst_best);
    meter.begin("Nox", 2);
    assert(last.results.empty() && !last.ticks);
    meter.step();
    meter.unknown(512);
    meter.finish();
    assert(last.results.empty() && last.unassigned == 512);
    const auto folder = std::filesystem::temp_directory_path() /
                        ("d2d-hall-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!std::filesystem::create_directory(folder)) return 1;
    const auto file = folder / "hall.txt";
    PartyMeter hall;
    hall.begin("Lyra", 2, file);
    for (int i = 0; i < 2; ++i) {
        hall.step();
        hall.hit("Lyra", HitSource::player, 512);
        hall.hit("Nox", HitSource::pet, 257);
        hall.totals("Nox").kills = 3;
        hall.totals("Nox").raising = 0.75;
        const auto moments = hall.finish();
        assert(moments.size() == 1 && moments.front().hero == "Lyra");
        assert(moments.front().detail == (i ? "Led damage  2  /  2 straight" : "Led damage  2"));
        const auto repeated = hall.finish();
        assert(repeated.empty());
        hall.begin("Lyra", 2, file);
    }
    assert(hall.saved() && hall.career("Lyra").streak == 2);
    PartyMeter loaded;
    loaded.begin("Nox", 2, file);
    const auto first = loaded.career("Lyra");
    assert(first.games == 2 && first.best_damage == 512 && first.damage == 1024);
    assert(first.damage_wins == 2 && first.burst_wins == 2 && first.longest == 2);
    const auto second = loaded.career("Nox");
    assert(second.kill_wins == 2 && second.kills == 6 && second.best_kills == 3);
    assert(second.support_wins == 2 && second.damage == 514 && !second.streak);
    loaded.step();
    loaded.hit("Lyra", HitSource::player, 768);
    const auto personal = loaded.finish();
    assert(personal.size() == 1 && personal.front().hero == "Lyra");
    assert(personal.front().detail == "PB  3 dmg  3 in 5s");
    assert(loaded.last().results.front().damage_best && loaded.career("Lyra").streak == 2);
    assert(loaded.career("Lyra").damage_wins == 2 && loaded.career("Lyra").games == 3);
    loaded.step();
    loaded.hit("Nox", HitSource::pet, 512);
    loaded.hit("Lyra", HitSource::player, 512);
    const auto tied = loaded.finish();
    assert(tied.size() == 1 && tied.front().hero == "Nox" && tied.front().detail.starts_with("PB"));
    assert(!loaded.career("Lyra").streak && loaded.career("Lyra").longest == 2);
    assert(loaded.career("Lyra").damage_wins == 2 && !loaded.career("Nox").damage_wins);
    loaded.begin("Nox", 1, file);
    assert(!loaded.career("Lyra").games);
    loaded.step();
    loaded.hit("Lyra", HitSource::player, 256);
    loaded.finish();
    PartyMeter again;
    again.begin("Nox", 2, file);
    assert(again.career("Lyra").games == 4 && again.career("Lyra").best_damage == 768);
    const std::string broken = "party-hall-v1\nhero 2 Lyra 4";
    std::ofstream(file, std::ios::binary) << broken;
    PartyMeter damaged;
    damaged.begin("Nox", 2, file);
    damaged.step();
    damaged.hit("Lyra", HitSource::player, 256);
    damaged.finish();
    assert(!damaged.saved() && damaged.career("Lyra").games == 1);
    assert(std::filesystem::file_size(file) == broken.size());
    if (!std::filesystem::remove(file) || !std::filesystem::remove(folder)) return 1;
    PartyMeter live;
    const auto sample = [&](bool available = true) {
        for (int i = 0; i < 25; ++i) live.step();
        return live.headline(available);
    };
    live.begin("Lyra", 2);
    live.hit("Lyra", HitSource::player, 2560);
    live.hit("Nox", HitSource::pet, 1280);
    auto caption = sample();
    assert(caption.empty());  // First game sets the baseline.
    live.hit("Nox", HitSource::player, 1280);
    caption = sample();
    assert(caption.empty());  // Tied.
    live.hit("Nox", HitSource::hireling, 256);
    caption = sample();
    assert(caption == "Nox passed Lyra in damage");
    caption = live.headline(true);
    assert(caption.empty());
    live.totals("Nox").kills = 2;
    live.begin("Lyra", 2);
    live.hit("Nox", HitSource::pet, 2816);
    caption = sample();
    assert(caption.empty());  // Matching the previous best is not a record.
    live.totals("Nox").kills = 3;
    caption = sample();
    assert(caption == "Nox - best kills 3");
    ++live.totals("Nox").kills;
    caption = sample();
    assert(caption.empty());
    for (int i = 0; i < 4; ++i) caption = sample();
    live.hit("Nox", HitSource::ongoing, 256);
    caption = sample();
    assert(caption == "Nox - best damage 12");
    live.hit("Nox", HitSource::pet, 3072);
    caption = sample();
    assert(caption == "Nox - best 5s burst 13");
    live.hit("Lyra", HitSource::player, 128);
    live.begin("Lyra", 2);
    caption = sample(false);
    assert(caption.empty());
    caption = sample();
    assert(caption == "Nox won 2 straight on damage");
    caption = sample();
    assert(caption.empty());
    live.hit("Lyra", HitSource::player, 256);
    live.hit("Nox", HitSource::pet, 512);
    caption = sample();
    live.hit("Lyra", HitSource::player, 512);
    caption = sample(false);
    assert(caption.empty());
    caption = sample();
    assert(caption.empty());  // A busy caption does not leave a stale overtake.
    live.hit("Nox", HitSource::pet, 1024);
    live.begin("Lyra", 1);
    caption = sample();
    assert(caption.empty());  // Streaks cannot cross difficulties.
    std::puts("test_party_meter: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
