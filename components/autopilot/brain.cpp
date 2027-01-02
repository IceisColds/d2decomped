// SPDX-License-Identifier: GPL-3.0-or-later
// One autopilot tick: stay alive, fight, pick up, see to the town, then the
// next errand. journey.cpp carries the errands out.
#include "autopilot.hpp"
#include "gear.hpp"
#include "local_party.hpp"
#include "runewords.hpp"
#include "sharing.hpp"

#include <d2s_items.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <quests.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace d2d::autopilot {

namespace {

namespace cmd = d2d::game::cmd;
namespace place = d2d::d2s::item_location;

constexpr float kLootRadius = 14.f;        // cells
constexpr int kPotionTicks = 60;          // a healing or mana potion works this long before the next
constexpr int kRejuvTicks = 8;
constexpr int kGearUpTicks = 15 * 60 * 25;
// Both run out, level or no level: somewhere easy a level can take hours, and the close calls there ask for another.
constexpr int kDangerTicks = 20 * 60 * 25;
// Each time it drives him out again a place is left twice as long, up to 160 minutes. And one on the way to a leveling
// place counts against that (grind_spot): Hell's Lost City drove a Paladin out 43 times an hour, many of them on the way
// to the Ancient Tunnels past it. Ten heroes alone in Hell, 20 games of 150 minutes each way: 8.7 emergency exits an
// hour, not 10.6, the experience no less.
constexpr int kLongest = 3;
constexpr int kShortLife = 7500;          // five minutes: a guard who fell sooner wasn't worth his price
constexpr int kGearGoldTicks = 45000;      // half an hour: one budget for gear
constexpr int kStillTicks = 3000;         // two minutes with nothing to show for them: a new game
constexpr int kWornShare = 20;            // a boss down by this share of its life is something

constexpr int kOverEdgeTicks = 250;       // so long a fight may lead off the level it's leveling on

constexpr float kEliteReach = 14, kPackReach = 12;     // cells off, a champion or unique, or a pack of
constexpr std::string_view kFara = "Fara's shields";      // shield_run's way there
constexpr int kPackSize = 12;             // so many, that a party with Teleport goes past

int percent(std::int64_t part, std::int64_t whole) { return int(part * 100 / std::max<std::int64_t>(whole, 1)); }

// d2d's own (game.exe has no offline party): a champion, a unique or its minions close by, or a big pack. From
// Nightmare's Act 2, twelve parties on maps of their own, 120,000 ticks: 215 deaths past these against 249, and five
// in Act 3 against none. Past everyone they came to the bosses a level short and died there: 195 against 157.
bool deadly_near(const d2d::game::World& world) {
    const auto& player = world.actor->player;
    int pack = 0;
    for (const auto& monster : world.fight.monsters) {
        if (!monster.alive() || monster.align != 0) continue;
        const float off = float(std::hypot(monster.unit.x - player.x, monster.unit.y - player.y));
        if (off < kEliteReach && monster.boss != d2d::rules::Boss::none) return true;
        if (off < kPackReach) ++pack;
    }
    return pack >= kPackSize;
}

// d2d's own (game.exe has no offline party): gold by a follower poorer than
// half the leader's purse is left for it to walk onto (Brain::assist).
bool left_to_follower(const d2d::game::World& world, float gold_x, float gold_y, std::int64_t purse) {
    return std::ranges::any_of(world.players, [&](const auto& member) {
        return member->offline_follower && world.here(*member) && member.get() != world.actor && !member->ghost && !member->body
            && member->character.stats.get(d2d::d2s::kGold) * 2 < purse
            && std::hypot(gold_x - member->player.x, gold_y - member->player.y) <= kPartyGoldReach;
    });
}


// d2d's own (game.exe has no offline party): an act's boss under half its life, with a follower standing to raise a
// leader who falls. A new game would have him whole again, and Diablo's seals shut. In Normal, where a death costs
// gold alone, the errand's own level too if it has no waypoint: leaving the Flayer Dungeon's last level cost 8,600 to
// 22,600 ticks to get back to it, a leader raised there about 250. Not for a hardcore hero. Alone, from the boss while
// there's something left to drink: a death there costs little more than the new game, and an Assassin who had Baal
// down to 48, 32 and 31 in a hundred left him each time. From Baal himself however whole he is: his five waves would
// be back too. A party's leader as well: twelve fights with him won of twelve, not ten.
bool worth_staying(const d2d::game::World& world, const Errand& errand) {
    const auto& lead = *world.actor;
    if (lead.character.header.hardcore()) return false;
    const auto close_by = [&](const auto& unit) { return std::hypot(unit.x - lead.player.x, unit.y - lead.player.y) <= 12.f; };
    const bool raised = std::ranges::any_of(world.players, [&](const auto& member) {
        return member->offline_follower && world.here(*member) && !member->ghost && !member->body && close_by(member->player);
    });
    const bool alone = world.players.size() < 2, drinks = std::ranges::any_of(lead.character.items, [](const auto& item) {
        return item.panel != d2d::d2s::item_panel::kStash && (is_healing(item.code) || is_rejuv(item.code)); });
    const auto beside = [&](const auto& monster) {
        return monster.alive() && world.game_data->monsters.types[std::size_t(monster.type)].boss_column && close_by(monster.unit); };
    if (drinks && std::ranges::any_of(world.fight.monsters, [&](const auto& monster) { return monster.type == d2d::rules::EveQuest::kBaal && beside(monster); })) return true;
    return (raised || (alone && drinks)) && ((raised && lead.character.header.active_difficulty() == 0 && world.level->id == errand.level && !waypoint_lit(world, errand.level))
           || std::ranges::any_of(world.fight.monsters, [&](const auto& monster) {
        return beside(monster) && std::int64_t(monster.hit_points) * 2 < std::int64_t(monster.stats.hit_points); }));
}

}  // namespace

void Brain::set_enabled(bool enabled) {
    if (enabled == status_.enabled) return;
    const auto kept = std::move(status_);
    const auto failures = failures_;
    *this = {};
    status_.enabled = enabled;
    status_.build = kept.build;
    status_.mode = kept.mode;
    status_.farm_target = kept.farm_target;
    status_.farm_picked = kept.farm_picked;
    status_.runs = kept.runs;
    status_.deaths = kept.deaths;
    status_.chickens = kept.chickens;
    status_.notable_stashed = kept.notable_stashed;
    status_.objective = enabled ? "Starting" : "Off";
    if (enabled) {
        auto& trace = status_.decision;
        trace.state = "Starting";
        trace.objective = "Choosing the next errand";
        trace.next_action = "Read the current game state";
    }
    failures_ = failures;
}

void Brain::set_paused(bool paused) {
    if (!status_.enabled || paused == status_.paused) return;
    status_.paused = paused;
    // The client stops ticking the brain while paused.
    auto& trace = status_.decision;
    trace.state = paused ? "Paused" : "Resuming";
    trace.tone = paused ? Tone::caution : Tone::busy;
    trace.next_action = paused ? "Wait until resumed (Resume or F11)" : "Read the current game state";
    trace.reasons.clear();
    if (paused) trace.remember();
}
void Brain::set_mode(Mode mode) {
    if (mode != status_.mode) { errand_ = {}; farm_locked_ = false; farm_difficulty_ = -1; }
    status_.mode = mode;
}
void Brain::set_farm_target(std::string_view key) {
    const auto known = farm_targets();
    const auto found = std::ranges::find(known, key);
    status_.farm_target = std::string(found == known.end() ? known.front() : *found);
    status_.farm_picked = true;
    errand_ = {};
    farm_locked_ = false;
    gear_up_till_ = setbacks_ = 0;
}
void Brain::toggle() { set_enabled(!status_.enabled); }
void Brain::toggle_pause() { set_paused(!status_.paused); }
void Brain::cycle_mode() { set_mode(status_.mode == Mode::leveling ? Mode::farming : Mode::leveling); }
void Brain::cycle_farm_target() { set_farm_target(next_farm_target(status_.farm_target)); }

