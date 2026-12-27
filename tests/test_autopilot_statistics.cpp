// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <farm_stats.hpp>

#include <cassert>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>

int main() try {
    using namespace d2d::autopilot;
    namespace files = std::filesystem;
    const auto folder = files::temp_directory_path() / ("d2d-farms-" + std::to_string(std::random_device{}()));
    const auto path = folder / "stats.cfg";
    FarmStats stats;
    stats.open("Lyra", path);
    Status status;
    status.mode = Mode::farming;
    status.runs = 20;
    status.deaths = 3;
    status.chickens = 1;
    assert(stats.session().per_hour(500) == 0);
    stats.begin(status, 0, 10);
    stats.gold(50);
    stats.finish(status, 20, 1000);
    assert(stats.session().active_ms == 0 && stats.session().gold == 0);
    status.enabled = true;
    stats.begin(status, 0, 10);
    stats.gold(60);
    stats.pickup("Galen", 7, "cap");
    stats.pickup("Lyra", 5, "cap");
    stats.pickup("Lyra", 2, "r25");
    stats.pickup("Lyra", 2, "r26");
    stats.pickup("Lyra", 2, "r33");
    stats.pickup("Lyra", 6, "rin");
    const auto source = stats.active_target();
    stats.finish(status, 110, 1000);
    status.paused = true;
    stats.begin(status, 0, 110);
    stats.finish(status, 310, 5000);
    assert(stats.session().active_ms == 1000 && stats.session().experience == 100);
    status.paused = false;
    stats.begin(status, 0, 310);
    ++status.deaths;
    ++status.chickens;
    stats.new_game();
    stats.finish(status, 10, 1000);
    assert(stats.session().runs == 0 && stats.session().fastest_ms == 0);
    assert(stats.session().deaths == 1 && stats.session().chickens == 1);
    stats.begin(status, 0, 10);
    ++status.runs;
    stats.new_game();
    stats.finish(status, 10, 500);
    stats.begin(status, 0, 10);
    ++status.runs;
    stats.finish(status, 10, 1500);
    const auto& totals = stats.session();
    assert(totals.runs == 2 && totals.completed_ms == 2000 && totals.fastest_ms == 500);
    assert(totals.active_ms == 4000 && totals.per_hour(totals.gold) == 54000);
    assert(totals.uniques == 1 && totals.sets == 1 && totals.high_runes == 2);
    assert(stats.finders().at("Galen").uniques == 1);
    status.farm_target = "mephisto";
    stats.begin(status, 2, 50);
    stats.ring(source, "Lyra", 3.f);
    stats.ring(stats.active_target(), "Lyra", 6.f);
    stats.finish(status, 15, 40);
    assert(totals.rings == 2 && totals.three == 2 && totals.four == 1 && totals.five == 1 && totals.six == 1);
    assert(stats.targets().at("0.countess").rings == 1 && stats.targets().at("2.mephisto").experience == -35);
    stats.save();
    assert(!stats.save_failed());
    stats.open("Galen", path);
    assert(stats.session().runs == 0 && stats.lifetime().runs == 0 && stats.targets().empty());
    stats.begin(status, 1, 10);
    stats.finish(status, 13, 60000);
    stats.open("Lyra", path);
    assert(stats.lifetime().runs == 2 && stats.lifetime().experience == 65 && stats.lifetime().fastest_ms == 500);
    assert(stats.targets().size() == 2 && stats.session().runs == 0 && stats.finders().empty());
    stats.open("Galen", path);
    assert(stats.lifetime().active_ms == 60000);
    const bool removed = files::remove(path);
    const bool empty = files::remove(folder);
    assert(removed && empty);
    std::puts("autopilot statistics: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_statistics: %s\n", error.what());
    return 1;
}
