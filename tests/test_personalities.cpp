// SPDX-License-Identifier: GPL-3.0-or-later
// test-links:
// test-includes: apps/d2d components/d2s
// test-sources: apps/d2d/autopilot/bonds.cpp apps/d2d/autopilot/journey.cpp apps/d2d/autopilot/memories.cpp apps/d2d/autopilot/memory_talk.cpp apps/d2d/autopilot/town_stories.cpp
#include "autopilot/town_stories.hpp"

#include <array>
#include <cassert>
#include <cstdio>
#include <exception>
#include <set>
#include <string>
#include <string_view>
#include <utility>

namespace {
using namespace d2d::client;
using namespace d2d::client::living;

struct Party {
    Stories stories;
    Bonds bonds;

    Party() { start(100); }
    void start(std::uint32_t now) {
        stories.begin(now);
        stories.bind(1, "Lyra");
        stories.bind(2, "Nox");
        stories.bind(3, "Rurik");
    }
    Exchange show(std::uint32_t now, bool busy = false) { return stories.show(now, busy, bonds); }
    void expect(int id, Reaction event, std::uint32_t now = 100, std::size_t turn = 0) {
        const auto line = show(now);
        assert(line.first == id && line.second == -1);
        const std::string_view name = id == 1 ? "Lyra" : id == 2 ? "Nox" : "Rurik";
        assert(line.opening == Stories::phrase(name, event, turn, nullptr));
    }
};

void catalogue() {
    for (const auto& voice : kVoices) {
        for (std::size_t index = 0; index < std::size_t(Reaction::count); ++index) {
            const auto event = Reaction(index);
            std::set<std::string> variants;
            for (int mode = 0; mode < 4; ++mode) {
                Bond link;
                link.friendship = mode & 1 ? 25 : 0;
                link.rivalry = mode & 2 ? 10 : 0;
                std::set<std::string> lines;
                for (std::size_t turn = 0; turn < 3; ++turn) {
                    auto text = Stories::phrase(voice.name, event, turn, &link);
                    assert(!text.empty() && text.size() <= 36);
                    // A nickname doesn't repeat the line's own last word ("little spark, spark!").
                    if (const auto comma = text.rfind(", "); comma != std::string::npos && mode) {
                        const auto nick = text.substr(comma + 2, text.size() - comma - 3);
                        assert(!text.substr(0, comma).ends_with(nick));
                    }
                    if (!turn) variants.insert(text);
                    lines.insert(std::move(text));
                }
                assert(lines.size() == 3);
            }
            if (event == Reaction::saved || event == Reaction::rescue || event == Reaction::taking || event == Reaction::losing)
                assert(variants.size() == 4);
        }
    }
}

void events() {
    Party party;
    auto& stories = party.stories;
    stories.rescue(2, 1);
    party.expect(1, Reaction::saved);
    party.start(20100);
    stories.rescue(2, 1);
    party.expect(2, Reaction::rescue, 20100);
    party.start(40100);
    stories.status(3, false, 10, 100, true);
    stories.status(3, false, 49, 100, true);
    assert(party.show(40100).first == -1);
    stories.status(3, false, 50, 100, true);
    stories.finish(false, {});
    party.expect(3, Reaction::escape, 40100);
    party.start(60100);
    stories.finish(true, {});
    party.expect(3, Reaction::home, 60100);
    party.start(80100);
    stories.victory(1);
    party.expect(1, Reaction::boss, 80100);
    party.start(100100);
    stories.found("Nox", Reaction::unique);
    party.expect(2, Reaction::unique, 100100);
    party.start(120100);
    stories.finish(false, "Lyra");
    stories.finish(false, "Nox");
    party.expect(2, Reaction::taking, 120100);
    party.start(140100);
    stories.finish(false, "Lyra");
    party.expect(2, Reaction::losing, 140100);
    party.start(160100);
    stories.found("Lyra", Reaction::set);
    party.expect(1, Reaction::set, 160100);
    party.start(180100);
    stories.found("Rurik", Reaction::rune);
    party.expect(3, Reaction::rune, 180100);
}

void deaths() {
    Party party;
    for (int i = 0; i < 3; ++i) {
        const auto now = 100U + unsigned(i) * 20000U;
        party.start(now);
        party.stories.status(3, false, 100, 100, true);
        party.stories.status(3, true, 0, 100, true);
        party.stories.status(3, true, 0, 100, true);
        party.stories.finish(false, {});
        if (i == 0) party.expect(2, Reaction::death);
        if (i == 1) assert(party.show(now).first == -1);
        if (i == 2) party.expect(2, Reaction::third, now);
    }
    party.start(60100);
    party.stories.finish(true, {});
    party.expect(2, Reaction::home, 60100);
}

void limits() {
    Party party;
    auto& stories = party.stories;
    stories.found("Lyra", Reaction::unique);
    party.expect(1, Reaction::unique);
    party.expect(1, Reaction::unique, 3099);
    assert(party.show(3100).first == -1);
    party.start(16100);
    stories.victory(3);
    assert(party.show(20099).first == -1);
    party.expect(3, Reaction::boss, 20100);
    party.start(116100);
    stories.found("Lyra", Reaction::unique);
    assert(party.show(120099).first == -1);
    party.expect(1, Reaction::unique, 120100, 1);
    stories.restart();
    assert(party.show(120101).first == -1);
    party.start(130000);
    stories.victory(3);
    assert(party.show(130001, true).first == -1);
    assert(party.show(134001).first == -1);
    stories.toggle();
    stories.found("Nox", Reaction::unique);
    assert(party.show(134002).first == -1);
    stories.restart();
    assert(!stories.overhead);
    stories.toggle();
    party.start(145000);
    stories.found("Nox", Reaction::unique);
    party.expect(2, Reaction::unique, 145000, 1);
    assert(party.show(145001, true).first == -1);
    assert(party.show(145002).first == -1);
}

void town_memory() {
    Party party;
    auto& book = party.bonds;
    for (int i = 0; i < 25; ++i) {
        book.start({}, "Rurik", false);
        book.tick();
        book.bind(1, "Lyra");
        book.bind(2, "Nox");
        book.channel(2, 1);
        const int helper = book.revived(1);
        assert(helper == 2);
        book.finish("Lyra", "Nox");
    }
    book.start({}, "Rurik", false);
    party.stories.rescue(2, 1);
    struct Slot { int player; const char* name; };
    const std::array<Slot, 2> slots{{ { 1, "Lyra" }, { 2, "Nox" } }};
    Town town;
    town.walks = { { 1 }, { 2 } };
    ++town.exchange;
    Journey journal;
    journal.open({}, { "Rurik", 4, true, false }, 2, 78);
    const auto& pair = party.stories.choose(town, slots, journal, 2, &book);
    assert(pair.first == 1 && pair.second == 2 && pair.opening == "I'm up. Thank you, old rival.");
    assert(pair.reply == "Rise. Wrong grave, dear pest.");
    assert(party.show(101).first == -1);
    book.tick();
    book.bind(1, "Lyra");
    book.bind(2, "Nox");
    book.bind(3, "Rurik");
    book.channel(2, 1);
    book.channel(3, 1);
    const int unclear = book.revived(1);
    assert(unclear == -1);
}

void silence() {
    Party party;
    auto& stories = party.stories;
    stories.rescue(-1, 1);
    stories.rescue(1, 99);
    stories.found("Noxx", Reaction::unique);
    stories.victory(8);
    stories.finish(false, "Other");
    stories.finish(false, "Lyra");
    assert(party.show(100).first == -1);
    stories.found("Nox", Reaction::unique);
    stories.caption("Nox found Vex");
    assert(party.show(101).first == -1);
    stories.finish(false, "Nox");
    const auto waiting = stories.show(101, false, party.bonds, true);
    assert(waiting.first == -1);
    stories.caption("Nox passed Lyra in damage");
    assert(party.show(102).first == -1);
    stories.status(2, false, 9, 100, true);
    stories.status(2, false, 60, 100, true);
    stories.caption("Nox back from 9% life");
    assert(party.show(103).first == -1);
    stories.victory(1);
    stories.restart();
    assert(party.show(104).first == -1);
}
}  // namespace

int main() try {
    catalogue();
    events();
    deaths();
    limits();
    silence();
    town_memory();
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
