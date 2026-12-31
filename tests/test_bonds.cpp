// SPDX-License-Identifier: GPL-3.0-or-later
// test-links:
// test-includes: apps/d2d components/d2s components/game
// test-sources: apps/d2d/autopilot/bonds.cpp apps/d2d/autopilot/journey.cpp apps/d2d/autopilot/party_meter.cpp
#include "autopilot/bonds.hpp"
#include "autopilot/party_meter.hpp"
#include "autopilot/town_stories.hpp"

#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace {
namespace files = std::filesystem;
using namespace d2d::client;
using namespace d2d::client::living;

void roster(Bonds& book) {
    book.tick();
    book.bind(1, "Lyra");
    book.bind(2, "Nox");
    book.bind(3, "Galen");
}

void pulse(Bonds& book, int first, int second, int area = 2) {
    roster(book);
    book.life(1, 2, first, 100);
    book.life(2, area, second, 100);
    book.life(3, 2, 100, 100);
    book.end_tick();
}

void counts(const files::path& path) {
    Bonds book;
    book.start(path, "Lyra", false);
    assert(!book.warning() && !book.lookup("Lyra", "Nox"));
    roster(book);
    book.channel(1, 2);
    book.tick();   // interrupted before the next tick's completion
    roster(book);
    book.revived(2);
    book.channel(99, 2);
    book.channel(1, 99);
    book.channel(1, 1);
    book.revived(1);
    book.channel(1, 2);
    book.channel(1, 2);
    book.revived(2);
    book.revived(2);
    book.hit(1, 600 * 256, 123);
    book.hit(1, 500 * 256, 123);
    book.hit(2, 1000 * 256, 123);
    book.hit(-1, 50000, 123);
    book.hit(3, 5, 124);
    book.kill(2, 123);
    book.kill(2, 123);
    book.kill(88, 124);
    for (int i = 0; i < 10; ++i) {
        book.kill(1, -1);
        book.kill(2, -1);
    }
    pulse(book, 80, 90);
    pulse(book, 10, 25);
    pulse(book, 50, 49);
    pulse(book, 60, 50);
    pulse(book, 75, 90);
    pulse(book, 20, 20);
    pulse(book, 0, 70);
    pulse(book, 60, 60);
    pulse(book, 10, 10);
    pulse(book, 80, 80, 3);
    pulse(book, 80, 80);
    book.finish("Nox", "Lyra");
    book.finish("Lyra", "Nox");
    const auto* link = book.lookup("Nox", "Lyra");
    assert(link && link == book.lookup("Lyra", "Nox"));
    assert(link->raises == 1 && link->escapes == 1 && link->bosses == 1);
    assert(link->kills == 1 && link->damage == 1 && link->leads == 1);
    assert(link->friendship == 1 && link->rivalry == 1);
    assert(!book.lookup("Lyra", "Galen") && !book.lookup("Galen", "Nox"));
    assert(!book.warning());
    const auto best = book.strongest("Nox", false);
    assert(best.first == "Lyra" && best.second == link);
    assert(book.strongest("Nox", true).second == link);
}

void restart(const files::path& path) {
    Bonds book;
    book.start(path, "Lyra", false);
    const auto* saved = book.lookup("Nox", "Lyra");
    assert(saved && saved->raises == 1 && saved->leads == 1);
    roster(book);
    book.channel(3, 2);
    book.revived(2);
    // The outgoing game ends halfway through the client's tick loop.
    book.finish("Unknown", "Nox");
    book.start(path, "Lyra", false);
    roster(book);
    book.revived(2);
    book.finish({}, {});
    const auto* pair = book.lookup("Nox", "Galen");
    assert(pair && pair->raises == 1 && !pair->rivalry);
    book.start(path, "Lyra", true);
    assert(!book.lookup("Galen", "Nox"));
    roster(book);
    book.channel(2, 3);
    book.revived(3);
    book.finish({}, {});
    book.start(path, "Other", false);
    assert(!book.lookup("Galen", "Nox"));
    book.tick();
    book.bind(1, "Other");
    book.bind(2, "Nox");
    book.bind(3, "Galen");
    book.finish("Galen", "Nox");
    Bonds again;
    again.start(path, "Other", false);
    const auto* rivals = again.lookup("Galen", "Nox");
    assert(rivals && rivals->leads == 1 && !rivals->raises);
    again.start(path, "Lyra", true);
    const auto* hard = again.lookup("Galen", "Nox");
    assert(hard && hard->raises == 1 && !hard->rivalry);
    again.start(path, "Lyra", false);
    assert(again.lookup("Lyra", "Nox"));
    again.cancel();
    again.finish("Nox", "Galen");
    assert(!again.active());
}