// Another hero leads: none of the last one's trips, dangers or builds.
void Brain::new_hero() {
    Status kept;
    kept.enabled = status_.enabled;
    kept.paused = status_.paused;
    kept.mode = status_.mode;
    kept.farm_target = status_.farm_target;
    *this = Brain{};
    status_ = std::move(kept);
}

void Brain::new_game() {
    rescue_wait_ = behind_ticks_ = 0;
    stalemate_ = {};
    if (rune_run_) ++rune_runs_[rune_kind_];
    if (awaiting_sockets_) ++socket_games_;
    awaiting_sockets_ = false;
    if (shield_game_) ++shield_games_;
    shield_game_ = false;
    reset_town(town_);
    walker_.reset();
    fighter_.forget();
    errand_ = {};
    errand_ticks_ = stage_ = tries_ = wait_ = still_ = 0;
    trips_.last = -100000;
    going_home_ = fleeing_ = town_done_ = was_dead_ = farm_locked_ = stocked_ = baal_stocked_ = broke_ = mustering_ = false;
    loot_item_ = -1;
    left_items_.clear();
    wayside_ = -1;
    passed_by_.clear();
    broken_.clear();
    breaking_ = { 0, -1 };
    given_up_.clear();
    unlit_.clear();
    lamp_ = {};
    cleared_.clear();
    slain_.clear();
    explored_.clear();
    visited_.clear();
    trail_.clear();
}

// The Grand Vizier fled over the Chaos Sanctuary's lava, ten cells off, and healed: a party of five in Hell stood there
// for an hour, one of them throwing, none reaching him. Only near him: a Sorceress still on her way to the Summoner over
// his pads was called back up to eleven times in three hours. On eight maps of 100 minutes (2026-12-28) she was past him
// on seven, not five.
bool Stalemate::over(int monster, std::int64_t life, bool apart, float off) {
    constexpr int kStalemateTicks = 4500;
    constexpr float kStandoff = 14.f;                             // cells
    if (monster != monster_ || life < lowest_) {
        monster_ = monster;
        lowest_ = life;
        ticks_ = 0;
    }
    return apart && off <= kStandoff && ++ticks_ > kStalemateTicks;
}

void Brain::restart(Decision& decision, std::string_view why) {
    phase_ = Phase::restart;
    status_.objective = std::string(why);
    decision.commands.clear();
    decision.action = ClientAction::save_and_restart;
}

void Brain::note_danger(const Snapshot& snap) {
    const auto note = [&](int level) {
        auto& danger = dangers_[level];
        if (++danger.times < 3) return;
        danger = { 0, ticks_ + (kDangerTicks << std::min(danger.spells, kLongest)), danger.spells + 1 };
        grind_key_ = -1;
    };
    note(snap.level_id);
    // What was on the way there counts against the place itself.
    if (errand_.kind == Errand::Kind::level_up && grind_spot_ > 0 && grind_spot_ != snap.level_id) note(grind_spot_);
}

// An independent hero can request a local retreat, never a session exit.
// Interact already walks up to a portal. Never rely on another hero's pair.
void Brain::protect_member(const Snapshot& snap, Decision& decision) {
    const bool leader = snap.world && snap.world->split_levels && snap.world->runner_id >= 0
        && snap.world->actor == &snap.world->lead() && snap.world->actor->id != snap.world->runner_id;
    if (snap.in_town) {
        // A quest may have taken the party to a later act during the trip.
        if (leader && going_home_ && snap.level_id != d2d::rules::level_ids::kRogueEncampment) {
            graph_.refresh(*snap.world->game_data);
            static_cast<void>(travel(snap, decision, d2d::rules::level_ids::kRogueEncampment));
            return;
        }
        going_home_ = fleeing_ = false;
        return;
    }
    auto& world = *snap.world;
    const auto& hero = *world.actor;
    const int life = percent(snap.life, snap.max_life);
    if (life <= exit_life(snap.difficulty)
        || (life <= retreat_life(snap.difficulty) && fighter_.threats(world, 10.f) > 0)) {
        going_home_ = fleeing_ = true;
    }
    survive(snap, decision, true);
    if (!fleeing_) return;
    phase_ = Phase::travel;
    status_.objective = "Retreat to town";
    if (hero.pmode >= 0 || hero.held || no_way_home(world)) return;
    const auto pair = hero.portal_pair;
    if (pair < world.portal.size() && pair + 1 < world.portal.size() && world.portal[pair].level == world.level
        && world.portal[pair + 1].level && d2d::game::in_town(world.portal[pair + 1].level)) {
        if (hero.take_portal != int(pair) && ticks_ - portal_asked_ >= 5) {
            portal_asked_ = ticks_;
            decision.commands.emplace_back(cmd::Interact{ -2000 - int(pair) });
        }
        return;
    }
    if (ticks_ - portal_at_ <= 75) return;
    for (const auto& item : snap.items) {
        if (item.location != d2d::d2s::item_location::kStored || item.panel != d2d::d2s::item_panel::kInventory || item.id < 0) continue;
        if (item.code != "tsc" && !(item.code == "tbk" && item.quantity > 0)) continue;
        portal_at_ = ticks_;
        decision.commands.emplace_back(cmd::UseItem{ item.id });
        return;
    }
    if (leader) {
        graph_.refresh(*world.game_data);
        static_cast<void>(travel(snap, decision, town_of_act(snap.act)));
        return;
    }
    status_.objective = "Retreat blocked: no portal";
}

// Potions, and out of the game before it's too late.
void Brain::survive(const Snapshot& snap, Decision& decision, bool independent) {
    if (snap.in_town) return;
    const int life = percent(snap.life, snap.max_life), mana = percent(snap.mana, snap.max_mana);
    if (life <= 40 && ticks_ - heal_at_ >= kRejuvTicks && drink(snap, decision, false, false, true)) { heal_at_ = ticks_; return; }
    const int leave_at = exit_life(snap.difficulty);
    const bool split_trip = snap.world && snap.world->split_levels && snap.world->runner_id >= 0;
    if (!independent && !split_trip && life <= leave_at && (snap.world == nullptr || (fighter_.threats(*snap.world, 10.f) > 0
                                                       && !(status_.mode == Mode::leveling && worth_staying(*snap.world, errand_))))) {
        ++status_.chickens;
        note_danger(snap);
        ++setbacks_;
        restart(decision, "Chicken");
        phase_ = Phase::chicken;
        return;
    }
    // Back through a portal while there's time: what's dead stays dead, as it doesn't in a new game. Already on the way
    // home, for potions say, too: that waits till no one's near.
    const bool farming = status_.mode == Mode::farming && snap.difficulty >= 2 && snap.level >= kEndgameLevel;
    if (!independent && life <= retreat_life(snap.difficulty) && !fleeing_ && snap.world && !no_way_home(*snap.world)
        && (status_.mode == Mode::leveling || (farming && potion_count(snap, true) == 0))
        && fighter_.threats(*snap.world, 10.f) > 0 && has_portal(*snap.world)) {
        going_home_ = fleeing_ = true;
        walker_.reset();
    }
    // What two heal adds up; early on there are too few of them, and no gold for more.
    // In Hell a single pack can take a farmer from yellow to the
    // emergency exit before a slow healing potion has time to work.
    const bool hurry = life <= (farming ? 65 : 50) && snap.level >= kEndgameLevel;
    const int heal_below = farming ? 85 : snap.level >= kEndgameLevel ? 70 : 65;
    if (life <= heal_below && ticks_ - heal_at_ >= (hurry ? kPotionTicks / 3 : kPotionTicks)
        && drink(snap, decision, true, false, false)) heal_at_ = ticks_;
    else if (ticks_ - guard_heal_at_ >= kPotionTicks && heal_guard(snap, decision)) guard_heal_at_ = ticks_;
    if (mana <= 25 && ticks_ - mana_at_ >= kPotionTicks && drink(snap, decision, false, true, false)) mana_at_ = ticks_;
}

