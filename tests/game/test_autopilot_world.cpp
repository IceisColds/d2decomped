// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Headless World run: the brain issues native commands and the player
// moves or attacks. Needs the game data.
#include <autopilot.hpp>
#include <character.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <quests.hpp>
#include <quests_act4.hpp>
#include <quests_act5.hpp>
#include <vendor.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* mpq_dir = std::getenv("D2_MPQ_DIR");
    const char* home = std::getenv("HOME");
    const fs::path data_dir = mpq_dir ? fs::path(mpq_dir) : fs::path(home ? home : "") / "Workspace/private/diablo2";
    if (!fs::exists(data_dir / "d2data.mpq")) {
        std::printf("SKIP: no d2data.mpq in %s\n", data_dir.string().c_str());
        return D2D_TEST_SKIPPED;
    }
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    auto data = load_game_data(data_dir, patch ? fs::path(patch) : fs::path{}, 0x1234);
    assert(data);
    const auto* town = data->level(d2d::rules::level_ids::kRogueEncampment);
    const auto* moor = data->level(d2d::rules::level_ids::kBloodMoor);
    assert(town && moor);

    d2d::rules::Rng rng(11);
    auto made = new_character(*data, 3, "Pilot", false, true, rng);
    Character character;
    character.character_class = 3;
    character.name = "Pilot";
    character.header = made.header;
    character.stats = made.stats;
    character.items = made.items;
    character.panel = panel_stats(*data, character.header, character.items, character.stats);

    World world(&*data, -1, -1);
    world.enter(character);
    // A stripped Paladin needs the slots that EquipFromBag does not choose.
    {
        World empty(&*data, -1, -1);
        empty.enter(character);
        auto& hero = empty.lead();
        auto& items = hero.character.items;
        items.clear();
        namespace body = d2d::d2s::body_location;
        namespace place = d2d::d2s::item_location;
        int next_id = 500;
        const auto equip = [&](const char* code, int slot) {
            auto& item = items.emplace_back();
            item.id = ++next_id;
            item.code = code;
            item.identified = true;
            item.location = place::kStored;
            item.panel = d2d::d2s::item_panel::kInventory;
            const bool wanted = d2d::autopilot::improves(empty, item);
            assert(wanted);
            d2d::autopilot::Decision decision;
            const bool busy = d2d::autopilot::tidy_bags(d2d::autopilot::snapshot_from(empty), decision);
            assert(busy);
            for (const auto& command : decision.commands) empty.apply(command, 100);
            assert(!hero.held);
            const auto worn = std::ranges::find(items, next_id, &d2d::d2s::Item::id);
            assert(worn != items.end() && worn->location == place::kEquipped && worn->slot == slot);
        };
        equip("ssd", body::kRightArm);
        equip("buc", body::kLeftArm);
        equip("lbl", body::kBelt);
        equip("rin", body::kRightRing);
        equip("rin", body::kLeftRing);
        // Trade the weaker ring back into the bag, leaving the better one equipped.
        for (auto& worn : items)
            if (worn.slot == body::kRightRing) worn.props.push_back({ d2d::d2s::kMaxLife, 0, 50 });
        const int displaced = next_id;
        auto& ring = items.emplace_back();
        ring.code = "rin";
        ring.id = ++next_id;
        ring.identified = true;
        ring.location = place::kStored;
        ring.panel = d2d::d2s::item_panel::kInventory;
        ring.props.push_back({ d2d::d2s::kMaxLife, 0, 20 });
        d2d::autopilot::Decision swap;
        const bool busy = d2d::autopilot::tidy_bags(d2d::autopilot::snapshot_from(empty), swap);
        assert(busy);
        for (const auto& command : swap.commands) empty.apply(command, 100);
        const auto old = std::ranges::find(items, displaced, &d2d::d2s::Item::id);
        assert(!hero.held && old != items.end() && old->location == place::kStored);
        const auto chosen = std::ranges::find(items, next_id, &d2d::d2s::Item::id);
        assert(chosen != items.end() && chosen->location == place::kEquipped && chosen->slot == body::kLeftRing);
    }
    // A follower uses the same equipment planner, with the order addressed to
    // its own player. A bigger belt must leave the potions already in it alone.
    {
        World party(&*data, -1, -1);
        party.enter(character);
        auto ally = character;
        ally.header.name = ally.name = "Guard";
        auto& guard = party.join(ally);
        guard.offline_follower = true;
        const auto leader_count = party.lead().character.items.size();
        auto& items = guard.character.items;
        items.clear();
        namespace place = d2d::d2s::item_location;
        namespace body = d2d::d2s::body_location;
        const auto add = [&](int id, const char* code, int location, int column) {
            auto& item = items.emplace_back();
            item.id = id;
            item.code = code;
            item.identified = true;
            item.location = location;
            item.column = column;
            if (location == place::kStored) item.panel = d2d::d2s::item_panel::kInventory;
        };
        add(701, "hp1", place::kBelt, 0);
        add(702, "ssd", place::kStored, 0);
        add(703, "mbl", place::kStored, 2);
        add(704, "buc", place::kStored, 4);
        add(705, "rin", place::kStored, 6);
        add(706, "rin", place::kStored, 7);
        guard.character.stats.values[d2d::d2s::kStr] = 60;
        d2d::autopilot::Brain follower;
        for (int tick = 0; tick < 105; ++tick) {
            std::vector<Order> orders;
            follower.assist(party, guard, orders);
            assert(party.actor == &party.lead());
            for (const auto& order : orders) assert(order.player == guard.id);
            const auto now = std::uint32_t(tick + 60) * kTickMs;
            party.tick(orders, now + kTickMs, now);
        }
        const auto equipped = [&](int id, int slot) {
            const auto found = std::ranges::find(items, id, &d2d::d2s::Item::id);
            return found != items.end() && found->location == place::kEquipped && found->slot == slot;
        };
        assert(equipped(702, body::kRightArm) && equipped(703, body::kBelt));
        assert(equipped(704, body::kLeftArm));
        assert(equipped(705, body::kRightRing) && equipped(706, body::kLeftRing));
        const auto potion = std::ranges::find(items, 701, &d2d::d2s::Item::id);
        assert(potion != items.end() && potion->location == place::kBelt);
        assert(!guard.held && party.lead().character.items.size() == leader_count);
    }
    auto leveling = d2d::autopilot::snapshot_from(world);
    leveling.skill_points = 1;
    assert(d2d::autopilot::next_skill_index(leveling, false) == d2d::autopilot::class_skill_index(leveling, "Might"));
    assert(d2d::autopilot::next_skill_index(leveling, false) >= 0);
    // Manual plans direct unspent points even before the automatic switch.
    leveling.level = 18;
    const int early = d2d::autopilot::next_skill_index(leveling, false);
    const int late = d2d::autopilot::next_skill_index(leveling, true);
    assert(early >= 0 && late >= 0 && early != late);
    for (const auto build : { d2d::autopilot::Build::leveling, d2d::autopilot::Build::endgame }) {
        d2d::autopilot::Brain chosen;
        chosen.set_enabled(true);
        chosen.set_build(build);
        const auto turn = chosen.tick(leveling);
        assert(!turn.commands.empty());
        const auto* point = std::get_if<cmd::SkillPoint>(&turn.commands.front());
        assert(point && point->skill == (build == d2d::autopilot::Build::leveling ? early : late));
    }
    // A gamble needs the entire price above the reserve and inside the gear budget.
    {
        auto& hero = world.lead();
        hero.store.npc = 0;
        hero.store.gamble = true;
        auto& ring = hero.store.tabs.front().emplace_back();
        ring.code = "rin";
        ring.id = 1002;
        const int price = d2d::rules::gamble_price(data->rules, ring.code, 90);
        assert(price > 0);
        const auto check = [&](int spare, int budget, int attempts, bool expected) {
            hero.character.stats.values[d2d::d2s::kGoldBank] = 586000 + spare;
            auto snap = d2d::autopilot::snapshot_from(world);
            snap.level = 90;
            d2d::autopilot::TownMemory visit;
            visit.in_visit = visit.gambling = visit.healed = true;
            visit.gear_gold = budget;
            visit.gambles = attempts;
            d2d::autopilot::Status status;
            d2d::autopilot::Decision decision;
            const bool done = d2d::autopilot::tick_town(visit, snap, status, decision);
            assert(!done && decision.commands.size() == 1);
            assert(std::holds_alternative<cmd::Buy>(decision.commands.front()) == expected);
            assert(visit.gear_gold == budget - (expected ? price : 0));
        };
        check(price - 1, price, 0, false);
        check(price, price - 1, 0, false);
        check(price, price, 3, false);
        check(price, price, 2, true);
        hero.store = {};
        hero.character.stats.values[d2d::d2s::kGoldBank] = 0;
    }
    // A vendor can offer the same upgrade again after a sale. Buy one
    // piece per visit, then close so the bot can equip it before comparing.
    {
        auto& lead = world.lead();
        lead.character.stats.values[d2d::d2s::kGoldBank] = 100000;
        lead.store.npc = 0;
        auto& cap = lead.store.tabs.front().emplace_back();
        cap.code = "cap";
        cap.id = 1001;
        cap.identified = true;
        cap.quality = 2;
        cap.defense = 10;
        d2d::autopilot::TownMemory visit;
        d2d::autopilot::Status status;
        const auto shopping = d2d::autopilot::snapshot_from(world);
        for (int tick = 0; tick < 2; ++tick) {
            d2d::autopilot::Decision decision;
            const bool finished = d2d::autopilot::tick_town(visit, shopping, status, decision);
            assert(!finished && decision.commands.size() == 1);
            if (tick == 0) assert(std::holds_alternative<cmd::Buy>(decision.commands.front()));
            else assert(std::holds_alternative<cmd::CloseTrade>(decision.commands.front()));
        }
        lead.store = {};
        lead.character.stats.values[d2d::d2s::kGoldBank] = 0;
    }
    {
        auto& header = world.lead().character.header;
        const auto before = header.difficulty;
        header.difficulty = { 0, 0, 0x80 };
        d2d::rules::quest::set(header.quests[2], d2d::rules::EveQuest::kQuest, 0);
        const auto story = d2d::autopilot::next_errand(world, [](const auto&) { return false; });
        assert(story.kind == d2d::autopilot::Errand::Kind::finished);
        const auto run = d2d::autopilot::farm_errand(world, "countess", {}, {});
        assert(run.kind == d2d::autopilot::Errand::Kind::kill && run.level == d2d::rules::level_ids::kTowerCellarLevel5);
        using Kind = d2d::autopilot::Errand::Kind;
        namespace ids = d2d::rules::level_ids;
        const auto finished = [&](const char* key, int killed) {
            const auto after = d2d::autopilot::farm_errand(world, key, { killed }, {});
            assert(after.kind == Kind::none);
        };
        for (const char* key : { "countess", "andariel", "mephisto" }) {
            const auto target = d2d::autopilot::farm_errand(world, key, {}, {});
            assert(target.kind == Kind::kill && target.monster >= 0);
            finished(key, target.monster);
        }
        for (const char* key : { "tunnels", "kurast", "cows" }) {
            const auto after = d2d::autopilot::farm_errand(world, key, {}, { d2d::autopilot::farm_level(key) });
            assert(after.kind == Kind::none);
        }
        finished("chaos", d2d::rules::TerrorQuest::kDiablo);
        finished("baal", d2d::rules::EveQuest::kBaal);
        const auto first = d2d::autopilot::farm_errand(world, "eldritch", {}, {});
        const auto second = d2d::autopilot::farm_errand(world, "eldritch", { first.monster }, {});
        assert(first.kind == Kind::kill && second.kind == Kind::kill && second.level == ids::kBloodyFoothills);
        const auto both = d2d::autopilot::farm_errand(world, "eldritch", { first.monster, second.monster }, {});
        assert(both.kind == Kind::none);
        const auto waypoints = header.waypoints;
        const auto betrayal = world.betrayal;
        world.set_waypoint(waypoint_index(*data, ids::kHallsOfPain));
        world.betrayal = {};
        world.betrayal.open = false;
        const auto halls = d2d::autopilot::farm_errand(world, "pindle", {}, {});
        assert(halls.kind == Kind::kill && halls.level == ids::kNihlathaksTemple);
        finished("pindle", halls.monster);
        world.betrayal.open = true;
        world.betrayal.portal_due = true;
        const auto shortcut = d2d::autopilot::farm_errand(world, "pindle", {}, {});
        assert(shortcut.kind == Kind::talk && shortcut.level == ids::kHarrogath);
        world.betrayal = betrayal;
        header.waypoints = waypoints;
        header.difficulty = before;
        d2d::rules::quest::set(header.quests[2], d2d::rules::EveQuest::kQuest, 0, false);
    }
    world.arrive(moor, float(moor->ds1.width()) / 2, float(moor->ds1.height()) / 2, "autopilot test");

    // Anya home in Nightmare: the Ancients next, Nihlathak alive or not, alone and in a party; in Normal he's next.
    {
        using Kind = d2d::autopilot::Errand::Kind;
        auto& header = world.lead().character.header;
        const auto difficulty = header.difficulty;
        const auto quests = header.quests;
        const auto waypoints = header.waypoints;
        auto& level = world.lead().character.stats.values[d2d::d2s::kLevel];
        const int before = int(level);
        level = 62;
        for (const std::size_t mode : { std::size_t{ 0 }, std::size_t{ 1 } })
            for (int done = 1; done <= d2d::rules::PrisonQuest::kQuest; ++done) d2d::rules::quest::set(header.quests[mode], done, 0);
        header.difficulty = { 0x84, 0, 0 };
        world.set_waypoint(waypoint_index(*data, d2d::rules::level_ids::kHarrogath));
        header.difficulty = { 0, 0x84, 0 };
        world.set_waypoint(waypoint_index(*data, d2d::rules::level_ids::kHarrogath));
        const auto next = [&] { return d2d::autopilot::next_errand(world, [](const auto&) { return false; }); };
        assert(next().kind == Kind::operate && next().quest == d2d::rules::RiteQuest::kQuest);
        world.join(world.lead().character).offline_follower = true;
        world.act_as(world.lead());
        assert(next().quest == d2d::rules::RiteQuest::kQuest);
        static_cast<void>(world.leave(world.players.back()->id));      // with no store to save it in
        world.act_as(world.lead());
        header.difficulty = { 0x84, 0, 0 };
        assert(next().quest == d2d::rules::BetrayalQuest::kQuest);
        header.difficulty = difficulty;
        header.quests = quests;
        header.waypoints = waypoints;
        level = before;
    }

    // The staff placed in an earlier game, Duriel still to kill and the Canyon's waypoint unlit: through
    // the Arcane Sanctuary again, not a wait in town for a way down that only opens in the tomb.
    {
        using Kind = d2d::autopilot::Errand::Kind;
        namespace ids = d2d::rules::level_ids;
        World back(&*data, -1, -1);
        back.enter(character);
        auto& hero = back.lead().character;
        hero.stats.values[d2d::d2s::kLevel] = 40;
        for (const int done : { 7, 9, 10, 11, 12, 13 }) d2d::rules::quest::set(hero.header.quests[0], done, 0);
        back.set_waypoint(waypoint_index(*data, ids::kLutGholein));       // the Sanctuary's unlit too: its quest is done, nobody to ask
        back.tombs.staff_placed = true;
        const auto journal = d2d::autopilot::next_errand(back, [](const auto& errand) { return errand.optional; });
        assert(journal.kind == Kind::operate && journal.level == ids::kArcaneSanctuary);
        back.set_waypoint(waypoint_index(*data, ids::kCanyonOfTheMagi));
        assert(d2d::autopilot::next_errand(back, [](const auto& errand) { return errand.optional; }).kind == Kind::wait);
    }

    // Alone in Hell the quests nobody needs are passed by, but for a reward won already; in Nightmare or a party they aren't.
    {
        World lone(&*data, -1, -1);
        lone.enter(character);
        auto& header = lone.lead().character.header;
        lone.lead().character.stats.values[d2d::d2s::kLevel] = 76;
        const auto quest = [&] { return d2d::autopilot::next_errand(lone, [](const auto&) { return false; }).quest; };
        header.difficulty = { 0, 0x80, 0 };
        assert(quest() == d2d::rules::DenQuest::kQuest);
        header.difficulty = { 0, 0, 0x80 };
        assert(quest() == d2d::rules::AndyQuest::kQuest);
        d2d::rules::quest::set(header.quests[2], d2d::rules::BurialQuest::kQuest, 1);
        assert(quest() == d2d::rules::BurialQuest::kQuest);
        lone.join(lone.lead().character).offline_follower = true;
        lone.act_as(lone.lead());
        assert(quest() == d2d::rules::DenQuest::kQuest);
    }

    // Three setbacks while gearing up must not renew the fifteen minutes.
    {
        using namespace d2d::autopilot;
        Brain farmer;
        farmer.set_enabled(true);
        farmer.set_mode(Mode::farming);
        World route(&*data, -1, -1);
        route.enter(character);
        route.arrive(moor, float(moor->ds1.width()) / 2, float(moor->ds1.height()) / 2, "farm test");
        route.fight.monsters.clear();
        auto snap = snapshot_from(route);
        snap.level = 90;
        snap.difficulty = 2;
        const auto setbacks = [&] {
            Snapshot danger;
            danger.in_town = false;
            danger.difficulty = snap.difficulty;
            danger.life = 1;
            danger.max_life = 100;
            for (int count = 0; count < 3; ++count) {
                const auto escape = farmer.tick(danger);
                assert(escape.action == ClientAction::save_and_restart);
                farmer.new_game();
            }
        };
        setbacks();
        const auto down = farmer.tick(snap);
        assert(down.action == ClientAction::previous_difficulty);
        farmer.new_game();
        snap.difficulty = 1;
        setbacks();
        const auto gearing = farmer.tick(snap);
        assert(gearing.status.objective == "Gearing up");
        Snapshot idle;
        idle.life = idle.max_life = 100;
        idle.difficulty = 1;
        idle.in_town = false;
        for (int elapsed = 4; elapsed < 15 * 60 * 25 - 1; ++elapsed)
            static_cast<void>(farmer.tick(idle)); // advance the clock without moving
        const auto back = farmer.tick(snap);
        assert(back.action == ClientAction::next_difficulty);
    }

    // En route to the Countess, an unrelated monster four tiles away
    // should not trigger a chase. A monster on the hero still matters.
    {
        using namespace d2d::autopilot;
        World route(&*data, -1, -1);
        route.enter(character);
        route.arrive(moor, float(moor->ds1.width()) / 2, float(moor->ds1.height()) / 2, "chase test");
        route.fight.monsters.clear();
        auto& enemy = route.fight.monsters.emplace_back();
        enemy.type = 0;
        enemy.id = 999;
        enemy.hit_points = 100;
        enemy.unit.y = route.lead().player.y;
        const auto phase = [&](float distance) {
            Brain farmer;
            farmer.set_enabled(true);
            farmer.set_mode(Mode::farming);
            farmer.set_farm_target("countess");
            enemy.unit.x = float(route.lead().player.x) + distance;
            return farmer.tick(snapshot_from(route)).status.phase;
        };
        // Chaos and Baal: Diablo's seals first, then the Throne in the same game, then a new one.
        namespace places = d2d::rules::level_ids;
        assert(farm_errand(route, "chaosbaal", {}, {}).level == places::kChaosSanctuary);
        assert(farm_errand(route, "chaosbaal", { d2d::rules::TerrorQuest::kDiablo }, {}).level == places::kThroneOfDestruction);
        assert(farm_errand(route, "chaosbaal", { d2d::rules::TerrorQuest::kDiablo, d2d::rules::EveQuest::kBaal }, {}).kind == Errand::Kind::none);
        const auto adjacent = phase(1.f);
        assert(adjacent == Phase::combat);
        const auto distant = phase(4.f);
        assert(distant != Phase::combat);

        // A melee hero on the way to the Den should not sweep the Moor.
        auto& quests = route.lead().character.header.quests[0];
        d2d::rules::quest::set(quests, d2d::rules::DenQuest::kQuest, 2);
        const auto train = [&] {
            Brain hero;
            hero.set_enabled(true);
            return hero.tick(snapshot_from(route));
        };
        enemy.unit.x = float(route.lead().player.x) + 6.f;
        const auto approach = train();
        assert(approach.status.objective == "Den of Evil");
        assert(approach.status.phase != Phase::combat);

        // After the reward, the Moor is the first training ground. A
        // champion behind another monster must not draw the hero past it.
        d2d::rules::quest::set(quests, d2d::rules::DenQuest::kQuest, 0);
        enemy.boss = d2d::rules::Boss::champion;
        auto& blocker = route.fight.monsters.emplace_back();
        blocker.type = 0;
        blocker.id = 1000;
        blocker.hit_points = 100;
        blocker.unit.x = float(route.lead().player.x) + 3.f;
        blocker.unit.y = route.lead().player.y;
        const auto fight = train();
        assert(fight.status.objective.starts_with("Level up"));
        const bool attacked = std::ranges::any_of(fight.commands, [&](const auto& command) {
            const auto* skill = std::get_if<d2d::game::cmd::UseSkill>(&command);
            return skill && skill->unit == blocker.id;
        });
        assert(attacked);
    }

    // A dry Hell farmer can preserve the cleared rooms with a scroll.
    {
        using namespace d2d::autopilot;
        World cave(&*data, -1, -1);
        cave.enter(character);
        cave.arrive(moor, float(moor->ds1.width()) / 2, float(moor->ds1.height()) / 2, "retreat test");
        auto& pack = cave.lead().character.items;
        pack.clear();
        auto& scroll = pack.emplace_back();
        scroll.code = "tsc";
        scroll.id = 800;
        scroll.location = d2d::d2s::item_location::kStored;
        scroll.panel = d2d::d2s::item_panel::kInventory;
        cave.fight.monsters.clear();
        auto& attacker = cave.fight.monsters.emplace_back();
        attacker.type = 0;
        attacker.id = 900;
        attacker.hit_points = 100;
        attacker.unit.x = float(cave.lead().player.x) + 1.f;
        attacker.unit.y = cave.lead().player.y;
        auto snap = snapshot_from(cave);
        snap.level = 90;
        snap.difficulty = 2;
        snap.max_life = 100;
        snap.life = 44;
        Brain farmer;
        farmer.set_enabled(true);
        farmer.set_mode(Mode::farming);
        const auto retreat = farmer.tick(snap);
        assert(retreat.action == ClientAction::none && retreat.status.objective == "Back to town");
    }

    d2d::autopilot::Brain brain;
    brain.set_enabled(true);
    const float start_x = float(world.lead().player.x), start_y = float(world.lead().player.y);
    int issued = 0;
    std::uint32_t now_ms = 60 * kTickMs;
    for (int tick = 0; tick < 250; ++tick, now_ms += kTickMs) {
        const auto snap = d2d::autopilot::snapshot_from(world);
        const auto decision = brain.tick(snap);
        std::vector<Order> orders;
        for (const auto& command : decision.commands) {
            orders.push_back({ world.lead().id, command });
            ++issued;
        }
        world.tick(orders, now_ms + kTickMs, now_ms);
    }
    const float moved = std::abs(float(world.lead().player.x) - start_x) + std::abs(float(world.lead().player.y) - start_y);
    std::printf("autopilot world: issued %d commands, moved %.2f, objective %s\n",
                issued, double(moved), std::string(brain.status().objective).c_str());
    assert(issued > 0);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_world: %s\n", error.what());
    return 1;
}
