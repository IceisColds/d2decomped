// SPDX-License-Identifier: GPL-3.0-or-later
// Local party members act under their own World identity. Their leader chooses the route.
#include "autopilot.hpp"

#include "gear.hpp"
#include "mercenaries.hpp"
#include "sharing.hpp"

#include <d2s_items.hpp>
#include <level.hpp>
#include <object_ids.hpp>
#include <world/local_travel.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <tuple>
#include <utility>

namespace d2d::autopilot {

bool waiting_for_rescue(const d2d::game::World& world) {
    if (!world.shared_screen()) return false;
    if (world.fight.dead() && world.anyone_alive()) return true;
    return !world.lead().ghost && std::ranges::any_of(world.players, [](const auto& member) {
        return member->body && member->body->raisers > 0;
    });
}

constexpr float kFoesAbout = 14.f;             // cells: with a monster nearer a Paladin has his aura for a fight on
constexpr float kFightLeash = 7.f;             // cells from a body being raised the leader fights in
constexpr float kRoamLeash = 10.f;             // cells from the leader a follower fights in
constexpr float kHelpReach = 5.f;              // cells round what the leader is at, further off
constexpr float kHelpRange = 16.f;             // cells from the leader that may be
constexpr int kHelpTicks = 50;                 // how long after the last blow
constexpr float kLostCells = 20.f;             // further behind than this a follower doesn't walk
constexpr float kCrowdLeash = 4.f;             // cells from the leader a follower picks its fights in, a crowd about
constexpr float kCrowdReach = 10.f;            // cells round the leader the crowd is counted in
constexpr int kCrowd = 6;
constexpr int kVanguard = 4;                   // a Necromancer's skeletons this many meet the crowd for the others
constexpr float kRaiseClear = 6.f;             // cells round a hero with no monster in them, to raise another or a skeleton
constexpr float kRaiseLeash = 4.5f;            // cells from the leader a Necromancer still stops at for a skeleton
constexpr float kForageLeash = 7.f;            // cells from the leader a Barbarian searches corpses in

// d2d's own (game.exe has no offline party): the monsters round the leader are a crowd. Four in five of Nightmare's dead
// fell in fights with ten or more about: the followers went out to meet them, and each had its own half dozen.
// Not with skeletons out there: held back, the melee heroes stood and watched them fight it.
// Nor in Normal, where hardly anyone dies: behind an Assassin whose traps strike from ten cells off they only watched.
static bool crowd_about(const d2d::game::World& world) {
    if (world.lead().character.header.active_difficulty() == 0) return false;
    const auto& by_name = world.game_data->skills.by_name;
    if (const auto raise = by_name.find("Raise Skeleton"); raise != by_name.end()
        && std::ranges::any_of(world.players, [&](const auto& member) {
               return std::ranges::count_if(member->pets, [&](const auto& pet) { return pet.skill == raise->second && pet.monster.alive(); }) >= kVanguard; })) return false;
    const auto& spot = world.lead().player;
    return std::ranges::count_if(world.fight.monsters, [&](const d2d::game::Monster& monster) {
        return monster.alive() && monster.align == 0 && monster.targetable() && std::hypot(monster.unit.x - spot.x, monster.unit.y - spot.y) <= kCrowdReach; }) >= kCrowd;
}

// Where the leader strikes or casts just now, with a monster by it.
static std::optional<std::pair<float, float>> leader_target(const d2d::game::World& world) {
    const auto& leader = world.lead();
    const auto& monsters = world.fight.monsters;
    if (leader.attack_mon >= 0 && std::size_t(leader.attack_mon) < monsters.size()) {
        const auto& struck = monsters[std::size_t(leader.attack_mon)];
        if (struck.alive() && struck.align == 0) return std::pair{ float(struck.unit.x), float(struck.unit.y) };
    }
    if (leader.pmode < 0) return std::nullopt;
    constexpr float kBlast = 3.f;                  // cells: a trap's or a spell's spot is beside what it's meant for
    const auto beside = [&](const d2d::game::Monster& monster) {
        return monster.alive() && monster.align == 0 && monster.targetable() && std::hypot(float(monster.unit.x) - leader.cast_x, float(monster.unit.y) - leader.cast_y) <= kBlast; };
    if (std::ranges::none_of(monsters, beside)) return std::nullopt;
    return std::pair{ leader.cast_x, leader.cast_y };
}

// It fights on and drinks within reach of the body. It stood there for the channel's ten seconds, and
// with whoever raised as still, one death took three of five out of the fight.
Decision Brain::hold(d2d::game::World& world) {
    const auto snap = snapshot_from(world);
    Decision decision;
    ++ticks_;
    fighter_.tick();
    survive(snap, decision);
    if (decision.action == ClientAction::none) {
        const auto fallen = std::ranges::find_if(world.players, [](const auto& member) { return member->body && member->body->raisers > 0; });
        if (fallen != world.players.end()) {
            fighter_.guard((*fallen)->body->x, (*fallen)->body->y, kFightLeash);
            static_cast<void>(fighter_.fight(world, walker_, decision.commands, 2.f * kFightLeash));
            fighter_.guard(0, 0, 0);
        }
        status_.objective = "Rescue";
        phase_ = Phase::combat;
    }
    status_.phase = phase_;
    inspect(snap);
    decision.status = status_;
    return decision;
}

Decision Brain::tick_party(d2d::game::World& world) {
    // The leader gives its spares and lends gold too, while they're the autopilot's to give.
    if (enabled() && !paused()) {
        if (ticks_ % 25 == 0) share_gold(world);
        auto& was = *world.actor;
        for (const auto& member : world.players) {
            if (!member->offline_follower) continue;
            world.act_as(*member);
            const bool given = share_potion(world, true);
            world.act_as(was);
            if (given) break;
        }
    }
    if (!enabled() || paused() || !waiting_for_rescue(world)) {
        rescue_wait_ = 0;
        return tick(snapshot_from(world));
    }
    if (!world.fight.dead() && !world.lead().ghost && !world.lead().body) { rescue_wait_ = 0; return hold(world); }
    // A body beyond a wall or the screen leash can be unreachable. A real
    // channel takes ten seconds. Never time out while it is progressing.
    constexpr int patience = 30000 / d2d::game::kTickMs;
    const auto& body = world.lead().body;
    Decision decision;
    if (!body || body->raisers > 0) rescue_wait_ = 0;
    else if (++rescue_wait_ >= patience) {
        rescue_wait_ = 0;
        restart(decision, "Rescue timed out");
    }
    inspect(snapshot_from(world), decision.action == ClientAction::none);
    decision.status = status_;
    if (decision.action == ClientAction::none) decision.status.objective = "Rescue";
    return decision;
}

void Brain::assist(d2d::game::World& world, d2d::game::World::Player& member, std::vector<d2d::game::Order>& orders, bool* shared) {
    using namespace d2d::game;
    if (!world.level || &member == &world.lead() || travels_alone(world, member) || !world.here(member)
        || (world.split_levels && (world.runner_id < 0 || world.lead().id == world.runner_id))) return;
    struct Restore {
        World& world;
        World::Player& previous;
        ~Restore() { world.act_as(previous); }
    } restore{ world, *world.actor };
    world.act_as(member);
    std::optional<PathFinder::OnePlan> limit;
    if (shared) limit.emplace(walker_.finder(), fighter_.approach_finder(), shared);
    ++ticks_;
    fighter_.tick();
    const auto& leader = world.lead();
    const float distance = std::hypot(member.player.x - leader.player.x, member.player.y - leader.player.y);
    // d2d's own (game.exe has no offline party): a hero following (more than 2.8 cells off, where
    // it does nothing else) that hasn't got 2.5 cells away in three seconds jumps beside the leader, as a
    // hireling does. Not while a revival is under way, the leader's or its own channel. Within one cell, two
    // pacing 1.7 cells back and forth behind a wall in the Flayer Dungeon never jumped, and the shared screen
    // held the leader there for up to 3,000 ticks, till a new game.
    constexpr int kCatchUpTicks = 3000 / int(kTickMs);
    constexpr float kPaceCells = 2.5f;
    // A follower fighting beside a standing leader may stand further off than it
    // follows: pulled back at 2.8 cells, it went for the monster again, back and
    // forth, till a ranged hero killed it. Nor is it stuck while it swings.
    // As far as a caster leading kills from: at 4 cells a Sorceress fought Act 5 alone, the four with her idle.
    if (const auto struck = leader_target(world)) {
        std::tie(aim_x_, aim_y_) = *struck;
        aim_at_ = ticks_;
    }
    // While the leader fights, on the move or not, they do: a target dead, the next one before the walk back.
    const bool helping = ticks_ - aim_at_ <= kHelpTicks && std::hypot(aim_x_ - leader.player.x, aim_y_ - leader.player.y) <= kHelpRange;
    const bool standing = !leader.player.walking || helping;
    const bool engaged = standing && (fighter_.engaged_near(world, leader.player.x, leader.player.y, kRoamLeash)
                                      || (helping && fighter_.engaged_near(world, aim_x_, aim_y_, kHelpReach)));
    const float leash = engaged ? kHelpRange : 2.8f;
    if (distance > kLostCells && member.pmode < 0 && member.raising < 0 && !leader.ghost && !leader.body && !member.body) {
        behind_ticks_ = 0;
        walker_.reset();
        world.catch_up();
        return;
    }
    if (distance <= leash || member.raising >= 0 || member.pmode >= 0 || leader.ghost || leader.body || member.body) {
        behind_ticks_ = 0;
    } else if (behind_ticks_ == 0 || std::hypot(member.player.x - behind_x_, member.player.y - behind_y_) >= kPaceCells) {
        behind_ticks_ = 1;
        behind_x_ = member.player.x;
        behind_y_ = member.player.y;
    } else if (++behind_ticks_ > kCatchUpTicks) {
        behind_ticks_ = 0;
        walker_.reset();
        world.catch_up();
        return;
    }
    // A fresh Move is a click. The leader's arrival spot can still be
    // inside the return warp, so only the leader may click a warp.
    const auto issue = [&](Command command) {
        if (const auto* move = std::get_if<cmd::Move>(&command); move && move->fresh)
            for (const auto& warp : world.level->warps)
                if (World::warp_clicked(warp, move->x, move->y)) return;
        orders.push_back({ member.id, std::move(command) });
    };
    const auto follow = [&] {
        // Out of a straight line's reach (a wall, a tent, a fence between): the way round, as the
        // leader's own walks find it. A straight Move toward the leader stops at what's in the way.
        if (distance > 1.6f && !clear_line(*world.level, member.player.x, member.player.y, leader.player.x, leader.player.y, kWalkMask)) {
            std::vector<Command> steps;
            if (walker_.to(world, steps, leader.player.x, leader.player.y, 1.5f) != Walker::State::stuck) {
                for (auto& step : steps) issue(std::move(step));
                return;
            }
            walker_.reset();   // no way round found: straight on, as before, and plan again next time
        }
        if (member.player.walking && ticks_ % 6 != 1) return;
        // Spread the party around the leader, closing ranks in narrow passages.
        static constexpr std::array<std::pair<float, float>, 8> offsets{{
            { 0.f, -1.f }, { 1.f, 0.f }, { -1.f, 0.f }, { 0.f, 1.f },
            { 0.8f, 0.8f }, { -0.8f, 0.8f }, { 0.8f, -0.8f }, { -0.8f, -0.8f }
        }};
        const auto [across, down] = offsets[std::size_t(member.id) % offsets.size()];
        auto [goal_x, goal_y] = world.level->nearest_free(leader.player.x + across, leader.player.y + down);
        if (leader.player.walking || distance > 2.5f || std::hypot(goal_x - leader.player.x, goal_y - leader.player.y) > 1.6f) {
            goal_x = leader.player.x;
            goal_y = leader.player.y;
        }
        if (std::hypot(goal_x - member.player.x, goal_y - member.player.y) > 0.75f)
            issue(cmd::Move{ goal_x, goal_y, true });
    };
    if (member.ghost) { follow(); return; }
    constexpr int kBlockedTicks = 50;
    constexpr int kSupplyAgainTicks = 1500;            // a run, or a try that came to nothing, isn't made again sooner
    if (world.fight.dead()) return;
    if (member.raising >= 0) {
        const auto* fallen = world.player_by_id(member.raising);
        if (!fallen || !fallen->body || (ticks_ % 125 == 0 && fallen->body->raised == 0))
            issue(cmd::Move{ leader.player.x, leader.player.y, true });
        return;
    }
    if (share_potion(world)) return;
    // Use the leader's current stock but each member's own purse. Bound
    // attempts per visit even if the vendor refuses a purchase.
    if (leader.store.npc < 0) town_.wait_ticks = 0;
    if (leader.store.npc >= 0 && town_.wait_ticks < kPartyShopTicks && distance <= kPartyShopReach && in_town(world.level)) {
        if (const int junk = leader.store.gamble ? -1 : std::max(bag_junk(world), spear_to_sell(world)); junk >= 0) {
            issue(cmd::OpenTrade{ leader.store.npc, false });
            issue(cmd::Sell{ junk });
            issue(cmd::CloseTrade{});
            ++town_.wait_ticks;
            return;
        }
        if (const auto tidied = room_for_javelins(world, leader.store); !tidied.empty()) {
            for (const auto& command : tidied) issue(command);
            ++town_.wait_ticks;
            return;
        }
        const auto& purse = member.character.stats;
        if (const int worn = mend_want(world, leader.store, purse.get(d2d::d2s::kGold) + purse.get(d2d::d2s::kGoldBank)); worn >= 0) {
            issue(cmd::OpenTrade{ leader.store.npc, false });
            issue(cmd::Repair{ worn });
            issue(cmd::CloseTrade{});
            ++town_.wait_ticks;
            return;
        }
        int potion = stamina_purchase(world, leader.store);
        if (potion < 0) potion = potion_purchase(world, leader.store);
        if (potion < 0) potion = ward_purchase(world, leader.store);
        std::vector<d2d::game::Command> purchase;
        if (potion < 0 && !leader.store.gamble) {
            potion = party_gear_want(snapshot_from(world));
            if (potion >= 0) buy_with_room(world, leader.store, potion, purchase);
        }
        if (potion >= 0) {
            issue(cmd::OpenTrade{ leader.store.npc, false });
            if (purchase.empty()) purchase.emplace_back(cmd::Buy{ potion, false });
            for (const auto& command : purchase) issue(command);
            issue(cmd::CloseTrade{});
            ++town_.wait_ticks;
        }
    }
    if (ticks_ % 10 == 0 && in_town(world.level))
        if (const auto spare = spare_gold(world); spare > 0) {
            constexpr float kStashReach = 5.f;         // beside the leader, who stops at the stash for it
            const auto here = snapshot_from(world);
            const auto* stash = find_operate(here, d2d::rules::operate_fn::kStash);
            if (stash && std::hypot(stash->x - member.player.x, stash->y - member.player.y) <= kStashReach) issue(cmd::StashGold{ int(spare), true });
        }
    if (ticks_ % 10 == 0)
        for (auto& reward : own_reward(world)) issue(std::move(reward));
    // One hire a tick in the party: the next follower chooses knowing whose aura it has.
    if (ticks_ % 10 == 0 && std::ranges::none_of(orders, [](const Order& order) { return std::holds_alternative<cmd::Hire>(order.command); }))
        if (auto deal = own_mercenary(world)) issue(*std::move(deal));
    if (ticks_ % 3 != 1) return;

    const auto snap = snapshot_from(world);
    Decision decision;
    auto& commands = decision.commands;
    if (!member.running) commands.emplace_back(cmd::Run{ true });
    spend_points(snap, decision);
    drink_stamina(snap, decision);
    drink_ward(snap, decision);
    const auto finish = [&] {
        for (auto& command : commands) issue(std::move(command));
    };
    // A following Paladin's Vigor is the whole party's pace.
    const bool foes_about = !snap.in_town && fighter_.hostiles(world, kFoesAbout) > 0;
    if (!foes_about && member.pmode < 0) fighter_.tend_aura(world, commands, false);
    const bool hurt = snap.max_life > 0 && snap.life * 2 < snap.max_life;
    const bool low_mana = snap.max_mana > 0 && snap.mana * 4 < snap.max_mana;
    if ((hurt || low_mana) && ticks_ - heal_at_ >= 35 && drink(snap, decision, hurt, !hurt && low_mana, hurt)) heal_at_ = ticks_;
    // A busy hero can have UseSkill rejected by World::apply. Leave the
    // resurrection for a partner who can actually start the channel.
    for (const auto& fallen : world.players) {
        if (member.pmode >= 0) break;
        if (!fallen->body || fallen->body->level != world.level || fallen->character.header.hardcore()) continue;
        if (std::hypot(fallen->body->x - leader.player.x, fallen->body->y - leader.player.y) > 4.f) continue;
        if (std::hypot(fallen->body->x - member.player.x, fallen->body->y - member.player.y) > 5.f) continue;
        if (std::ranges::any_of(world.players, [&](const auto& other) { return other->raising == fallen->id; })) continue;
        // The leader at once, the others when the fight is over: ten seconds among the monsters killed the
        // one who raised, and the one raised after it.
        if (fallen.get() != &leader && fighter_.hostiles(world, kRaiseClear) > 0) continue;
        if (std::ranges::any_of(orders, [&](const Order& order) {
            const auto* use = std::get_if<cmd::UseSkill>(&order.command);
            return use && use->skill == kResurrectSkill && use->unit == fallen->id;
        })) continue;
        // The skill walks straight to the body and reserves it even when a wall
        // stops the walk. Approach first so a distant hero cannot block a rescue.
        const auto& body = *fallen->body;
        if (std::hypot(body.x - member.player.x, body.y - member.player.y) > World::kRaiseReach) {
            if (walker_.to(world, commands, body.x, body.y, World::kRaiseReach - 0.3f) == Walker::State::stuck)
                walker_.reset();
            finish();
            return;
        }
        commands.emplace_back(cmd::UseSkill{ kResurrectSkill, body.x, body.y, fallen->id });
        finish();
        return;
    }
    // With nothing left to heal with it goes from the middle of a fight: waiting for the monsters to be dead, it died.
    // A weapon about to break is worth the trip too, while a smith can still mend it.
    const bool dry = short_of_potions(world), failing = !dry && weapon_failing(world) && worn_down(world);
    if (ticks_ >= supply_at_ && member.pmode < 0 && (dry || failing) && (out_of_potions(world) || fighter_.hostiles(world, 12.f) == 0)) {
        // Someone down or away is over sooner than a purse fills.
        const bool blocked = std::ranges::any_of(world.players, [](const auto& player) { return player->away_until != 0 || player->ghost || player->body; });
        supply_at_ = ticks_ + (blocked ? kBlockedTicks : kSupplyAgainTicks);
        if (supply_run(world)) return;
    }
    // Gold is walked onto, as the leader takes it: a hero poorer than the
    // leader goes for a pile close by, the leader walking on or not
    // (Brain::loot leaves it, left_to_follower).
    if (!snap.in_town && !member.held && distance <= 6.f && world.loot.ground_level == world.level
        && snap.gold < leader.character.stats.get(d2d::d2s::kGold))
        for (const auto& drop : world.loot.ground)
            if (drop.gold > 0 && !drop.put_down && std::hypot(drop.x - snap.x, drop.y - snap.y) <= kPartyGoldReach) {
                commands.emplace_back(cmd::Move{ drop.x, drop.y, true });
                finish();
                return;
            }
    // Few packs leave the leader standing long: a summoner stops for the dead on the way, near enough to catch up.
    if (distance <= kRaiseLeash && fighter_.hostiles(world, kRaiseClear) == 0 && fighter_.raise(world, commands)) { finish(); return; }
    if (distance <= kForageLeash && fighter_.forage(world, walker_, commands)) { finish(); return; }
    if (distance > (standing ? kHelpRange : leash) || (!standing && distance > 1.6f)) {
        finish();
        follow();
        return;
    }
    if (member.held && tidy_bags(snap, decision)) { finish(); return; }
    // The crowd comes to it, beside the others. One that shoots needn't wait: with no more than four cells to shoot in
    // a Necromancer stood idle through a third of each fight. Below the endgame it does: short of mana it goes in with
    // its staff, and a Necromancer died of that twice as often. An Assassin's traps shoot on without her mana.
    const auto style = attacks_of(member.character.character_class).front().style;
    const bool shoots = (snap.level >= kEndgameLevel || style == AttackStyle::trap) && style != AttackStyle::melee && style != AttackStyle::around;
    fighter_.guard(leader.player.x, leader.player.y, !shoots && crowd_about(world) ? kCrowdLeash : kRoamLeash);
    if (helping) fighter_.help(aim_x_, aim_y_, kHelpReach);
    const float fight_reach = standing ? 2.f * kRoamLeash : 4.f;       // the guard's the limit while the leader stands
    if (!snap.in_town && (fighter_.buff(world, commands, foes_about) || fighter_.fight(world, walker_, commands, fight_reach))) {
        finish();
        return;
    }
    if (ticks_ % 15 == 1 && tidy_bags(snap, decision)) { finish(); return; }
    if (!snap.in_town && !member.held && world.loot.ground_level == world.level && member.pick_item < 0) {
        for (const auto& drop : world.loot.ground) {
            if (drop.put_down || drop.gold > 0 || (drop.owner && drop.owner != member.id)) continue;
            if (std::hypot(drop.x - snap.x, drop.y - snap.y) > 1.6f || !worth_picking(world, drop.item)) continue;
            if (std::ranges::any_of(orders, [&](const Order& order) {
                const auto* taken = std::get_if<cmd::Pickup>(&order.command);
                return taken && taken->item == drop.id;
            })) continue;
            commands.emplace_back(cmd::Pickup{ drop.id, false });
            finish();
            return;
        }
    }
    finish();
    follow();
}

}  // namespace d2d::autopilot