void Brain::spend_points(const Snapshot& snap, Decision& decision) {
    if (snap.stat_points > 0)
        if (const int stat = next_stat(snap); stat >= 0) decision.commands.emplace_back(cmd::StatPoint{ stat, 1 });
    if (snap.skill_points > 0) {
        // Past the endgame level but with the reset still to come, the leveling plan goes on, and with
        // none to come till it's full: a Paladin with one point in Blessed Hammer threw that instead of
        // its Zeal and Holy Fire.
        const bool endgame = status_.build == Build::endgame
            || (status_.build == Build::automatic && snap.level >= endgame_level(snap) && misspent_points(snap) < kMisspent);
        int skill = next_skill_index(snap, endgame);
        if (skill < 0 && !endgame && status_.build == Build::automatic && snap.level >= endgame_level(snap)) skill = next_skill_index(snap, true);
        if (skill >= 0) decision.commands.emplace_back(cmd::SkillPoint{ skill });
    }
}

bool Brain::wants_town(const Snapshot& snap) const {
    return trips_.due(needs_town(snap), ticks_);
}

bool TownTrips::due(unsigned needs, int now) const {
    return now - last >= ((needs & ~unmet) != 0 ? kAgainTicks : kAgainTicks << std::min(futile, 4)) && needs != 0;
}

void TownTrips::made(unsigned needs, int now) {
    last = now;
    unmet = needs;
    futile = needs != 0 ? futile + 1 : 0;
}

unsigned Brain::needs_town(const Snapshot& snap) const {
    unsigned needs = 0;
    const auto& world = *snap.world;
    const auto& character = world.actor->character;
    const auto wealth = snap.gold + character.stats.get(d2d::d2s::kGoldBank);
    if (potion_count(snap, true) < 2 && wealth > 150) needs |= TownTrips::kHealing;
    if (casts_spells(world) && potion_count(snap, false) == 0 && percent(snap.mana, snap.max_mana) < 30 && wealth > 400) needs |= TownTrips::kMana;
    for (const auto& item : character.items)
        if (item.location == place::kEquipped && item.max_durability > 0 && !item.ethereal && item.durability * 5 < item.max_durability && wealth > 100) needs |= TownTrips::kSmith;
    if (free_cells(world) < 8)
        for (const auto& item : character.items)
            if (item.location == place::kStored && item.panel == d2d::d2s::item_panel::kInventory)
                if (const auto fate = fate_of(world, item); fate == ItemFate::sell || fate == ItemFate::stash) { needs |= TownTrips::kBags; break; }
    if (snap.merc_hired && snap.merc_dead && !polearm_lacks_guard(world) && affords_revival(snap, town_.short_lives)) needs |= TownTrips::kGuard;      // as hiring has it (town.cpp)
    return needs;
}

// What's on the floor and worth having, once no one's about.
bool Brain::loot(const Snapshot& snap, Decision& decision) {
    auto& world = *snap.world;
    if (world.loot.ground_level != world.level) return false;
    // By where it lies: a room that wakes gives what's on its floor new ids (World::ground_expiry_frame), and a potion
    // over a gap in the Arcane Sanctuary was gone for again each time, till a new game.
    const auto spot_of = [&](float spot_x, float spot_y) { return std::tuple(world.level->id, int(spot_x * 5), int(spot_y * 5)); };
    int item = -1, gold = 0;
    float item_x = 0, item_y = 0, nearest = kLootRadius;
    for (const auto& lying : world.loot.ground) {
        if (left_items_.contains(spot_of(lying.x, lying.y)) || lying.put_down) continue;
        if (errand_.kind == Errand::Kind::pick && lying.item.code == errand_.code) continue;       // pick()'s, which makes room for it
        const float off = std::hypot(lying.x - snap.x, lying.y - snap.y);
        // The one it's on its way to stays the one, though the way there leads round a wall.
        if (lying.id == loot_item_) { item = lying.id; gold = lying.gold; item_x = lying.x; item_y = lying.y; nearest = off; break; }
        if (off >= nearest) continue;
        if (lying.gold > 0 ? off > 9.f || (lying.gold < snap.level * 4 && off > 3.f) || left_to_follower(world, lying.x, lying.y, snap.gold) : !worth_picking(world, lying.item) && !polearm_wanted(world, lying.item)) continue;
        nearest = off;
        item = lying.id;
        gold = lying.gold;
        item_x = lying.x; item_y = lying.y;
    }
    if (item < 0) { loot_item_ = -1; return false; }
    phase_ = Phase::loot;
    if (item != loot_item_) { loot_item_ = item; loot_ticks_ = 0; walker_.reset(); }
    if (++loot_ticks_ > 400) { left_items_.insert(spot_of(item_x, item_y)); return false; }
    if (nearest > 1.5f && walker_.to(world, decision.commands, item_x, item_y, 1.f) == Walker::State::walking) {
        if (loot_ticks_ > 1 || walker_.left() < 2.f * kLootRadius) return true;
        decision.commands.clear();                                // across a river or a wall: not worth the way
        walker_.reset();
        left_items_.insert(spot_of(item_x, item_y));
        return false;
    }
    if (nearest > 3.f || (nearest > 1.5f && !walker_.reached())) { left_items_.insert(spot_of(item_x, item_y)); return false; }
    if (loot_ticks_ % 12 == 1) {
        if (gold > 0) decision.commands.emplace_back(cmd::Move{ item_x, item_y, true });
        else if (const auto found = std::ranges::find(world.loot.ground, item, &d2d::game::Loot::GroundItem::id); found != world.loot.ground.end()
                 && !is_potion(found->item.code) && found->item.code != "tsc" && found->item.code != "isc"      // the belt's, or a tome's
                 && room_in(world, d2d::d2s::item_panel::kInventory, found->item).first < 0) {
            if (!make_way(world, found->item, decision.commands, dear_loot(world, found->item))) left_items_.insert(spot_of(item_x, item_y));
            return true;                                          // a thing at a time
        } else decision.commands.emplace_back(cmd::Pickup{ item, false });
        loot_ticks_ += 24;                                        // a dozen goes at the most
    }
    return true;
}

namespace {

// Whether a hero alone in Nightmare is short of the purse to go on to Hell with, and of what his fallen guard costs.
bool wants_gold(const Snapshot& snap) {
    constexpr int kOwnPurse = 200;                                // gold a level
    const auto& world = *snap.world;
    const bool fallen = snap.difficulty == 1 && snap.merc_hired && snap.merc_dead && guard_for_insight(world);
    const std::int64_t guard = fallen ? revival_price(world) + trip_cost(world.actor->character.stats) : 0;
    return gold_each(world) < std::int64_t(snap.level) * kOwnPurse + guard;
}

}  // namespace

bool runner_away(const d2d::game::World& world) {
    return world.split_levels && world.runner_id >= 0 && world.actor->id != world.runner_id;
}

