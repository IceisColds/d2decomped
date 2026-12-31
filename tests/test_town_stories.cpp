// SPDX-License-Identifier: GPL-3.0-or-later
// test-links:
// test-includes: apps/d2d components/d2s
// test-sources: apps/d2d/autopilot/bonds.cpp apps/d2d/autopilot/journey.cpp apps/d2d/autopilot/memories.cpp apps/d2d/autopilot/memory_talk.cpp apps/d2d/autopilot/town_stories.cpp
#include "autopilot/town_stories.hpp"

#include <array>
#include <cassert>
#include <cstdio>
#include <exception>
#include <iterator>
#include <set>
#include <string>
#include <string_view>

namespace {
using namespace d2d::client;
using namespace d2d::client::living;

struct Slot {
    int player;
    const char* name;
};

constexpr std::array<Slot, 3> kParty{{ { 8, "Nox" }, { 1, "Galen" }, { 3, "Rurik" } }};

struct Visit {
    Town town;
    Stories stories;
    Journey journal;
    CareerHero leader{ "Lyra", 1, true, false };

    Visit() {
        journal.open({}, leader, 2, 78);
        town.enabled = true;
        town.walks = { { 1 }, { 8 } };
    }
    const Exchange& next() {
        ++town.exchange;
        return stories.choose(town, kParty, journal, 2);
    }
};

void voices() {
    Visit visit;
    std::array<Slot, std::size(kVoices)> slots{};
    visit.town.walks.clear();
    for (std::size_t i = 0; i < std::size(kVoices); ++i) {
        slots[i] = { int(i + 10), kVoices[i].name.data() };
        visit.town.walks.push_back({ slots[i].player });
    }
    std::set<std::string_view> lines;
    for (std::size_t i = 0; i < std::size(kVoices) * 3; ++i) {
        ++visit.town.exchange;
        const auto& story = visit.stories.choose(visit.town, slots, visit.journal, 2);
        assert(story.first == slots[i % std::size(slots)].player && story.first != story.second);
        assert(!story.opening.empty() && !story.reply.empty());
        assert(story.opening.size() <= 36 && story.reply.size() <= 36);
        lines.insert(story.opening);
    }
    assert(lines.size() == 24);
}

void memories() {
    Visit visit;
    visit.journal.open({}, { "Rurik", 4, true, false }, 2, 78);
    const std::array<Slot, 2> slots{{ { 1, "Lyra" }, { 8, "Nox" } }};
    Bonds book;
    for (int i = 0; i < 5; ++i) {
        book.start({}, "Rurik", false);
        book.tick();
        for (const auto& slot : slots) book.bind(slot.player, slot.name);
        book.channel(1, 8);
        book.revived(8);
        book.finish({}, {});
    }
    book.start({}, "Rurik", false);
    ++visit.town.exchange;
    const auto& story = visit.stories.choose(visit.town, slots, visit.journal, 2, &book);
    assert(story.first == 1 && story.second == 8);
    assert(story.opening == "One of us nearly stayed down." && story.reply == "I've got your back.");
    ++visit.town.exchange;
    const auto& idle = visit.stories.choose(visit.town, slots, visit.journal, 2, &book);
    assert(idle.first == 8 && idle.second == 1 && idle.reply != "I've got your back.");
}

void attribution() {
    Visit visit;
    auto& journal = visit.journal;
    journal.note(Chapter::finds, "Pit", "Rune / Nox found Vex");
    journal.note(Chapter::finds, "Pit", "Unique / Noxx found a ring");
    journal.note(Chapter::finds, "Pit", "Set / Galen found ");
    journal.note(Chapter::moments, "Rurik", "PB  36 kills");
    journal.open({}, visit.leader, 1, 78);
    journal.note(Chapter::moments, "Galen", "Led damage  750");
    journal.open({}, visit.leader, 2, 78);
    const auto& story = visit.next();
    assert(story.first == 8 && story.second == 1 && story.opening.find("rune") != std::string::npos);
    assert(story.words(8, 0) == story.opening && story.words(1, 0).empty());
    journal.note(Chapter::moments, "Galen", "PB  19 kills");
    const auto& same = visit.stories.choose(visit.town, kParty, journal, 2);
    assert(same.first == 8 && same.words(1, kLine) == kVoices[0].find);
    assert(same.words(8, kLine).empty() && same.words(1, -1).empty() && same.words(1, 2 * kLine).empty());
    const auto& best = visit.next();
    assert(best.first == 1 && best.reply == kVoices[2].feat);
    for (int i = 0; i < 5; ++i) {
        const auto& idle = visit.next();
        assert(idle.reply != kVoices[0].find && idle.reply != kVoices[2].feat);
    }
    assert(journal.count(Chapter::all) == 6);
    journal.open({}, { "Other", 2, true, false }, 2, 78);
    journal.note(Chapter::finds, "Pit", "Set / Galen found a helm");
    const auto& other = visit.next();
    assert(other.first == 1 && other.reply == kVoices[2].find);
}

void history() {
    Visit visit;
    auto& journal = visit.journal;
    journal.tick({ .boss = 0, .id = 12, .before = 100, .maximum = 100, .credited = true }, 40);
    const auto& boss = visit.next();
    assert(boss.opening.find("Andariel") != std::string::npos && boss.reply == kVoices[2].victory);
    journal.survival(10, "Pit", 80, 100);
    journal.survival(10, "Pit", 15, 100);
    journal.survival(10, "Pit", 60, 100);
    const auto& rescue = visit.next();
    assert(rescue.opening.find("leader") != std::string::npos);
    journal.note(Chapter::setbacks, "Pit", "Death");
    const auto& pause = visit.next();
    assert(pause.reply == kVoices[2].reply[0]);
    visit.next();
    const auto& death = visit.next();
    assert(death.opening.find("fell") != std::string::npos);
    visit.town.walks.pop_back();
    const auto& alone = visit.next();
    assert(alone.first == -1 && alone.second == -1 && alone.opening.empty());
}
}  // namespace

int main() try {
    voices();
    memories();
    attribution();
    history();
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
