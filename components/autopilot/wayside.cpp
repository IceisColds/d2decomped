// SPDX-License-Identifier: GPL-3.0-or-later
// d2d's own (game.exe has no offline party): the leader uses the shrines, wells and chests the party comes past. A
// shrine names itself to a player who points at it, so only the ones worth the steps are gone for; whether a chest
// is trapped shows nowhere, so that isn't asked.
// The bodies that lie about (OperateFn 14) aren't searched: 50 to 140 in a 40 minute game.
// ponytail: only the leader uses them, and locked chests stay shut: keys are sold (fate_of).
#include "autopilot.hpp"
#include "gear.hpp"

#include <level.hpp>
#include <object_ids.hpp>
#include <world.hpp>

#include <algorithm>
#include <cmath>

namespace d2d::autopilot {

namespace {

using d2d::game::World;
namespace cmd = d2d::game::cmd;
namespace operate_fn = d2d::rules::operate_fn;

constexpr float kShrineReach = 14.f;       // cells
constexpr float kWellReach = 8.f;
constexpr float kChestReach = 10.f;
constexpr float kClear = 8.f;              // no enemy this near to it
constexpr float kDetour = 1.6f;            // the way there may be so much longer than the straight line
constexpr int kAskTicks = 20;              // between two goes at it
constexpr int kLongEnough = 300;           // ticks on one, and it's left

// Shrines.txt codes: which boost is the better one to have on, 0 not worth a step. One ends the other.
int boost_worth(int code, bool caster) {
    switch (code) {
        case 15: return 4;                                          // experience
        case 12: return 3;                                          // +2 to all skills
        case 7:  return caster ? 0 : 2;                             // to hit and damage
        case 13: return caster ? 2 : 0;                             // mana recharge
        case 6: case 8: case 9: case 10: return 1;                  // armour, resistances
        default: return 0;
    }
}

bool short_of(const d2d::d2s::Stats& stats, int now, int most, int percent) { return stats.get(now) * 100 < stats.get(most) * percent; }

// How far to go for it now, 0 not at all.
float reach_for(const World& world, const d2d::game::Npc& object) {
    const auto& lead = world.lead();
    const auto& stats = lead.character.stats;
    using namespace d2d::d2s;
    switch (object.operate_fn) {
        case operate_fn::kChest: return object.locked ? 0.f : kChestReach;
        case operate_fn::kWell: return short_of(stats, kLife, kMaxLife, 60) || short_of(stats, kMana, kMaxMana, 40) ? kWellReach : 0.f;
        case operate_fn::kShrine: break;
        default: return 0.f;
    }
    const bool hurt = short_of(stats, kLife, kMaxLife, 60), dry = short_of(stats, kMana, kMaxMana, 50);
    const int code = world.shrine_code(object.shrine);
    if (code == 18) return kShrineReach;                            // a gem
    if (code >= 1 && code <= 3) return (code != 3 && hurt) || (code != 2 && dry) ? kShrineReach : 0.f;
    const bool caster = casts_spells(world);
    const int running = world.now < lead.boost.until ? boost_worth(world.shrine_code(lead.boost.shrine), caster) : 0;
    return boost_worth(code, caster) > running ? kShrineReach : 0.f;
}

}  // namespace

bool Brain::wayside(const Snapshot& snap, Decision& decision) {
    auto& world = *snap.world;
    const auto& objects = world.level->npcs;
    const auto open = [&](int index) {
        const auto& object = objects[std::size_t(index)];
        if (object.preoperated || !World::operable(object.operate_fn) || passed_by_.contains({ world.level->id, index })) return false;
        if (object.operate_fn == operate_fn::kWell) {
            const auto drunk = world.doors.find({ world.level, index });
            return drunk == world.doors.end() || drunk->second.mode < 2;
        }
        return !world.operated.contains({ world.level, index });
    };
    const auto off = [&](int index) { return std::hypot(objects[std::size_t(index)].x - snap.x, objects[std::size_t(index)].y - snap.y); };
    const auto leave = [&] {
        passed_by_.insert({ world.level->id, wayside_ });
        wayside_ = -1;
        walker_.reset();
        return false;
    };
    // The one it's on its way to stays the one, though the way there leads round a wall.
    if (wayside_ >= 0 && (std::size_t(wayside_) >= objects.size() || !open(wayside_) || reach_for(world, objects[std::size_t(wayside_)]) <= 0.f)) {
        wayside_ = -1;
        walker_.reset();
    }
    if (wayside_ < 0) {
        float nearest = kShrineReach;
        for (int index = 0; index < int(objects.size()); ++index) {
            const auto& object = objects[std::size_t(index)];
            const float apart = off(index);
            if (apart >= nearest || apart >= reach_for(world, object) || !open(index)) continue;
            if (std::ranges::any_of(world.fight.monsters, [&](const auto& monster) {
                    return monster.alive() && monster.align == 0 && std::hypot(monster.unit.x - object.x, monster.unit.y - object.y) < kClear; })) continue;
            nearest = apart;
            wayside_ = index;
        }
        if (wayside_ < 0) return false;
        wayside_ticks_ = 0;
        walker_.reset();
    }
    if (++wayside_ticks_ > kLongEnough) return leave();
    phase_ = Phase::loot;
    const auto& object = objects[std::size_t(wayside_)];
    const float apart = off(wayside_);
    if (apart > 2.f) {
        const auto state = walker_.to(world, decision.commands, object.x, object.y, 1.5f);
        if (state == Walker::State::walking) {
            if (wayside_ticks_ > 1 || walker_.left() < std::max(4.f, kDetour * apart)) return true;
            decision.commands.clear();                              // across a river or a wall: not worth the way
            return leave();
        }
        if (state == Walker::State::stuck || apart > 3.f) return leave();
    }
    if (wayside_ticks_ % kAskTicks == 1 || apart <= 2.f) {
        if (world.lead().interact_npc != wayside_) decision.commands.emplace_back(cmd::Interact{ wayside_ });
    }
    return true;
}

}  // namespace d2d::autopilot