// What a leader with nothing left to do but leave the game does while a runner's away: Baal, else any good ground.
// Going for her too, it was there first in 20 of 21 games, and the new game it then asked for called the runner back.
Errand Brain::meanwhile(const Snapshot& snap, const Errand& story) {
    using Kind = Errand::Kind;
    auto& world = *snap.world;
    if (!runner_away(world)) plays_on_ = false;
    if (!plays_on_ || (story.kind != Kind::none && story.kind != Kind::next_difficulty && story.kind != Kind::previous_difficulty)) return story;
    const auto baal = farm_errand(world, "baal", slain_, cleared_);
    const bool open = baal.kind != Kind::none && (world.level->id == baal.level || next_hop_to(world, graph_, baal.level, true).kind != Hop::Kind::none);
    return open && !given_up_.contains(baal.label) ? baal : Errand{ .kind = Kind::level_up, .label = "Waiting for the runner" };
}

// d2d's own (game.exe has no offline party): Normal's Countess drops Tal and Eth. From level 17, when Stealth can be
// worn, till Act 5, the party goes back for her from town while some are short, a new game each time; `story` once
// it's done. Nightmare's drops Sol: for her too, once the leader's guard only waits for Insight's runes.
// Short of a Ral, a Tir or a Tal of those, or of Ancients' Pledge's, it goes back to Normal's first. Alone for Insight's only: Stealth's trips
// cost a lone hero more than they gave, but one without Insight spends half his gold on mana. One back from Hell for gold,
// short of a Spirit's runes, earns it from Nightmare's: 6,100 gold a minute there, 5,100 on the ground outside.
Errand Brain::rune_run(const Snapshot& snap, const Errand& story) {
    constexpr int kStealthLevel = 17, kStealthRuns = 6, kInsightRuns = 10, kLowRuns = 8, kPledgeRuns = 4, kGoldRuns = 30;
    using Kind = Errand::Kind;
    auto& world = *snap.world;
    const bool normal = snap.difficulty == 0;
    if (snap.difficulty > 1 || snap.level < kStealthLevel || !world.actor->character.expansion) return story;
    const auto countess = farm_errand(world, "countess", slain_, cleared_);
    // One of her kills in three has the Ral a shield waits for. A Paladin killed her eight times, 50 minutes, without one.
    const bool lows_short = rune_runs_[2] < kLowRuns && (insight_low_runes_short(world) || (rune_runs_[2] < kPledgeRuns && pledge_low_runes_short(world)));
    const bool fetching = normal && (rune_run_ ? rune_kind_ == 2 : story.kind == Kind::next_difficulty && lows_short);
    if (world.players.size() < 2 && normal && !fetching) return story;
    const bool guards = !normal && insight_runes_short(world);
    const bool earning = !normal && !guards && world.players.size() < 2 && (rune_run_ ? rune_kind_ == 3 : story.kind == Kind::next_difficulty && wants_gold(snap));
    const std::size_t kind = fetching ? 2 : normal ? 0 : earning ? 3 : 1;
    const int most = fetching ? kLowRuns : normal ? kStealthRuns : earning ? kGoldRuns : kInsightRuns;
    int& runs = rune_runs_[kind];
    const bool runes_short = fetching ? lows_short : normal ? stealth_runes_short(world) > 0 : guards
        || (earning && ((rune_run_ && !snap.in_town) || (wants_gold(snap) && spirit_runes_short(world))));
    if (rune_run_ && given_up_.contains("Countess")) { rune_run_ = false; ++runs; }
    if (rune_run_ && (runs >= most || !runes_short)) rune_run_ = false;
    if (rune_run_ && rune_kind_ != kind) rune_run_ = false;                    // another difficulty's: it would never count here
    if (countess.kind == Kind::none) return rune_run_ ? Errand{} : story;      // dead: her loot, then a new game
    if (rune_run_) return countess;
    const bool errand_in_hand = story.kind == Kind::talk || story.kind == Kind::use || story.kind == Kind::pick;
    // Without her waypoint there it would be sent straight back, for ever.
    const int marsh = d2d::game::waypoint_index(*world.game_data, d2d::rules::level_ids::kBlackMarsh);
    if (!normal && lows_short && marsh >= 0 && world.actor->character.header.waypoint(0, marsh) && snap.in_town && !errand_in_hand) return { .kind = Kind::previous_difficulty, .label = "Back to Normal for runes" };
    if (given_up_.contains(countess.label) || runs >= most || (normal && !fetching && snap.act >= 4)) return story;
    if (errand_in_hand || !waypoint_lit(world, d2d::rules::level_ids::kBlackMarsh) || !runes_short) return story;
    if (!snap.in_town) return fetching ? Errand{} : story;       // by Baal's body: a new game, which begins in town
    rune_run_ = true;
    rune_kind_ = kind;
    return countess;
}

// The polearm the leader carries for Insight goes to Larzuk before a difficulty's left behind, or back to him from the
// next: a new game in his town, whose chores see to it (town.cpp). `story` when there's none, or he's owed nothing.
Errand Brain::socket_run(const Snapshot& snap, const Errand& story) {
    constexpr int kSocketGames = 3;
    using Kind = Errand::Kind;
    const auto& world = *snap.world;
    if (socket_games_ >= kSocketGames || socketing_base(world) < 0) return story;
    if (story.kind == Kind::next_difficulty && sockets_waiting(world, snap.difficulty)) {
        awaiting_sockets_ = true;
        if (snap.in_town && snap.act != 4) return { .kind = Kind::reach, .label = "Larzuk's sockets", .level = d2d::rules::level_ids::kHarrogath };
        return {};
    }
    const bool errand_in_hand = story.kind == Kind::talk || story.kind == Kind::use || story.kind == Kind::pick;
    if (snap.difficulty > 0 && snap.in_town && !errand_in_hand && sockets_waiting(world, snap.difficulty - 1))
        return { .kind = Kind::previous_difficulty, .label = "Back to Larzuk" };
    return story;
}

// Alex's: a shield's worth in Hell is its resistances, not its defense. Heroes there had Ral, Ort and Tal in the bags,
// 100,000 gold, resistances under 0 and nothing with three sockets: from character level 20 only Normal's shops have
// plain ones. Fara has a Large and a Kite Shield each game, new ones every time, the maps as they were.
// Before leaving Normal, and later whenever the runes are there. Nothing when there's no need, or no way there.
std::optional<Errand> Brain::shield_run(const Snapshot& snap, const Errand& story) {
    constexpr int kShieldGames = 25;                             // nine seconds each; one in five has one with three
    // Gold a hero, a level squared: base_purchase leaves four of it. There are shops in each town on the way.
    constexpr std::int64_t kToSetOut = 6, kToGoOn = 5;
    using Kind = Errand::Kind;
    const auto& world = *snap.world;
    const bool errand_in_hand = story.kind == Kind::talk || story.kind == Kind::use || story.kind == Kind::pick;
    if (shield_games_ >= kShieldGames || rune_run_ || errand_in_hand || given_up_.contains(kFara)) return std::nullopt;
    if (snap.difficulty == 0 ? story.kind != Kind::next_difficulty : !snap.in_town) return std::nullopt;
    const int gate = d2d::game::waypoint_index(*world.game_data, d2d::rules::level_ids::kLutGholein);
    if (gate < 0 || !world.actor->character.header.waypoint(0, gate)) return std::nullopt;
    const bool under_way = std::exchange(shield_trip_, false);
    if (gold_each(world) < std::int64_t(snap.level) * snap.level * (under_way ? kToGoOn : kToSetOut) || !shield_base_short(world)) return std::nullopt;
    shield_trip_ = true;
    if (!snap.in_town) return Errand{};                          // by Baal's body: a new game, which begins in town
    if (snap.difficulty > 0) return Errand{ .kind = Kind::previous_difficulty, .label = "Back to Normal for a shield" };
    if (snap.act != 1) return Errand{ .kind = Kind::reach, .label = kFara, .level = d2d::rules::level_ids::kLutGholein };
    shield_game_ = true;
    return Errand{};                                              // nothing there today: a new game
}