void stages() {
    Bonds book;
    for (int game = 1; game <= 100; ++game) {
        book.start({}, "Lyra", false);
        roster(book);
        for (int i = 0; i < 6; ++i) {
            book.channel(2, 3);
            book.revived(3);
        }
        book.finish("Nox", "Galen");
        const auto* link = book.lookup("Galen", "Nox");
        assert(link && link->friendship == game && link->rivalry == game && link->raises == game * 6);
        assert(link->stage() == (game < 5 ? "Strangers" : game < 25 ? "Companions" : "Friends"));
        assert(link->rivals() == (game >= 10));
        for (std::size_t turn = 0; turn < 4; ++turn) {
            const auto lines = reminisce(*link, 2, 3, turn);
            assert(lines.opening.size() <= 36 && lines.reply.size() <= 36);
        }
    }
    book.start({}, "Lyra", false);
    for (int i = 0; i < 135000; ++i) pulse(book, 80, 90);
    book.finish({}, {});
    const auto* sworn = book.lookup("Nox", "Galen");
    assert(sworn && sworn->stage() == "Sworn");
    assert(reminisce(*sworn, 2, 3, 0).reply == "My life is bound to yours.");
}

void malformed(const files::path& path) {
    const std::string header = "party-bonds-v1\n";
    const std::string good = "pair \"Lyra\" 0 \"Galen\" \"Nox\" 1 0 0 1 0 0 0 0 0\n";
    const std::vector<std::string> bad{ "", "party-bonds-v2\nend\n", header + good, header + good + good + "end\n",
        header + good + "end\njunk", header + "pair \"Lyra\" 0 \"A\" \"B\" 1 0 100000001 1 0 0 0 0 0\nend\n",
        header + "pair \"Lyra\" 0 \"A\" \"B\" -1 0 0 0 0 0 0 0 0\nend\n", std::string(262145, 'z') };
    for (const auto& contents : bad) {
        std::ofstream(path, std::ios::binary) << contents;
        Bonds book;
        book.start(path, "Lyra", false);
        assert(book.warning() && !book.lookup("Galen", "Nox"));
        roster(book);
        book.finish("Galen", "Nox");
        std::ifstream input(path, std::ios::binary);
        const std::string result{ std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
        assert(contents == result);
    }
    std::ofstream(path) << header << "end\n";
    Bonds book;
    book.start(path, "Lyra", false);
    roster(book);
    std::ofstream(path) << "external change";
    book.finish("Nox", "Galen");
    assert(book.warning());
    std::ifstream input(path);
    std::string line;
    std::getline(input, line);
    assert(line == "external change");
}

// A crash while saving leaves its .tmp: the next game's save goes over it.
void leftover(const files::path& path) {
    files::remove(path);
    auto temporary = path;
    temporary += ".tmp";
    std::ofstream(temporary) << "half a";
    Bonds book;
    book.start(path, "Lyra", false);
    roster(book);
    book.finish("Nox", "Galen");
    assert(!book.warning() && !files::exists(temporary));
    Bonds again;
    again.start(path, "Lyra", false);
    assert(again.lookup("Nox", "Galen"));
}

void unknown() {
    Bonds book;
    book.start({}, "Lyra", false);
    roster(book);
    book.bind(4, "Nox");
    book.bind(5, "");
    book.channel(2, 3);
    book.channel(4, 3);
    book.channel(5, 3);
    book.revived(3);
    book.tick();  // All followers benched.
    book.channel(1, 3);
    book.revived(3);
    book.finish("Nox", "Galen");
    assert(!book.lookup("Nox", "Galen") && !book.lookup("Lyra", "Galen"));
    assert(!book.strongest("Galen", false).second);
}

void hall() {
    autopilot_ui::PartyMeter meter;
    meter.begin("Lyra", 1);
    meter.step();
    meter.totals("Nox").direct = 100;
    meter.totals("Galen").direct = 100;
    assert(meter.game_leader().empty());
    meter.totals("Galen").direct = 90;
    assert(meter.game_leader() == "Nox");
    meter.finish();
    assert(meter.damage_leader() == "Nox");
    meter.step();
    meter.totals("Galen").direct = 10;
    meter.finish();
    assert(meter.damage_leader().empty());
    meter.step();
    meter.totals("Galen").direct = 50;
    meter.finish();
    assert(meter.damage_leader() == "Galen");
}
}  // namespace

int main() try {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto folder = files::temp_directory_path() / ("d2-bonds-" + std::to_string(stamp));
    if (!files::create_directory(folder)) throw std::runtime_error("cannot create test directory");
    const auto path = folder / "party-relationships.txt";
    counts(path);
    restart(path);
    stages();
    malformed(path);
    leftover(path);
    unknown();
    hall();
    files::remove_all(folder);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
