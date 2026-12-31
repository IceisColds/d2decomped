// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: d2s
// test-includes: apps/d2d components/game
// test-sources: apps/d2d/autopilot/bonds.cpp apps/d2d/autopilot/camp_journal.cpp apps/d2d/autopilot/journey.cpp apps/d2d/autopilot/memories.cpp apps/d2d/autopilot/memory_talk.cpp apps/d2d/autopilot/town_stories.cpp
#include "autopilot/bonds.hpp"
#include "autopilot/camp.hpp"
#include "autopilot/camp_journal.hpp"
#include "autopilot/memories.hpp"
#include "autopilot/town_stories.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
namespace files = std::filesystem;
using namespace d2d::client;
using namespace d2d::client::living;

const std::string kLeader = "Lady \xC3\x89toile";
const std::string kItem = "A \"star\" of \xC3\xA9tincelles";

void start(Memories& book, const files::path& path, const std::string& leader = kLeader, bool hard = false) {
    book.start(path, leader, hard, 2);
    book.bind(1, leader);
    book.bind(2, "Nox");
    book.bind(3, "Vex");
    book.bind(4, "Kira");
    book.bind(5, "Rowan");
    book.bind(6, "Ember");
}

std::string bytes(const files::path& path) {
    std::ifstream input(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
}

void records(const files::path& path) {
    Memories book;
    Bonds bonds;
    start(book, path);
    assert(!book.warning() && !files::exists(path));
    const std::array<Witness, 7> group{{ { kLeader, 80, true }, { "Nox", 71, true }, { "Kira", 70, false },
        { "Stranger", 98, true }, { "Vex", 73, true }, { "Rowan", 77, true }, { "Ember", 72, true } }};
    std::ofstream(path.string() + ".tmp") << "interrupted";
    book.win(4, group, 20000);
    assert(!book.warning() && files::exists(path));
    const auto first = bytes(path);
    auto changed = group;
    changed[1].level = 92;
    book.win(4, changed, 20001);
    assert(first == bytes(path));
    Memories early;
    start(early, path);
    const auto& win = early.read("Nox").wins[14];
    assert(win.day == 20000 && win.level == 71);
    assert(win.company[0] == kLeader && win.company[1] == "Vex" && win.company[2] == "Rowan");
    assert(!early.read("Kira").completed() && !early.read("Stranger").completed());
    assert(early.read("Ember").completed());
    for (int boss = 0; boss < 4; ++boss) book.win(boss, group, 20002);
    book.revive(1, 2, 20001);
    book.revive(3, 2, 20001);
    book.revive(3, 2, 20002);
    book.revive(-1, 2, 20002);
    book.revive(2, 2, 20002);
    book.revive(77, 3, 20002);
    assert(book.read("Nox").trusted() == "Vex" && book.read("Vex").trusted().empty());
    book.find("", 33, "Mystery", "Pit", 20001);
    book.find("Nox", 1, "Set", "Pit", 20001);
    book.find("Nox", 2, kItem, "Lost City", 20001);
    book.find("Nox", 2, "Other", "Pit", 20001);
    for (int rank : { 26, 33, 28 }) book.find("Nox", rank, "Rune", "Pit", 20001);
    book.find("Nox", 2, "Late", "Pit", 20001);
    book.finish(bonds, 2, 20002);
    assert(!book.read("Nox").darkest);
    for (int count : { 3, 6, 4 }) {
        start(book, path);
        book.finish(bonds, count, 20000 + count);
        book.finish(bonds, 9, 20200);
    }
    start(book, path, "Other");
    assert(!book.read("Nox").completed());
    book.finish(bonds, 8, 20001);
    start(book, path, kLeader, true);
    assert(!book.read("Nox").darkest);
    book.finish(bonds, 7, 20001);
    Memories again;
    start(again, path);
    const auto& row = again.read("Nox");
    assert(row.completed() && row.darkest == 20006 && row.deaths == 6);
    assert(row.ties.at("Vex").saved == 2 && row.ties.at(kLeader).saved == 1);
    assert(row.finds.size() == 5 && row.finds[0].rank == 33 && row.finds[1].rank == 28 && row.finds[2].rank == 26);
    assert(row.finds[3].item == kItem && row.finds[4].item == "Other" && row.finds[3].area == "Lost City");
    start(again, path, "Other");
    assert(again.read("Nox").deaths == 8);
    start(again, path, kLeader, true);
    assert(again.read("Nox").deaths == 7);
}

void survival(const files::path& path) {
    Memories book;
    Stories stories;
    Bonds bonds;
    start(book, path);
    const auto sample = [&](int life, bool dead, std::string_view area) {
        stories.begin(100);
        stories.bind(2, "Nox");
        stories.status(2, dead, life, 100, true, &book, area);
        stories.finish(false, {});
    };
    sample(10, false, "Pit");
    sample(2, false, "River");
    sample(49, false, "Bridge");
    assert(!book.read("Nox").escaped);
    sample(50, false, "Bridge");
    sample(1, false, "Tower");
    sample(0, true, "Tower");
    sample(0, true, "Tower");
    sample(100, false, "Tower");
    sample(8, false, "Tower");
    sample(80, false, "Tower");
    assert(stories.party_deaths() == 1);
    book.finish(bonds, stories.party_deaths(), 20000);
    stories.restart();
    assert(stories.party_deaths() == 0);
    Memories again;
    start(again, path);
    const auto& row = again.read("Nox");
    assert(row.lowest == 2 && row.area == "River" && row.difficulty == 2);
}

void stages(const files::path& path) {
    Bonds bonds;
    Memories book;
    for (int game = 1; game <= 101; ++game) {
        bonds.start({}, "Lyra", false);
        start(book, path, "Lyra");
        for (int i = 0; i < 1350; ++i) {
            bonds.tick();
            bonds.bind(2, "Nox");
            bonds.bind(3, "Vex");
            bonds.life(2, 2, 80, 100);
            bonds.life(3, 2, 90, 100);
            bonds.end_tick();
        }
        bonds.channel(2, 3);
        const int helper = bonds.revived(3);
        assert(helper == 2);
        book.before(bonds);
        bonds.finish("Vex", "Nox");
        book.finish(bonds, 0, 20000 + game);
    }
    Memories loaded;
    start(loaded, path, "Lyra");
    const std::array expected{ 20005, 20025, 20100, 20010 };
    assert(loaded.read("Vex").ties.at("Nox").dates == expected);
    assert(loaded.read("Nox").ties.at("Vex").dates == expected);
    Memories no_history;
    start(no_history, {}, "Lyra");
    no_history.before(bonds);
    no_history.finish(bonds, 0, 20200);
    assert(no_history.read("Vex").ties.empty());
}

void protection(const files::path& path) {
    Bonds bonds;
    for (const auto& text : std::vector<std::string>{ "", "party-memories-v2\n", "party-memories-v1\nhero x",
                                                     std::string(2097153, 'x') }) {
        std::ofstream(path, std::ios::binary) << text;
        Memories book;
        start(book, path);
        assert(book.warning());
        book.finish(bonds, 8, 20000);
        assert(book.read("Nox").deaths == 8 && bytes(path) == text);
    }
}

void chat() {
    Memories book;
    start(book, {});
    book.find("Nox", 26, "Rune", "Pit", 20000);
    book.escape(3, 2, "Pit", 19980);
    book.revive(2, 3, 19990);
    const std::array<std::string_view, 2> pair{ "Nox", "Vex" };
    const std::array<std::string_view, 2> absent{ "Kira", "Vex" };
    for (int i = 0; i < 4; ++i) {
        const auto quiet = book.talk(pair, 20001, true);
        assert(quiet.kind == MemoryKind::count);
    }
    const auto fresh = book.talk(pair, 20001, false);
    assert(fresh.kind == MemoryKind::count);
    const auto old = book.talk(pair, 20001, true);
    assert(old.kind == MemoryKind::escape && old.speaker == "Vex" && old.listener == "Nox");
    for (int i = 0; i < 6; ++i) {
        const auto missing = book.talk(absent, 20001, true);
        assert(missing.kind == MemoryKind::count);
    }
    const auto rescue = book.talk(pair, 20001, true);
    assert(rescue.kind == MemoryKind::rescue && rescue.speaker == "Vex" && rescue.listener == "Nox");
    start(book, {});
    for (int i = 1; i <= 12; ++i) {
        const auto line = book.talk(pair, 20001, true);
        assert(line.kind == (i == 5 ? MemoryKind::discovery : MemoryKind::count));
    }
    for (const auto& voice : kVoices) {
        for (std::size_t i = 0; i < std::size_t(MemoryKind::count); ++i) {
            for (std::size_t part = 0; part < 3; ++part) {
                const auto words = Stories::memory_line(voice.name, MemoryKind(i), part);
                assert(!words.empty() && words.size() <= 36);
                std::istringstream input{ std::string(words) };
                std::string word, previous;
                while (input >> word) {
                    std::erase_if(word, [](char letter) { return !std::isalpha(static_cast<unsigned char>(letter)); });
                    for (auto& letter : word) letter = char(std::tolower(static_cast<unsigned char>(letter)));
                    assert(word != previous);
                    previous = std::move(word);
                }
            }
        }
    }
}

void conversation() {
    Memories book;
    start(book, {});
    book.revive(2, 3, 19000);
    Stories stories;
    Journey journal;
    Town town;
    town.walks = { { 2 }, { 3 } };
    struct Slot { int player; const char* name; };
    const std::array<Slot, 2> slots{{ { 2, "Nox" }, { 3, "Vex" } }};
    Bonds bonds;
    journal.open({}, { "Lyra", 1, true, false }, 2, 78);
    for (int i = 1; i <= 12; ++i) {
        ++town.exchange;
        if (i == 5) {
            stories.begin(100);
            stories.bind(2, "Nox");
            stories.bind(3, "Vex");
            stories.victory(2);
        }
        const auto& words = stories.choose(town, slots, journal, 2, &bonds, &book);
        const bool memory = words.reply == Stories::memory_line("Nox", MemoryKind::rescue, 2);
        assert(memory == (i == 6));
        if (memory) {
            assert(words.first == 3 && words.second == 2 && words.opening.size() <= 36);
            assert(words.opening.starts_with("Nox! "));
        }
        if (i == 5) assert(words.opening == Stories::phrase("Nox", Reaction::boss, 0, nullptr));
        if (i == 7) stories.restart();
    }
}

void pages() {
    camp::Journal journal;
    journal.select({}, {});
    assert(journal.lines.size() == 1 && journal.lines.front().text == "Their story starts here.");
    LifeStory story;
    for (auto& win : story.wins) win = { 20000, 70, { "Nox", "Vex", "Kira" } };
    journal.select(story, { .best_damage = 256, .best_kills = 123, .burst = 256 });
    assert(journal.pages() > 1 && journal.lines.at(1).text == "Defeated Hell Baal");
    assert(journal.lines.at(2).text == "Hell completed" && std::ranges::any_of(journal.lines, [](const auto& line) { return line.text == "Best 5 seconds   1"; }));
    LifeStory finder;
    finder.finds = { { 20000, 33, "Zod", "Pit" }, { 20000, 32, "Cham", "Pit" }, { 20000, 31, "Jah", "Pit" }, { 20000, 30, "Ber", "Pit" }, { 20000, 29, "Sur", "Pit" } };
    journal.select(finder, {});
    const auto last = std::ranges::find(journal.lines, "Sur", &camp::Journal::Line::text);
    assert(last != journal.lines.end() && std::size_t(last - journal.lines.begin()) % camp::Journal::kRows == 0);
    for (int width : { 640, 800 }) {
        const int height = width == 640 ? 480 : 600;
        const camp::Layout layout(width, height);
        assert(layout.gear(1).x + 348 <= width && layout.top + 193 + int(camp::Journal::kRows) * 19 < layout.older().y);
        assert(layout.older().y + layout.older().height <= height);
    }
}
}  // namespace

int main() try {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto folder = files::temp_directory_path() / ("d2-memories-" + std::to_string(stamp));
    if (!files::create_directory(folder)) throw std::runtime_error("cannot create test directory");
    records(folder / "records");
    survival(folder / "survival");
    stages(folder / "stages");
    protection(folder / "protection");
    chat();
    conversation();
    pages();
    files::remove_all(folder);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