// Hell waits for level 70 and a full purse, in a party: two that went at 61 spent 270,000 gold and more in 100,000
// ticks, and then died over a thousand times there with broken gear and no coin. One that's run dry goes back to earn
// some where it wins. The levels come from Baal, again and again: that pays three times what the ground outside does.
// The gold doesn't, what with the dead and the potions. A hero alone goes at 66: over 200 minutes from the same saves,
// three of four gained 25 to 45% more experience a minute than by going at once (at 61 or 62) and the fourth 5%, and got
// as far in Hell or further, for a third to a half of the flights.
Errand Brain::hell_run(const Snapshot& snap, const Errand& story) {
    constexpr int kHellLevel = 70, kOwnHellLevel = 66, kFullPurse = 300, kEmptyPurse = 50;        // gold a hero, a level
    using Kind = Errand::Kind;
    auto& world = *snap.world;
    const std::int64_t each = gold_each(world);
    const bool alone = world.players.size() < 2;
    if (alone) {
        // Before the levels, the gold: a Barbarian of 48 with 74 gold and everything he wore broken fled Nightmare's
        // first act 60 times in three hours. An easier game's monsters he can beat with a stick. Back from Hell he earns
        // it in Nightmare: still broke on coming there, he went on down to Normal, where a level 70 finds next to nothing.
        const bool earns_here = story.kind == Kind::next_difficulty && snap.difficulty == 1 && snap.level >= kOwnHellLevel;
        if (snap.difficulty > 0 && !earns_here && !earning_at_countess() && broke_ && snap.in_town && town_done_ && story.kind != Kind::talk && story.kind != Kind::use && story.kind != Kind::pick)
            return { .kind = Kind::previous_difficulty, .label = "An easier game for gold" };
    }
    const int hell_level = alone ? kOwnHellLevel : kHellLevel;
    if (story.kind == Kind::next_difficulty && snap.difficulty == 1 && snap.level < hell_level) {
        const auto run = farm_errand(world, "baal", slain_, cleared_);
        const bool open = run.kind == Kind::none || world.level->id == run.level || next_hop_to(world, graph_, run.level, true).kind != Hop::Kind::none;
        if (open && !given_up_.contains(run.label)) return run;
        return { .kind = Kind::level_up, .label = "Level up", .count = hell_level };
    }
    if (alone) {
        // And the price of the guard who holds Insight: without his mana an Amazon spent 80,000 gold an hour on potions,
        // and never had the 39,000 he costs. With both, over 14 games of 150 minutes a way from Hell: a third more
        // experience, two trips down, not ten, and as many emergency exits.
        if (story.kind == Kind::next_difficulty && wants_gold(snap)) return { .kind = Kind::level_up, .label = "Earning gold" };
        return story;
    }
    if (story.kind == Kind::next_difficulty && snap.difficulty == 1 && each < std::int64_t(snap.level) * kFullPurse)
        return { .kind = Kind::level_up, .label = "Earning gold" };
    const bool errand_in_hand = story.kind == Kind::talk || story.kind == Kind::use || story.kind == Kind::pick;
    if (snap.difficulty == 2 && snap.in_town && town_done_ && !errand_in_hand && each < std::int64_t(snap.level) * kEmptyPurse)
        return { .kind = Kind::previous_difficulty, .label = "Back to Nightmare for gold" };
    return story;
}

// Duriel's lair has no dead to raise. His skeletons gone, a Necromancer alone threw Teeth of one point at him, came
// back from town as he was and threw more, for half an hour and longer on every other map. So he leaves with the last of
// them, raises a new army where there are monsters, and goes back in; Duriel keeps his wounds. Baal's chamber has none
// either: six skeletons fell in its first minute and he stayed till he fled the game. Diablo's the same, once
// all in his Sanctuary are dead and their corpses used, but with nothing else to bring him down he's left however
// little life he has. Baal's throne has dead enough till the last wave, whose five leave none: there he goes once the
// skeletons and the corpses in reach are spent and something still stands. Two lone Necromancers stood before one Minion of
// Destruction for most of an hour. The same at Diablo's seals, where one stood for 90 minutes with none: with this he was
// in Act 5 on four maps of four after 66 to 116 minutes, without it on none after 149. His portal's the short way to the Keep above, and back to that Minion: he went to and
// fro by it till he takes the stairs' side (muster_from_). `story` else.
Errand Brain::muster(const Snapshot& snap, const Errand& story) {
    using Kind = Errand::Kind;
    constexpr int kSpent = 10;                                    // percent of his life: he's finished off as it is
    constexpr float kThroneReach = 20.f, kRaiseReach = 8.f;       // cells: the wave that's out, wherever he stands, and as far as he raises (Fighter::raise)
    const auto& world = *snap.world;
    const auto army = world.players.size() < 2 ? army_of(world) : Army{};
    const bool no_dead = story.level == d2d::rules::level_ids::kDurielsLair || story.level == d2d::rules::level_ids::kWorldstoneChamber
        || (story.level == d2d::rules::level_ids::kChaosSanctuary && story.monster == d2d::rules::TerrorQuest::kDiablo);
    const bool seals = story.level == d2d::rules::level_ids::kChaosSanctuary && !no_dead;
    const bool throne = story.level == d2d::rules::level_ids::kThroneOfDestruction || seals;
    if (army.alive >= army.most || (story.kind != Kind::kill && !seals) || (!no_dead && !throne)) { mustering_ = false; return story; }
    muster_from_ = story.level;
    if (throne && world.level->id == story.level) {
        const bool corpses = std::ranges::any_of(world.fight.monsters, [&](const auto& corpse) {
            return corpse.usable_corpse() && std::hypot(corpse.unit.x - world.actor->player.x, corpse.unit.y - world.actor->player.y) <= kRaiseReach
                && world.fight.corpse_takes(d2d::rules::ServerStartFunction::kRaiseSkeleton, corpse); });
        if (army.alive == 0 && !corpses && !going_home_ && has_portal(world) && fighter_.hostiles(world, kThroneReach) > 0) {
            mustering_ = going_home_ = fleeing_ = true;
            walker_.reset();
        }
        return story;
    }
    if (world.level->id == story.level) {
        const int boss = quarry(world, story.monster);
        if (army.alive == 0 && !going_home_ && boss >= 0 && has_portal(world)
            && (story.monster == d2d::rules::TerrorQuest::kDiablo || percent(world.fight.monsters[std::size_t(boss)].hit_points, world.fight.monsters[std::size_t(boss)].stats.hit_points) > kSpent)) {
            mustering_ = going_home_ = fleeing_ = true;
            walker_.reset();
        }
        return story;
    }
    if (army.alive * 5 < army.most * 4 && !throne) mustering_ = true;
    return mustering_ ? Errand{ .kind = Kind::level_up, .label = "New skeletons" } : story;
}

