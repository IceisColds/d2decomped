// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Town shopping must open a vendor once, keep the window up while it
// buys, close it once, then leave. The first playtest opened and closed
// Akara's store every tick.
#include <autopilot.hpp>
#include <d2s_items.hpp>
#include <monster_ids.hpp>
#include <protocol.hpp>

#include <cassert>
#include <cstdio>
#include <exception>
#include <utility>
#include <variant>

namespace {

using namespace d2d::autopilot;

Snapshot town_snap(int level, int potions) {
    Snapshot snap;
    snap.character_class = 3;
    snap.level = level;
    snap.difficulty = level >= 90 ? 2 : 0;
    snap.act = 0;
    snap.level_id = 1;
    snap.in_town = true;
    snap.life = 100;
    snap.max_life = 100;
    snap.mana = 40;
    snap.max_mana = 40;
    snap.gold = level >= 90 ? 900000 : 100;
    snap.npcs.push_back({ 0, d2d::rules::monster_ids::kAkara, 0, 0, 10.f, 10.f, false });
    snap.npcs.push_back({ 1, d2d::rules::monster_ids::kCharsi, 0, 0, 12.f, 10.f, false });
    for (int index = 0; index < potions; ++index) {
        ItemView potion;
        potion.code = "hp1";
        potion.location = d2d::d2s::item_location::kBelt;
        potion.slot = index % 4;
        snap.items.push_back(std::move(potion));
    }
    return snap;
}

int count_kind(const Decision& decision, auto pred) {
    int count = 0;
    for (const auto& command : decision.commands)
        if (pred(command)) ++count;
    return count;
}

bool is_open(const d2d::game::Command& command) {
    return std::holds_alternative<d2d::game::cmd::OpenTrade>(command);
}
bool is_close(const d2d::game::Command& command) {
    return std::holds_alternative<d2d::game::cmd::CloseTrade>(command);
}
bool is_buy(const d2d::game::Command& command) {
    return std::holds_alternative<d2d::game::cmd::Buy>(command);
}

}  // namespace

int main() try {
    // Level 90 Paladin, empty belt, Hell Act 1 town: shop opens once and
    // stays open while potions are bought. It must not close and reopen.
    {
        Brain brain;
        brain.set_enabled(true);
        auto snap = town_snap(90, 0);
        int opens = 0, closes = 0, buys = 0;
        auto first = brain.tick(snap);
        opens += count_kind(first, is_open);
        closes += count_kind(first, is_close);
        assert(opens == 1);
        assert(closes == 0);

        snap.store_open = true;
        snap.store_npc = 0;
        snap.store.push_back({ 50, "hp1" });
        snap.store.push_back({ 51, "mp1" });
        snap.store.push_back({ 52, "tbk" });
        snap.store.push_back({ 53, "ibk" });
        for (int tick = 0; tick < 30 && closes == 0; ++tick) {
            auto step = brain.tick(snap);
            opens += count_kind(step, is_open);
            closes += count_kind(step, is_close);
            buys += count_kind(step, is_buy);
            if (count_kind(step, is_buy) > 0) {
                ItemView bought;
                bought.location = d2d::d2s::item_location::kBelt;
                if (potion_count(snap, true) < 8) bought.code = "hp1";
                else if (potion_count(snap, false) < 6) bought.code = "mp1";
                else if (!town_has_code(snap, "tbk")) bought.code = "tbk";
                else bought.code = "ibk";
                if (bought.code == "tbk" || bought.code == "ibk")
                    bought.location = d2d::d2s::item_location::kStored;
                snap.items.push_back(std::move(bought));
            }
            if (closes > 0) {
                snap.store_open = false;
                snap.store.clear();
            }
            assert(opens == 1);
            assert(closes <= 1);
        }
        assert(buys >= 1);
        assert(closes == 1);

        int leave_opens = 0;
        for (int tick = 0; tick < 8; ++tick) {
            auto leave = brain.tick(snap);
            leave_opens += count_kind(leave, is_open);
        }
        assert(leave_opens == 0);
    }

    // Fresh level 1 with a stocked belt: no vendor window at all.
    {
        Brain brain;
        brain.set_enabled(true);
        auto snap = town_snap(1, 8);
        ItemView mana;
        mana.code = "mp1";
        mana.location = d2d::d2s::item_location::kBelt;
        for (int index = 0; index < 4; ++index) {
            ItemView copy = mana;
            snap.items.push_back(std::move(copy));
        }
        ItemView portal;
        portal.code = "tbk";
        snap.items.push_back(std::move(portal));
        ItemView identify;
        identify.code = "ibk";
        snap.items.push_back(std::move(identify));
        int opens = 0;
        for (int tick = 0; tick < 6; ++tick)
            opens += count_kind(brain.tick(snap), is_open);
        assert(opens == 0);
    }

    // Store never opens: one OpenTrade, then the visit gives up and leaves.
    {
        Brain brain;
        brain.set_enabled(true);
        auto snap = town_snap(5, 0);
        int opens = 0;
        for (int tick = 0; tick < 16; ++tick)
            opens += count_kind(brain.tick(snap), is_open);
        assert(opens == 1);
    }

    // Buys that add nothing (full bags, empty stock): close once, do not reopen.
    {
        Brain brain;
        brain.set_enabled(true);
        auto snap = town_snap(90, 0);
        auto first = brain.tick(snap);
        assert(count_kind(first, is_open) == 1);
        snap.store_open = true;
        snap.store.push_back({ 50, "hp1" });
        int opens = 1, closes = 0;
        for (int tick = 0; tick < 10; ++tick) {
            auto step = brain.tick(snap);
            opens += count_kind(step, is_open);
            closes += count_kind(step, is_close);
            if (closes > 0) {
                snap.store_open = false;
                snap.store.clear();
            }
        }
        assert(opens == 1);
        assert(closes == 1);
        for (int tick = 0; tick < 8; ++tick)
            assert(count_kind(brain.tick(snap), is_open) == 0);
    }

    {   // Starting penniless must not lock out the first funded shopping visit.
        TownMemory town;
        Status status;
        Decision first, second;
        auto snap = town_snap(1, 0);
        snap.gold = 0;
        static_cast<void>(tick_town(town, snap, status, first));
        reset_town(town);
        snap.gold = 1000;
        static_cast<void>(tick_town(town, snap, status, second));
        assert(town.gear_gold == 400);
    }
    {   // A new visit, a new game's too, starts over but for what's left to spend on gear.
        TownMemory town;
        town.gear_gold = 1234;
        town.gambles = 3;
        town.vendor = 2;
        reset_town(town);
        assert(town.vendor == 0 && town.gear_gold == 1234);
        const auto snap = town_snap(90, 0);
        Status status;
        Decision decision;
        const bool done = tick_town(town, snap, status, decision);
        assert(!done && town.gear_gold == 1234 && town.gambles == 3);
        // Brain expires the half-hour allowance by marking it uninitialized.
        town.gear_gold = -1;
        reset_town(town);
        Decision renewed;
        const bool finished = tick_town(town, snap, status, renewed);
        assert(!finished && town.gear_gold == snap.gold * 2 / 5 && town.gambles == 0);
    }

    std::printf("autopilot town: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_town: %s\n", error.what());
    return 1;
}