Errand Brain::next(const Snapshot& snap) {
    using Kind = Errand::Kind;
    auto& world = *snap.world;
    const auto skip = [&](const Errand& errand) { return given_up_.contains(errand.label); };
    if (status_.mode == Mode::farming) {
        // More than this character can take: gear and gold from somewhere easier, then another go.
        // Only setbacks on the farm count. A bad gearing trip must
        // neither postpone the return nor count against the next attempt.
        if (farm_difficulty_ > snap.difficulty || ticks_ < gear_up_till_) setbacks_ = 0;
        else if (setbacks_ >= 3) {
            setbacks_ = 0;
            gear_up_till_ = ticks_ + kGearUpTicks;
        }
        if (ticks_ < gear_up_till_) {
            // A difficulty down, where the elements bite less: it's behind this character already.
            if (farm_difficulty_ < 0 && snap.difficulty > 0) return { .kind = Kind::previous_difficulty, .label = "Gearing up" };
            farm_locked_ = true;
            return { .kind = Kind::level_up, .label = "Gearing up" };
        }
        if (farm_difficulty_ > snap.difficulty) return { .kind = Kind::next_difficulty, .label = "Back to the farm" };
        farm_difficulty_ = -1;
        auto run = farm_errand(world, status_.farm_target, slain_, cleared_);
        const bool here = run.kind == Kind::none || run.level == 0 || world.level->id == run.level;
        farm_locked_ = !here && (skip(run) || next_hop_to(world, graph_, run.level, true).kind == Hop::Kind::none);
        if (!farm_locked_) return run;
        // Not open to this character yet: the story till it is.
    }
    auto errand = next_errand(world, skip);
    if (errand.kind == Kind::finished || (errand.kind == Kind::next_difficulty && snap.difficulty >= 2)) {
        status_.mode = Mode::farming;
        status_.farm_target = std::string(farm_after_story(status_, world.players.size()));
        farm_locked_ = false;
        const auto run = farm_errand(world, status_.farm_target, slain_, cleared_);
        return skip(run) ? Errand{} : run;
    }
    if (runner_away(world)) rune_run_ = false;                   // no errand that takes a game of its own
    else {
        errand = socket_run(snap, errand);
        if (errand.kind != Kind::previous_difficulty && errand.kind != Kind::none)
            if (const auto shields = shield_run(snap, errand)) return *shields;
        if (errand.kind != Kind::previous_difficulty && errand.kind != Kind::none) errand = rune_run(snap, errand);
        if (errand.kind == Kind::next_difficulty)                // the runes are in
            if (const auto shields = shield_run(snap, errand)) return *shields;
    }
    if (errand.kind != Kind::none && errand.kind != Kind::previous_difficulty) errand = hell_run(snap, errand);
    if (errand.kind == Kind::none || errand.kind == Kind::previous_difficulty) return errand;
    errand = muster(snap, errand);
    // Too many close calls on the way: a level first.
    if (grind_to_ <= snap.level || ticks_ > grind_till_) grind_to_ = 0;
    // Not a Nightmare party on its last two acts: a level took it 50,000 ticks and more back in Act 3.
    // Nor a hero alone on Normal's: 13 of 14 were in Act 5 after 250 minutes with that level, all of them without it.
    if (grind_to_ > 0 || (snap.act >= 3 && snap.difficulty == (world.players.size() > 1 ? 1 : 0))) setbacks_ = 0;
    if (setbacks_ >= 3) { setbacks_ = 0; grind_to_ = snap.level + 1; grind_till_ = ticks_ + training_ticks(snap.difficulty, world.players.size() < 2); }
    if (grind_to_ > 0 && errand.kind != Kind::level_up && errand.kind != Kind::talk && errand.kind != Kind::use && errand.kind != Kind::pick)
        errand = { .kind = Kind::level_up, .label = "Level up", .count = grind_to_ };
    // Broke and out of potions it only dies again, and stays broke: gold from somewhere it's strong first.
    // With its loot sold, though: parties went on for coins with 45,000 gold's worth in their bags, or for one
    // follower's two potions. Once there's enough for what it lacks and half as much again, it goes to buy that.
    constexpr int kBrokeFromLevel = 18, kBrokeUnder = 20;                       // gold a hero, a level
    const std::int64_t each = gold_each(world);
    const bool poor = snap.level >= kBrokeFromLevel && (broke_ || each < std::int64_t(snap.level) * kBrokeUnder);
    if (const std::int64_t cost = poor ? supplies_cost(world) : 0; cost == 0) {
        broke_ = false;
        loot_worth_ = -1;
    } else {
        if (loot_worth_ < 0 || ticks_ % 25 == 0) loot_worth_ = loot_worth(world);
        const bool pays = (each * std::ssize(world.players) + loot_worth_) * 2 >= cost * 3;
        if (pays && !snap.in_town && !going_home_ && !no_way_home(world) && (broke_ || ticks_ - trips_.last >= TownTrips::kAgainTicks)) { going_home_ = true; walker_.reset(); }
        broke_ = !pays;
    }
    if (broke_ && !earning_at_countess() && errand.kind != Kind::talk && errand.kind != Kind::use && errand.kind != Kind::pick)
        errand = { .kind = Kind::level_up, .label = "Earning gold" };
    // The party's resets: a trip to Akara from town, by waypoint.
    if (snap.in_town && respec_trips_ < 3 && status_.build == Build::automatic && world.level->id != d2d::rules::level_ids::kRogueEncampment
        && next_hop_to(world, graph_, d2d::rules::level_ids::kRogueEncampment, false).kind == Hop::Kind::waypoint && party_wants_respec(world))
        return { .kind = Kind::reach, .label = "Akara: skills reset", .level = d2d::rules::level_ids::kRogueEncampment };
    if (world.level->id == d2d::rules::level_ids::kRogueEncampment && errand_.label == "Akara: skills reset") ++respec_trips_;
    return errand;
}

void Brain::field(const Snapshot& snap, Decision& decision) {
    using Kind = Errand::Kind;
    auto& world = *snap.world;
    const auto& lead = *world.actor;
    const auto errand = meanwhile(snap, next(snap));
    if (errand.kind != errand_.kind || errand.label != errand_.label || errand.level != errand_.level || errand.object != errand_.object || errand.npc != errand_.npc) {
        stage_ = tries_ = wait_ = errand_ticks_ = 0;
        walker_.reset();
        trail_.clear();
    }
    errand_ = errand;
    ++errand_ticks_;
    status_.objective = errand.kind == Kind::level_up && errand.count > 0 ? std::format("Level up to {}", errand.count) : std::string(errand.label);
    phase_ = status_.mode == Mode::farming && !farm_locked_ ? Phase::farm : Phase::quest;

    if (snap.in_town) {
        if (going_home_) going_home_ = fleeing_ = town_done_ = false;
        // He came home with the fight's aura on, and ran each errand without Vigor, a hundred trips and more.
        fighter_.tend_aura(world, decision.commands, false);
        if (!town_done_) {
            phase_ = Phase::town;
            share_supplies(world);
            if (!tick_town(town_, snap, status_, decision)) return;
            town_done_ = true;
            trips_.made(needs_town(snap), ticks_);
            reset_town(town_);
            walker_.reset();
        }
        run(snap, decision, errand);
        return;
    }
    // The quest items that want the hand to themselves.
    const bool own_hand = errand.kind == Kind::cube || errand.kind == Kind::orifice || errand.kind == Kind::orb || errand.kind == Kind::forge;
    const bool hunting = errand.kind == Kind::clear || errand.kind == Kind::kill || errand.kind == Kind::level_up || errand.kind == Kind::wait;
    const int wanted = errand.kind == Kind::kill && world.level->id == errand.level ? quarry(world, errand.monster) : -1;
    const bool redeems = fighter_.redeems(world);
    if (!going_home_ && !redeems && !no_way_home(world) && errand.kind != Kind::none && wants_town(snap)) { going_home_ = true; walker_.reset(); }
    // Once the altar's touched there's no way home, and a party that came up dry lost there.
    if (!going_home_ && !stocked_ && !no_way_home(world) && errand.level == d2d::rules::level_ids::kArreatSummit && world.level->id == d2d::rules::level_ids::kAncientsWay && party_short_of_potions(world)) {
        stocked_ = going_home_ = true;
        walker_.reset();
    }
    if (!going_home_ && !baal_stocked_ && world.eve.baal_in && world.level->id == d2d::rules::level_ids::kThroneOfDestruction
        && errand.level == d2d::rules::level_ids::kWorldstoneChamber && fighter_.hostiles(world, 12.f) == 0 && party_short_of_potions(world)) {
        baal_stocked_ = going_home_ = true;
        walker_.reset();
    }
    if (going_home_) status_.objective = "Back to town";
    if (lead.pmode < 0 && stow_part(world, decision.commands)) return;
    if (!going_home_ && fighter_.buff(world, decision.commands, fighter_.hostiles(world, 12.f) > 0)) { phase_ = Phase::combat; return; }
    // Not while freed prisoners wait: a party killed all that was left in the Frigid Highlands first, 15,000 ticks.
    const bool sweep = errand.kind == Kind::clear && world.level->id == errand.level && !freed_waiting(world) && !straight_to_cages(snap, errand);
    // The Den counts as cleared at a death with every room's monsters up (World::den_count): its last one waits till they are.
    const bool holding = sweep && errand.quest == d2d::rules::DenQuest::kQuest && tries_ == 0 && !d2d::game::every_room_populated(world.fight.spawning, *world.level)
        && std::ranges::count_if(world.fight.monsters, &d2d::game::Monster::alive) <= 1;
    const bool leveling = errand.kind == Kind::level_up;
    // To the Countess for runes, past everyone on the way; on a party's other errands past what's deadly.
    const bool skips = rune_run_ || (!leveling && errand.kind != Kind::clear && follower_here(world)
                                     && deadly_near(world));
    // With a hero down she fights where she is, and no jump is allowed (Walker::jump): passing by left the fallen behind.
    const bool all_up = !rescue_here(world);
    const bool jumping = world.party_teleport && skips && all_up && !going_home_ && teleport_here(world) >= 0 && errand.level > 0 && world.level->id != errand.level;
    // Alex's: alone from Nightmare on she passes everyone by to the Viper Amulet, to the altar itself, and so to Khalim's
    // Brain. The vipers are immune to cold in Hell, and a third of her time there went on them and the Lost City's.
    constexpr int kBrainsLevel = 91;                              // Flayer Dungeon 3
    // So to the Summoner till he's near, 50 minutes of 150 without it, and with the staff to its tomb, 23.
    constexpr float kSummonerNear = 14.f;
    const bool to_summoner = errand.level == d2d::rules::level_ids::kArcaneSanctuary && errand.kind == Kind::kill
        && std::ranges::none_of(world.fight.monsters, [&](const auto& monster) {
               return monster.alive() && monster.type == errand.monster && std::hypot(monster.unit.x - lead.player.x, monster.unit.y - lead.player.y) < kSummonerNear; });
    // And once the staff's in, back through the Canyon to where it opens the way down: 27 minutes of 150 on foot. Not on
    // through the tomb: she came to its end with two dozen round her, four deaths in 12 games for one.
    const bool to_tomb = errand.operate == d2d::rules::operate_fn::kOrifice && (errand.kind == Kind::orifice || (errand.kind == Kind::wait && world.level->id != errand.level));
    const bool fetches = errand.level == d2d::rules::level_ids::kClawViperTempleLevel2 || errand.level == kBrainsLevel || to_summoner || to_tomb;
    // Not among the vipers: there she's off again however often, and stood up to them she died, five in 12 games for none.
    const bool stands_up = (to_summoner || to_tomb) && walker_.going_nowhere();
    const bool dashing = fetches && world.players.size() < 2 && snap.difficulty > 0 && all_up && !going_home_ && !stands_up && walker_.can_jump(world, true);
    walker_.set_jumps(jumping || dashing, dashing);
    // Beset on her way over the Sanctuary's narrow walks, or on the way home from a dash: off first, the portal after.
    constexpr float kTooShort = 4.f;                              // cells left to walk, for a jump along them
    const bool nearly_there = (to_summoner || to_tomb) && dashing && walker_.left() < kTooShort;
    // Pinned with no landing along her way, among the vipers too: there more of the time from her last hop till she left the
    // game went on casting where she stood than on anything else, 73 times in 12 games.
    const bool pinned = dashing && walker_.hemmed_in();
    const bool beset = (nearly_there || pinned || (fetches && going_home_ && !walker_.going_nowhere() && world.players.size() < 2 && snap.difficulty > 0)) && fighter_.hostiles(world, 3.f) > 0;
    if (beset && walker_.hop_off(world, decision.commands)) { phase_ = Phase::travel; return; }
    // A fight that led over the edge of the level is finished there: a Paladin after a Fallen went back at once, saw
    // it again, and changed levels 3,180 times.
    const bool on_spot = leveling && world.level->id == grind_spot(snap);
    if (on_spot) on_spot_at_ = ticks_;
    // The council's back in each new game, between a hero and Mephisto: alone in Nightmare they fought it every time, fled
    // and were broke. Past it 8 games of 24 were in Act 4 within 100 minutes, not 2, and the Durance came at 14 minutes, not 33.
    namespace ids = d2d::rules::level_ids;
    const bool past_council = world.players.size() < 2 && snap.difficulty > 0 && world.level->id == ids::kTravincal && errand.level == ids::kDuranceOfHateLevel3;
    const bool passing = jumping || dashing || past_council || (leveling ? !on_spot && ticks_ - on_spot_at_ > kOverEdgeTicks
                                              : status_.mode == Mode::farming && errand.level > 0 && world.level->id != errand.level);
    // Home as soon as no one's right on top, or a long fight is fought dry.
    const bool leaving = going_home_ && lead.pmode < 0 && (fleeing_ || fighter_.in_sight(world, 3.f) == 0);
    // On the way to a clear quest, stop only within melee engagement
    // range. The full sweep starts in the quest area.
    const bool melee = status_.mode == Mode::leveling && !casts_spells(world);
    const bool approach = melee && errand.kind == Kind::clear && !sweep;
    // No hop to make: she fights when she's hemmed in, or when they're a little way off where she waits for the Summoner.
    const bool stays = beset && nearly_there && (walker_.hemmed_in() || wait_ > 0);
    // What the errand is after is close by: to it, past all but those in the way. From pack to pack a party was led off
    // from the Tree of Inifuss, seven screens and two trips to town, before anyone touched it.
    constexpr float kCloseBy = 14.f;
    const bool close_by = errand.kind == Kind::operate && world.level->id == errand.level && world.players.size() > 1
        && std::ranges::any_of(world.level->npcs, [&](const auto& npc) {
               return npc.root == "objects" && npc.object_id == errand.object && std::hypot(npc.x - snap.x, npc.y - snap.y) < kCloseBy; });
    const float radius = stays ? 4.f : passing ? 1.5f : approach || close_by ? 4.f : hunting ? 11.f : 7.5f;
    // Fight through the nearby pack before chasing an elite beyond it.
    const bool seek_elites = leveling && !passing && (!melee || fighter_.hostiles(world, radius) == 0);
    if (redeems && !leaving) {
        fighter_.to_the_dead(world, walker_, decision.commands);
        phase_ = Phase::combat;
        return;
    }
    if (!leaving && wanted >= 0) {
        const auto& boss = world.fight.monsters[std::size_t(wanted)];
        const bool apart = !clear_line(*world.level, snap.x, snap.y, float(boss.unit.x), float(boss.unit.y), kWalkMask);
        const float off = std::hypot(float(boss.unit.x) - snap.x, float(boss.unit.y) - snap.y);
        if (stalemate_.over(boss.id, boss.hit_points, apart, off)) { restart(decision, "Out of everyone's reach: a new game"); return; }
    }
    // Dashing she hops out of reach before she fights: standing up to the first viper was five in six of the exits there.
    if (!leaving && !holding && (!dashing || walker_.hemmed_in() || stays) && fighter_.fight(world, walker_, decision.commands, radius, wanted, sweep, seek_elites)) { phase_ = Phase::combat; return; }
    if (!leaving && fighter_.raise(world, decision.commands)) { phase_ = Phase::combat; return; }
    // A pickup under way is finished, as a shrine or a chest is: the count changes with every step round a corner.
    const bool quiet = fighter_.in_sight(world, 8.f) == 0;
    if (!leaving && lead.pmode < 0 && (quiet || loot_item_ >= 0 || wayside_ >= 0)) {
        if (quiet && !own_hand && tidy_bags(snap, decision)) return;
        // An early Sorceress often runs dry clearing the Den. Return for mana and the skill reward first.
        const bool returning = snap.character_class == d2d::d2s::kSorceress && errand.kind == Kind::talk
            && errand.quest == d2d::rules::DenQuest::kQuest;
        if (!returning && !lead.held && (quiet || loot_item_ >= 0) && loot(snap, decision)) return;
        if (!returning && !lead.held && (quiet || wayside_ >= 0) && !going_home_ && !own_hand && wayside(snap, decision)) return;
    }
    if (going_home_) {
        phase_ = Phase::town;
        static_cast<void>(travel(snap, decision, town_of_act(snap.act)));
        return;
    }
    run(snap, decision, errand);
}

Decision Brain::tick(const Snapshot& snap) { return decide(snap, false); }

Decision Brain::decide(const Snapshot& snap, bool independent) {
    Decision decision;
    if (snap.world && snap.world->actor) snap.world->actor->autopiloted = enabled() && !paused();
    ++ticks_;
    status_.difficulty = snap.difficulty;
    status_.character_level = snap.level;
    const auto done = [&] {
        status_.phase = phase_;
        inspect(snap);
        decision.status = status_;
        return std::move(decision);
    };
    if (!status_.enabled) { status_.objective = "Off"; phase_ = Phase::idle; return done(); }
    if (status_.paused) { status_.objective = "Paused"; return done(); }
    if (snap.dead) {
        if (!was_dead_) { ++status_.deaths; setbacks_ += 2; note_danger(snap); }
        was_dead_ = true;
        phase_ = Phase::recover;
        status_.objective = "Died";
        // tick_level creates the corpse after processing resurrection. Let
        // it observe the transition to dead before an independent revive.
        if (!independent || (snap.world && snap.world->actor && snap.world->actor->pmode == d2d::game::kModeDD
            && snap.world->actor->last_pmode == d2d::game::kModeDD))
            decision.commands.emplace_back(cmd::Resurrect{});
        return done();
    }
    if (!independent && snap.world && snap.world->split_levels && snap.world->runner_id >= 0
        && !snap.in_town && (fleeing_ || percent(snap.life, snap.max_life) <= exit_life(snap.difficulty))) {
        protect_member(snap, decision);
        return done();
    }
    if (independent) {
        // No shared chores, quest advancement or session actions on this path.
        was_dead_ = false;
        phase_ = snap.in_town ? Phase::town : Phase::idle;
        status_.objective = snap.in_town ? "In town" : "Waiting";
        protect_member(snap, decision);
        return done();
    }
    if (was_dead_) {                               // up again in town: a new game lays the corpse there
        was_dead_ = false;
        restart(decision, "After the corpse");
        return done();
    }
    survive(snap, decision);
    if (decision.action == ClientAction::none) drink_stamina(snap, decision);
    if (decision.action == ClientAction::none) drink_ward(snap, decision);
    if (decision.action != ClientAction::none) return done();
    spend_points(snap, decision);
    if (!snap.running && ticks_ % 25 == 1) decision.commands.emplace_back(cmd::Run{ true });
    if (!snap.world) {                             // a made-up snapshot: the town's chores are all there is
        phase_ = snap.in_town ? Phase::town : Phase::idle;
        if (!snap.in_town) town_done_ = false;
        else if (!town_done_ && tick_town(town_, snap, status_, decision)) town_done_ = true;
        return done();
    }
    auto& world = *snap.world;
    if (ticks_ >= gear_gold_till_) { gear_gold_till_ = ticks_ + kGearGoldTicks; town_.gear_gold = -1; }
    if (const bool down = snap.merc_hired && snap.merc_dead; down != guard_down_) {
        guard_down_ = down;
        if (!down) guard_up_at_ = ticks_;
        else town_.short_lives = ticks_ - guard_up_at_ < kShortLife ? town_.short_lives + 1 : 0;
    }
    fighter_.tick();
    graph_.refresh(*world.game_data);
    if (snap.difficulty != difficulty_at_) { difficulty_at_ = snap.difficulty; dangers_.clear(); }
    for (const auto& monster : world.fight.monsters)
        if (monster.hit_points <= 0 && monster.align == 0) slain_.insert(monster.super >= 0 ? kSuperUnique + monster.super : monster.type);
    if (snap.level_id != level_at_) {
        const int came_from = std::exchange(level_at_, snap.level_id);
        // From one town to another by waypoint: this one's chores are still to do.
        if (snap.in_town && (errand_.label == "Akara: skills reset" || errand_.label == kFara)) { town_done_ = false; reset_town(town_); }
        stage_ = 0;
        if (visited_.insert(snap.level_id).second) still_ = 0;
        // Back to town after a fight, the same way out again is no standstill: over two levels it had emptied a party
        // was two minutes with nothing gained, and began a new game with everyone in its way alive again.
        if (snap.in_town) {
            const std::int64_t earned = world.actor->character.stats.get(d2d::d2s::kExp);
            if (earned > town_exp_) trail_.clear();
            town_exp_ = earned;
        }
        worn_.clear();
        walker_.reset();
        loot_item_ = -1;
        wayside_ = -1;
        if (!snap.in_town) { town_done_ = false; reset_town(town_); }
        const bool on_foot = !snap.in_town && !std::ranges::contains(d2d::rules::level_ids::kActTowns, came_from)
            && std::ranges::any_of(world.level->nearby, [&](const auto& neighbour) { return neighbour.level->id == came_from; });
        if (on_foot) fighter_.crossed();
        else fighter_.forget();
    }
    // Nothing gained and nowhere new for minutes on end: a new game shakes it off.
    const auto& seen = explored_[snap.level_id].rooms;
    // Potions come and go with nothing gained, and to and fro between two levels each has its own rooms.
    const auto things = std::ranges::count_if(snap.items, [](const ItemView& item) { return !is_potion(item.code); });
    const std::int64_t progress = world.actor->character.stats.get(d2d::d2s::kExp) * 64 + std::int64_t(things) + std::ranges::count(seen, true) * 7;
    if (const auto [known, fresh] = progress_.try_emplace(snap.level_id, progress); fresh || known->second != progress) { known->second = progress; still_ = 0; }
    // Ground not walked yet on this errand: a long way back over a known level is no standstill.
    if (trail_.emplace(snap.level_id, int(snap.x) / 8, int(snap.y) / 8).second) still_ = 0;
    // Nor is a long fight that wears a boss down: a party was out of the game with the last Ancient at a twelfth of his life.
    for (const auto& monster : world.fight.monsters) {
        if (!monster.alive() || monster.align != 0 || (monster.super < 0 && !world.game_data->monsters.types[std::size_t(monster.type)].boss_column)) continue;
        const auto [seen_at, fresh] = worn_.try_emplace(monster.id, monster.hit_points);
        if (fresh || seen_at->second - monster.hit_points <= monster.stats.hit_points / kWornShare) continue;
        seen_at->second = monster.hit_points;
        still_ = 0;
    }
    if (++still_ > kStillTicks) {
        still_ = 0;
        ++failures_[errand_.label];
        restart(decision, "Stuck: a new game");
        return done();
    }
    field(snap, decision);
    return done();
}

}  // namespace d2d::autopilot
