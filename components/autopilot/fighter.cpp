// SPDX-License-Identifier: GPL-3.0-or-later
#include "fighter.hpp"

#include "autopilot.hpp"
#include "gear.hpp"
#include "local_party.hpp"

#include <ai.hpp>
#include <character.hpp>
#include <d2s.hpp>
#include <d2s_items.hpp>
#include <level.hpp>
#include <monster_ids.hpp>
#include <per_level.hpp>
#include <quests_act5.hpp>
#include <uniques.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <tuple>
#include <utility>

namespace d2d::autopilot {

bool fighting_alone(const d2d::game::World& world) {
    if (!world.split_levels) return world.players.size() < 2;
    return std::ranges::none_of(world.players, [&](const auto& member) {
        return member.get() != world.actor && world.here(*member) && !member->ghost && !member->body;
    });
}

bool follower_here(const d2d::game::World& world) {
    return std::ranges::any_of(world.players, [&](const auto& member) {
        return member->offline_follower && (!world.split_levels || world.here(*member));
    });
}

bool rescue_here(const d2d::game::World& world) {
    return std::ranges::any_of(world.players, [&](const auto& member) {
        return (member->ghost || member->body) && (!world.split_levels || world.here(*member));
    });
}

namespace {

using d2d::game::Command;
using d2d::game::Monster;
using d2d::game::World;
namespace cmd = d2d::game::cmd;

constexpr int kAttackTicks = 12;            // an attack under way is asked for again after these
constexpr int kNoProgressTicks = 150;       // neither nearer nor hurt for this long: leave it
constexpr float kFarShot = 12.f;          // cells: at the one it's after, when there's no way nearer
constexpr int kIgnoreTicks = 750;
constexpr int kDrops = 4;
constexpr float kPackSpan = 4.f;            // cells: what's this near one that's dropped goes with it
constexpr int kTurns = 20, kTurnTicks = 5;  // so many changes of target or way, no more than these apart, and it's going back and forth
constexpr int kCommitTicks = 100;
constexpr int kLongFightTicks = 500;        // an ordinary one that kept three quarters of its life through these (a barricade's tower) isn't worth it
constexpr int kLongBossTicks = 1500;        // nor a champion or a unique through these
constexpr float kPartyRange = 6.f;          // cells: a party's leader shoots from no further
constexpr float kRaiserReach = 8.f;         // cells: one that raises the dead is gone for from this near
constexpr float kPressed = 3.f;             // cells: what's this near presses on the hero
constexpr float kCurseReach = 8.f;          // cells
constexpr float kSkeletonRange = 4.5f;      // cells: his skeletons turn back to him about six off (rules::necropet_think)
constexpr float kBehindReach = 5.f;         // cells: the skeletons he steps back behind
constexpr float kCorpseReach = 8.f;         // cells
constexpr float kCurseSpan = 1.2f;          // cells round its spot a curse of a few points takes
constexpr int kCageTicks = 250;             // between two Bone Prisons round one monster: 24 seconds each at most, fewer when struck
constexpr float kCageReach = 8.f;           // cells
constexpr int kCurseTicks = 25;             // between two curses
constexpr int kRaiseTicks = 10;             // between two skeletons, each a cast
constexpr int kCutOffTicks = 50;            // his skeletons at nothing for so long: they can't get there
constexpr int kGolemTicks = 125;            // between two golems, the last one dead
constexpr int kFieldTicks = 12;             // between two Static Fields
constexpr int kFieldAgainTicks = 75;        // and till she tries again to get near enough for one
constexpr float kFieldReach = 1.5f;         // cells: with less of it she'd stand in the boss's arms
constexpr float kFieldStep = 3.f;           // cells she steps in for one
constexpr float kBossFieldStep = 7.f;       // and for one on an act's boss
constexpr int kFirstLevels = 6;             // below it even the skeleton of one point is worth its corpse
constexpr int kManaAtHand = 4;              // mana potions a leader casts freely with
constexpr int kThrowPack = 4;               // a pack worth a javelin
constexpr int kPack = 3;                    // this many pressing is a pack
constexpr int kNearDeath = 25;              // percent of its life: a boss with less may fall any moment
constexpr int kFinishPart = 40, kFinishTicks = 100;     // one part in so many of a boss's life left, and how long he's left to another
constexpr int kFinishFind = 5;              // for no less magic find than this more
constexpr float kFinishSight = 15.f;        // cells: how far off he's looked for
constexpr float kFinishReach = 10.f;        // cells: a hero who shoots, this near, finishes it off
constexpr int kTraps = 5;                   // Skills.txt petmax, one list for every kind of trap
constexpr float kTrapPack = 3.f;            // cells: a trap's pack is what lies or stands this near its target
constexpr int kTrapPackOne = 3, kTrapPackTwo = 6;   // that many are worth one Death Sentry, and two
constexpr float kBlastReach = 2.f;          // cells: a corpse this near its foe a Death Sentry can use (10 subtiles, FUN_0056e390)
constexpr float kCryReach = 1.5f;           // cells: a War Cry strikes what's this near
constexpr float kWeakenReach = 1.1f;        // cells: a Battle Cry
constexpr float kShoutReach = 3.6f;         // cells: a shout reaches an ally this near
constexpr int kCryTicks = 15;               // between two cries, and what's left of a stun when the next is due
constexpr int kShoutTicks = 50;             // between two of the same shout
constexpr int kShoutLeftFighting = 3, kShoutLeft = 20;      // seconds left when one is due again, among monsters and not
constexpr float kStormRange = 1.6f;         // cells: inside his Hurricane
constexpr float kStormStart = 5.f;          // cells: a monster this near is worth one
constexpr float kForageReach = 5.f;         // cells: a corpse this near is searched
constexpr float kForageClear = 9.f;         // with no monster this near

int skill_named(const World& world, std::string_view name) {
    const auto found = world.game_data->skills.by_name.find(std::string(name));
    return found == world.game_data->skills.by_name.end() ? -1 : found->second;
}

bool learned(const World& world, const World::Player& hero, int skill) {
    const auto& ids = world.game_data->skills.class_ids[std::size_t(std::clamp(hero.character.character_class, 0, 6))];
    const auto found = std::ranges::find(ids, skill);
    return found != ids.end() && hero.character.stats.skills[std::size_t(found - ids.begin())] > 0;
}

bool learned(const World& world, int skill) { return learned(world, *world.actor, skill); }

// Points in Raise Skeleton make a Necromancer a summoner. Every one is born with the first (CharStats.txt's StartSkill).
bool summons(const World& world) {
    if (world.actor->character.character_class != d2d::d2s::kNecromancer) return false;
    const auto& ids = world.game_data->skills.class_ids[d2d::d2s::kNecromancer];
    const auto found = std::ranges::find(ids, skill_named(world, "Raise Skeleton"));
    const int points = found == ids.end() ? 0 : int(world.actor->character.stats.skills[std::size_t(found - ids.begin())]);
    return points > 1 || (points == 1 && world.actor->character.stats.get(d2d::d2s::kLevel) < kFirstLevels);
}

// His own the skill made, still standing.
int standing(const World& world, int skill) {
    return int(std::ranges::count_if(world.actor->pets, [&](const auto& pet) { return pet.skill == skill && pet.monster.alive(); }));
}

// Whether a summoner of the party's here has under half the skeletons he may.
bool skeletons_short(World& world) {
    auto& before = *world.actor;
    const bool found = std::ranges::any_of(world.players, [&](const auto& member) {
        if (!world.here(*member) || member->ghost || member->body) return false;
        world.act_as(*member);
        const auto army = army_of(world);
        return army.alive * 2 < army.most;
    });
    world.act_as(before);
    return found;
}

// A cage's door whose prisoners aren't up yet: the door's room can wake before theirs. Broken then it frees none of the
// five, and Rescue on Mount Arreat can't be done in that game. An Assassin alone broke one from afar in each of ten
// games running, an hour and a half. Beside it he may: whoever was in there is up or dead.
bool cage_asleep(const World& world, const Monster& door) {
    using Rescue = d2d::rules::RescueQuest;
    constexpr float kBeside = 4.f, kBehindIt = float(Rescue::kFreeReach) / 5.f;       // cells
    const auto& types = world.game_data->monsters.types;
    if (door.type < 0 || std::size_t(door.type) >= types.size() || types[std::size_t(door.type)].base != Rescue::kDoor) return false;
    return std::hypot(door.unit.x - world.actor->player.x, door.unit.y - world.actor->player.y) > kBeside
        && std::ranges::none_of(world.fight.monsters, [&](const Monster& prisoner) {
               return prisoner.cage >= 0 && prisoner.alive() && std::hypot(prisoner.unit.x - door.unit.x, prisoner.unit.y - door.unit.y) <= kBehindIt; });
}

bool hostile(const World& world, const Monster& monster) {
    return monster.align == 0 && monster.targetable() && !monster.ally_not_interact(*world.game_data, world.level->id) && !cage_asleep(world, monster);
}

bool is_trap(const World& world, int skill) { return world.game_data->skills.rows[std::size_t(skill)].srvdofunc == d2d::rules::ServerDoFunction::kTrap; }

// How far a trap takes aim, cells: its MonStats aip4, in subtiles (FUN_005ea3d0).
float trap_reach(const World& world, int skill) {
    const auto& monsters = world.game_data->monsters;
    const int type = monsters.row(world.game_data->skills.rows[std::size_t(skill)].summon);
    return type < 0 ? 0.f : float(monsters.types[std::size_t(type)].diff[0].aip[3]) / 5.f;
}

// Her standing traps that reach the monster, `only` that skill's or -1 any.
int traps_on(const World& world, const Monster& monster, int only = -1) {
    return int(std::ranges::count_if(world.actor->pets, [&](const auto& pet) {
        return (only < 0 ? is_trap(world, pet.skill) : pet.skill == only) && pet.monster.alive()
            && std::hypot(pet.monster.unit.x - monster.unit.x, pet.monster.unit.y - monster.unit.y) <= trap_reach(world, pet.skill); }));
}

// Whether another such trap is worth its cast: not a sixth, which takes away one that still shoots. A Death Sentry is
// for a pack, for its corpses. By what stands, not by the casts made: a spent trap goes (Wake of Fire's in 3.4 seconds,
// Lightning Sentry's in 12), and one the monster has left behind is no use.
// None in reach of a cage's door whose prisoners aren't up: her Wakes of Fire took aim at three doors of five by themselves.
bool lays(const World& world, const Monster& monster, int skill) {
    if (traps_on(world, monster) >= kTraps) return false;
    constexpr float kLaidOff = 2.f;                             // cells from the monster, at most about that
    const float reach = trap_reach(world, skill) + kLaidOff;
    if (std::ranges::any_of(world.fight.monsters, [&](const Monster& door) {
            return door.alive() && std::hypot(door.unit.x - monster.unit.x, door.unit.y - monster.unit.y) <= reach && cage_asleep(world, door); })) return false;
    if (skill != skill_named(world, "Death Sentry")) return true;
    const auto pack = std::ranges::count_if(world.fight.monsters, [&](const Monster& other) {
        return (hostile(world, other) || other.usable_corpse()) && std::hypot(other.unit.x - monster.unit.x, other.unit.y - monster.unit.y) <= kTrapPack; });
    return pack >= kTrapPackOne && traps_on(world, monster, skill) < (pack >= kTrapPackTwo ? 2 : 1);
}

// Whether a Death Sentry has a corpse to blow up by the monster: half its damage is fire and half physical, so it hurts
// what lightning doesn't.
bool blasts(const World& world, const Monster& monster) {
    const auto resists = monster.target(*world.game_data).res;
    return resists[0] + resists[2] < 150 && std::ranges::any_of(world.fight.monsters, [&](const Monster& other) {
        return other.usable_corpse() && std::hypot(other.unit.x - monster.unit.x, other.unit.y - monster.unit.y) <= kBlastReach; });
}

// The hero's level in the skill, 0 when it's not learned.
int points_in(const World& world, std::string_view name) {
    const int found = skill_named(world, name);
    return found >= 0 && learned(world, found) ? d2d::game::skill_level(*world.game_data, world.actor->character, found, {}) : 0;
}

// Alex's: with a full Fire Blast an Assassin takes on what's immune to lightning, and one of them dead is a corpse for
// her Death Sentry, half fire and half physical. On two saves in Hell, 12 pairs of 150 minutes (2026-12-27) with its
// points in Shock Field till then: 576,000 experience a minute, not 474,000, and the weakest first 648,000; she left
// the game 5.4 times an hour, not 6.7.
bool blasts_immunes(const World& world) {
    constexpr int kFull = 20;
    return world.actor->character.character_class == d2d::d2s::kAssassin && points_in(world, "Fire Trauma") >= kFull
        && points_in(world, "Death Sentry") > 1 && !follower_here(world);
}

// How much later its turn comes than the weakest's of its pack, in cells: the first corpse of those immune to lightning.
float after_weakest(const World& world, const Monster& monster, float distance) {
    constexpr float kNear = 10.f, kAbout = 5.f, kMost = 6.f;             // cells
    constexpr int kFew = 3;
    if (distance > kNear || monster.target(*world.game_data).res[3] < 100 || blasts(world, monster)) return 0.f;
    int least = monster.hit_points, pack = 0;
    for (const auto& other : world.fight.monsters) {
        if (!hostile(world, other) || std::hypot(other.unit.x - monster.unit.x, other.unit.y - monster.unit.y) > kAbout) continue;
        ++pack;
        least = std::min(least, other.hit_points);
    }
    if (pack < kFew) return 0.f;
    return std::min(kMost, 2.f * std::log2(float(std::max(monster.hit_points, 1)) / float(std::max(least, 1))));
}

// Whether the monster's proof, or as good as, against every spell the hero has more than a point or two in. One with none has nothing to be proof against.
bool shrugs_off(const World& world, const Monster& monster) {
    constexpr int kSpare = 2, kProof = 90;
    const auto resists = monster.target(*world.game_data).res;
    bool any = false;
    for (const auto& attack : attacks_of(world.actor->character.character_class)) {
        if (points_in(world, attack.name) <= kSpare) continue;
        if (resists[std::size_t(attack.resist)] < kProof) return false;
        any = true;
    }
    return any;
}

// Alone on lightning traps she walks past what's immune to them: her Fire Blast has a point in it, and in Hell it cost
// her three quarters of the life she lost in fights. Eight pairs of an hour in Hell's Act 1 (2026-12-27): 769,000
// experience a minute, not 585,000, with more flights. Till her Fire Blast is full (blasts_immunes).
// Any other hero alone in Hell walks past what's proof against all it has: an Amazon jabbed at the Catacombs' lightning
// shooters, immune to lightning, went home sixty times from one level of it, and was past Andariel in 10 games of 18
// (2026-12-28) without them, not 4.
bool walks_past(const World& world, const Monster& monster) {
    if (monster.boss != d2d::rules::Boss::none || world.level->id == d2d::rules::EveQuest::kThrone
        || follower_here(world)) return false;
    if (world.actor->character.character_class != d2d::d2s::kAssassin) return world.fight.game_difficulty == 2 && shrugs_off(world, monster);
    return monster.target(*world.game_data).res[3] >= 100 && points_in(world, "Lightning Sentry") > 1 && !blasts_immunes(world);
}

// A summoner with Corpse Explosion and no spear yet: his Teeth, 2 to 4 a tooth at one point, took the mana for it.
bool chains(const World& world) {
    return summons(world) && points_in(world, "Corpse Explosion") > 0 && points_in(world, "Bone Spear") == 0 && points_in(world, "Bone Spirit") == 0;
}

// Alex's way: he curses what his skeletons fight and leaves them the first kill, two of them at least.
// Whether he stands between his skeletons and `monster`: near him it is, none of them is nearer, and none strikes.
bool blocks_skeletons(const World& world, const Monster& monster, float distance) {
    return distance < kPressed && std::ranges::none_of(world.actor->pets, [&](const auto& pet) {
        return pet.monster.alive() && pet.where == world.level && (pet.monster.mode.starts_with('A')
            || std::hypot(float(pet.monster.unit.x - monster.unit.x), float(pet.monster.unit.y - monster.unit.y)) < distance); });
}
// Whether one of his skeletons strikes, or stands where it could strike the monster.
bool helped(const World& world, const Monster& monster) {
    return std::ranges::any_of(world.actor->pets, [&](const auto& pet) {
        const float pet_x = float(pet.monster.unit.x), pet_y = float(pet.monster.unit.y);
        return pet.monster.alive() && pet.where == world.level && (pet.monster.mode.starts_with('A')
            || (std::hypot(pet_x - float(monster.unit.x), pet_y - float(monster.unit.y)) <= 1.5f
                && clear_line(*world.level, pet_x, pet_y, float(monster.unit.x), float(monster.unit.y), kWalkMask))); });
}
bool holds_fire(const World& world) { return chains(world) && standing(world, skill_named(world, "Raise Skeleton")) >= 2; }

// About what one trap does to the monster before it's spent: its shots, times what of each may land. A guess, not a
// rule of the game's: these shares chose the traps that killed soonest in test fights (2026-12-24).
float trap_worth(World& world, const Monster& monster, const Attack& attack, int skill) {
    const auto& tables = world.game_data->skills;
    const auto& character = world.actor->character;
    const auto shot = d2d::rules::missile_damage(tables, tables.rows[std::size_t(skill)], world.fight.calc_env(), d2d::game::skill_level(*world.game_data, character, skill, {}));
    const float lands = attack.name == "Wake of Fire Sentry" ? 5.f * 3.f
        : attack.name == "Charged Bolt Sentry" ? float(5 + points_in(world, "Lightning Sentry") / 4) * float(5 + points_in(world, "Shock Field") / 3) * 0.8f : 10.f * 1.2f;
    return float(shot.elo + shot.ehi) * lands * float(100 - std::min(monster.target(*world.game_data).res[std::size_t(attack.resist)], 100));
}

// What one of an Amazon's strikes does to the monster: its lightning, and from Charged Strike's bolts that of the two in
// three that strike a big one again. A small one's they leave before they can (measured 2026-12-25, one to seven bolts).
float strike_worth(World& world, const Monster& monster, const Attack& attack, int skill) {
    constexpr int kBig = 3;                   // MonStats2's SizeX: the act bosses', and 200 more
    const auto& tables = world.game_data->skills;
    const int level = d2d::game::skill_level(*world.game_data, world.actor->character, skill, {});
    const auto blow = d2d::rules::missile_damage(tables, tables.rows[std::size_t(skill)], world.fight.calc_env(), level);
    const bool bolts = attack.name == "Charged Strike" && world.game_data->monsters.types[std::size_t(monster.type)].size >= kBig;
    return float(blow.elo + blow.ehi) * (bolts ? float(3 + level / 5) * 0.65f : 1.f);
}

// A lasting spell of the hero's still at work: what it summoned up, its armour not spent, its state on.
bool still_on(const World& world, int skill) {
    const auto& hero = *world.actor;
    return standing(world, skill) > 0 || (hero.absorb_pool > 0 && hero.absorb_skill == skill)
        || std::ranges::any_of(hero.self_states, [&](const auto& state) { return state.skill == skill && state.until > world.now; });
}

// A Druid in his Hurricane with a monster it can hurt: he stays beside it, where the wind blows (9 subtiles) and a
// Tornado strikes most. Not with half his life gone.
bool in_storm(const World& world, const Monster& monster) {
    const auto& stats = world.actor->character.stats;
    return world.actor->character.character_class == d2d::d2s::kDruid && still_on(world, skill_named(world, "Hurricane"))
        && monster.target(*world.game_data).res[4] < 75 && stats.get(d2d::d2s::kLife) * 2 > stats.get(d2d::d2s::kMaxLife);
}

// An offline party hero up and within five cells of the monster: someone already on it.
bool party_on(const World& world, const Monster& monster) {
    return std::ranges::any_of(world.players, [&](const auto& member) {
        return member->offline_follower && world.here(*member) && member.get() != world.actor && !member->ghost && !member->body
            && std::hypot(member->player.x - monster.unit.x, member->player.y - monster.unit.y) <= 5.f;
    });
}

bool act_boss(const World& world, const Monster& monster) {
    return world.game_data->monsters.types[std::size_t(monster.type)].boss_column;
}

// The magic find a drop of the hero's own kill rolls with (Loot::finds).
int magic_find(const World& world, const World::Player& hero) {
    d2d::rules::StatSum gear{};
    for (const auto& prop : d2d::game::gear_props(*world.game_data, hero.character.items))
        if (prop.stat >= 0 && std::size_t(prop.stat) < gear.size()) gear[std::size_t(prop.stat)] += prop.value;
    d2d::rules::add_per_level(gear, hero.character.stats.get(d2d::d2s::kLevel));
    return int(gear[d2d::d2s::kMagicFind]);
}

float off_player(const World& world, const Monster& monster) {
    const auto& player = world.actor->player;
    return float(std::hypot(monster.unit.x - player.x, monster.unit.y - player.y));
}

// A Fallen Shaman, a fetish's or a Greater Mummy: it has the skill that raises the others.
bool raises_dead(const World& world, const Monster& monster) {
    return std::ranges::any_of(world.game_data->monsters.types[std::size_t(monster.type)].skill, [](const std::string& skill) {
        return skill == "Resurrect" || skill == "Resurrect2"; });
}

// A follower under a third of its life with nothing left to heal it.
bool spent(const World& world) {
    const auto& hero = *world.actor;
    const auto& stats = hero.character.stats;
    return hero.offline_follower && stats.get(d2d::d2s::kLife) * 3 < stats.get(d2d::d2s::kMaxLife)
        && std::ranges::none_of(hero.character.items, [](const d2d::d2s::Item& item) {
               return item.panel != d2d::d2s::item_panel::kStash && (is_healing(item.code) || is_rejuv(item.code)); });
}

// A wall between it and the hero, as a blow asks (Fight::melee_reach_to): one face to face through it is never hit. A
// Barbarian swung at ten of them so for four minutes in the Catacombs, till a new game, and again in the next.
bool walled_off(const World& world, const Monster& monster) {
    const auto& player = world.actor->player;
    const auto subtile = [](float cells) { return int(std::floor(cells * 5)); };
    return d2d::rules::sight_blocked(subtile(player.x), subtile(player.y), 2, subtile(monster.unit.x), subtile(monster.unit.y),
                                     world.game_data->monsters.types[std::size_t(monster.type)].size,
                                     [&](int at_x, int at_y) { return world.level->blocked((float(at_x) + 0.5f) / 5, (float(at_y) + 0.5f) / 5, kMissileMask); });
}

// Face to face with one that walks: it won't be got away from. In Hell an Amazon who hit one blow in five gave up on
// it after six seconds of missing, and stood there struck by it for thirty.
bool at_blows(const World& world, const Monster& monster, float distance) {
    return distance <= 1.5f && world.game_data->monsters.types[std::size_t(monster.type)].velocity > 0 && !walled_off(world, monster);
}

// A hero that kills from further off than a death blast reaches.
bool shoots(const World& world, const World::Player& hero) {
    return hero.character.character_class != d2d::d2s::kPaladin && casts_spells(world, hero);
}

// Has a spell that hurts it.
bool can_hurt(const World& world, const World::Player& hero, const Monster& monster) {
    const auto resists = monster.target(*world.game_data).res;
    return std::ranges::any_of(attacks_of(hero.character.character_class), [&](const Attack& attack) {
        const int found = skill_named(world, attack.name);
        return found >= 0 && learned(world, hero, found) && resists[std::size_t(attack.resist)] < 100;
    });
}

// d2d's own (game.exe has no offline party): a Fire Enchanted boss near its death whose blast (FUN_005a2620) would
// take all the life the hero has left: Geleb's is 1,500 to 1,850 physical and as much fire on everyone within a cell.
// With a hero who shoots about, and can hurt it, the others leave it to that one: not to a person, who may stand idle.
// Four in ten of the dead in Nightmare's Act 3 fell to such blasts, whole parties at once from full life. 20 games of
// 100,000 ticks from its start: 129 deaths, not 241, at the same level; at 12% of its life, 166.
bool about_to_blow(const World& world, const Monster& monster) {
    if (!monster.alive() || monster.align != 0 || (monster.boss != d2d::rules::Boss::unique && monster.boss != d2d::rules::Boss::superunique)
        || !std::ranges::contains(monster.mods, d2d::rules::umod::fire)
        || std::int64_t(monster.hit_points) * 100 > std::int64_t(monster.stats.hit_points) * kNearDeath) return false;
    const int most = d2d::rules::fire_blast(monster.stats.hit_points, monster.difficulty).second << 6;
    const auto blast = d2d::rules::blast_damage(world.fight.player_fighter(), most, 0, most, 0, monster.stats.prime_evil);
    if (blast.sum.value_or(0) < world.actor->character.stats.get(d2d::d2s::kLife)) return false;
    return std::ranges::any_of(world.players, [&](const auto& member) {
        return (member->autopiloted || member->offline_follower) && world.here(*member) && !member->ghost && !member->body && shoots(world, *member)
            && can_hurt(world, *member, monster)
            && std::hypot(member->player.x - monster.unit.x, member->player.y - monster.unit.y) <= kFinishReach;
    });
}

// The most an undead doll's blast takes from the hero as it dies (Fight::death_damage), in 256ths; 0 any other monster's.
std::int64_t doll_takes(const World& world, const Monster& monster) {
    const auto& tables = world.game_data->monsters;
    const auto& type = tables.types[std::size_t(monster.type)];
    if (!monster.alive() || monster.align != 0 || tables.lvl.empty() || type.base < 0 || tables.types[std::size_t(type.base)].id != "bonefetish1") return 0;
    const auto difficulty = std::size_t(std::clamp(monster.difficulty, 0, 2));
    const auto& row = tables.lvl[std::min(std::size_t(std::max(monster.stats.level, 0)), tables.lvl.size() - 1)];
    const int most = type.no_ratio ? type.diff[difficulty].max_hp : d2d::rules::mul_div(row.hit_points[difficulty], type.diff[difficulty].max_hp, 100);
    const int fine = d2d::rules::doll_blast(most, int(difficulty)).second << 7;
    return d2d::rules::blast_damage(world.fight.player_fighter(), fine, -1, 0, 0, monster.stats.prime_evil).sum.value_or(0);
}

// d2d's own (game.exe has no autopilot): the nearest of the undead dolls beside a hero who shoots, when two of their
// blasts, or the one's, would take all the life left; nullptr none. They run up to him, and he kills them there: in
// Hell one takes 400 to 650. 16 pairs of 150 minutes there, a Necromancer's and an Assassin's: 4 deaths to a blast,
// not 9, as much experience and as many flights.
// ponytail: a blast's critical hit, and Amplify Damage cast in the same moment, still kill.
const Monster* deadly_doll(const World& world) {
    if (!shoots(world, *world.actor)) return nullptr;
    constexpr float kBeside = 1.6f;                               // cells: the blast's 5 subtiles, and a step
    std::int64_t most = 0, second = 0;
    const Monster* nearest = nullptr;
    for (const auto& monster : world.fight.monsters) {
        const float off = off_player(world, monster);
        if (off > kBeside) continue;
        const auto one = doll_takes(world, monster);
        if (one <= 0) continue;
        if (one > most) second = std::exchange(most, one);
        else second = std::max(second, one);
        if (!nearest || off < off_player(world, *nearest)) nearest = &monster;
    }
    return most + second >= world.actor->character.stats.get(d2d::d2s::kLife) ? nearest : nullptr;
}

// A caster none of whose spells can hurt it.
bool helpless(const World& world, const World::Player& hero, const Monster& monster) {
    return casts_spells(world, hero) && !can_hurt(world, hero, monster);
}

// d2d's own (game.exe has no offline party): one none of a caster's spells can hurt, with someone on it.
// A Sorceress went for Witch Doctor Endugu, who's immune to fire, with her staff, through his six dolls, and
// stood beside him when he blew up. In Hell a following Necromancer has only magic, and the mummies that raise
// the others, whom he'd go for first with his wand, are immune to it (MonStats.txt's ResMa(H)).
bool left_to_party(const World& world, const Monster& monster) {
    const auto& hero = *world.actor;
    if (!helpless(world, hero, monster)) return false;
    if (!hero.offline_follower) return party_on(world, monster);
    return std::ranges::any_of(world.players, [&](const auto& member) {
        return member.get() != &hero && world.here(*member) && !member->ghost && !member->body && !helpless(world, *member, monster)
            && std::hypot(member->player.x - monster.unit.x, member->player.y - monster.unit.y) <= (shoots(world, *member) ? kFinishReach : 5.f);
    });
}

}  // namespace

// Drops roll with the magic find of whoever makes the kill. Hold back altogether: at what stood round Baal, a Paladin's
// hammers killed him all the same. Over 20 fights with him for each, a Sorceress with the most magic find made the kill
// in 11, not 5, and a Paladin in 16, not 11, as fast and with no more deaths. Left earlier, at a twentieth, it did less; left to a
// Barbarian, a Necromancer or an Amazon he stood there for eight seconds and more.
// ponytail: an act's bosses only: a unique dies in a few blows, whoever's.
bool Fighter::leaves_kill(const World& world) {
    if (fighting_alone(world)) return false;
    const auto& hero = *world.actor;
    const auto boss = std::ranges::find_if(world.fight.monsters, [&](const auto& monster) {
        return hostile(world, monster) && act_boss(world, monster) && std::int64_t(monster.hit_points) * kFinishPart <= std::int64_t(monster.stats.hit_points)
            && off_player(world, monster) <= kFinishSight; });
    if (boss == world.fight.monsters.end()) return false;
    if (boss->id != finish_on_) {
        finish_on_ = boss->id;
        finish_since_ = now_;
    }
    if (now_ - finish_since_ > kFinishTicks) return false;
    const int own = magic_find(world, hero);
    return std::ranges::any_of(world.players, [&](const auto& member) {
        return member.get() != &hero && world.here(*member) && !member->ghost && !member->body && makes_kills(member->character.character_class)
            && !helpless(world, *member, *boss)
            && std::hypot(member->player.x - boss->unit.x, member->player.y - boss->unit.y) <= (shoots(world, *member) ? kFinishReach : 5.f)
            && magic_find(world, *member) >= own + kFinishFind;
    });
}

void Fighter::forget() {
    crossed();
    ignored_.clear();
}

// The monsters by the edge are the same ones from the other side. A Barbarian who had given up on one he couldn't reach
// went back for it each time he stepped into the Chaos Sanctuary, seven hours long (2026-12-31).
void Fighter::crossed() {
    target_ = -1;
    no_progress_ = retreat_ = turns_ = commit_till_ = 0;
    lives_ = {};
    caged_.clear();
    approach_.reset();
    perch_ = {};
}

// A Necromancer alone shuts a boss or a unique in a Bone Prison and shoots over it: they strike at the bones. Hell's
// Ancients beat him in ten seconds, 16 fights of 16; shut in, he won 14 of 16. In ten games of three hours each way
// (2026-12-28) he died 10 times, not 42, and went to town 413 times, not 624. For the Ancients only: 11 and 554.
bool Fighter::cage(World& world, std::vector<Command>& commands) {
    const auto& lead = *world.actor;
    if (lead.character.character_class != d2d::d2s::kNecromancer || !fighting_alone(world) || lead.pmode >= 0) return false;
    const int skill = skill_named(world, "Bone Prison");
    if (skill < 0 || !learned(world, skill) || world.fight.skill_status(skill, world.now) != 0) return false;
    const int level = d2d::game::skill_level(*world.game_data, lead.character, skill, {});
    if (d2d::rules::mana_cost(world.game_data->skills.rows[std::size_t(skill)], level) > lead.character.stats.get(d2d::d2s::kMana)) return false;
    for (const auto& monster : world.fight.monsters) {
        const bool big = act_boss(world, monster) || monster.boss == d2d::rules::Boss::unique || monster.boss == d2d::rules::Boss::superunique
            || std::ranges::contains(d2d::rules::RiteQuest::kAncients, monster.type);
        if (!big || !hostile(world, monster) || off_player(world, monster) > kCageReach) continue;
        if (const auto last = caged_.find(monster.id); last != caged_.end() && now_ - last->second <= kCageTicks) continue;
        if (!clear_line(*world.level, float(lead.player.x), float(lead.player.y), float(monster.unit.x), float(monster.unit.y), kMissileMask)) continue;
        caged_[monster.id] = now_;
        commands.emplace_back(cmd::UseSkill{ skill, float(monster.unit.x), float(monster.unit.y), monster.id, true });
        return true;
    }
    return false;
}

bool Fighter::ignores(int monster) const {
    const auto found = ignored_.find(monster);
    return found != ignored_.end() && found->second.until > now_;
}

void Fighter::leave(int monster, int ticks) {
    auto& left = ignored_[monster];
    left.until = now_ + (ticks << std::min(left.times++, 8));
    target_ = -1;
    commit_till_ = 0;
    approach_.reset();
}

void Fighter::dropped(const World& world, int monster, bool pack) {
    if (ignores(monster) || ++ignored_[monster].dropped < kDrops) return;
    ignored_[monster].dropped = 0;
    leave(monster, kIgnoreTicks);
    if (!pack) return;
    // One by one the first was back before the last was left, and a Sorceress walked to and fro by a wall
    // of the Catacombs till a new game.
    const auto& all = world.fight.monsters;
    const auto lost = std::ranges::find(all, monster, &Monster::id);
    if (lost == all.end()) return;
    for (const auto& other : all)
        if (other.boss != d2d::rules::Boss::superunique && !ignores(other.id) && hostile(world, other)
            && std::hypot(other.unit.x - lost->unit.x, other.unit.y - lost->unit.y) <= kPackSpan) leave(other.id, kIgnoreTicks);
}

// What's nearest, and how near to go, turns on whether the line to it is clear: where a step changed that, a
// leader turned back every tick, between two ways to a cage door or two towers, till a new game shut the cages again.
void Fighter::turn() {
    if (now_ - turned_at_ > kTurnTicks) turns_ = 0;
    turned_at_ = now_;
    if (++turns_ < kTurns) return;
    turns_ = 0;
    commit_till_ = now_ + kCommitTicks;
}

Army army_of(const World& world) {
    if (!summons(world)) return {};
    const int skill = skill_named(world, "Raise Skeleton");
    const auto& tables = world.game_data->skills;
    return { standing(world, skill), d2d::rules::eval_calc(tables, tables.rows[std::size_t(skill)].petmax, {}, skill,
                                                           d2d::game::skill_level(*world.game_data, world.actor->character, skill, {})) };
}

int Fighter::hostiles(const World& world, float radius) const {
    int count = 0;
    for (const auto& monster : world.fight.monsters)
        if (hostile(world, monster) && !ignores(monster.id) && off_player(world, monster) <= radius) ++count;
    return count;
}

// What it gave up going for still bites: left out here, a pack let go of and met again kept a hurt hero from fleeing.
int Fighter::threats(const World& world, float radius) const {
    const auto& player = world.actor->player;
    return int(std::ranges::count_if(world.fight.monsters, [&](const Monster& monster) {
        return hostile(world, monster) && off_player(world, monster) <= radius
            && (!ignores(monster.id) || clear_line(*world.level, float(player.x), float(player.y), float(monster.unit.x), float(monster.unit.y), kMissileMask)); }));
}

bool Fighter::in_bounds(const Monster& monster) const {
    const auto within = [&](float spot_x, float spot_y, float reach) { return std::hypot(float(monster.unit.x) - spot_x, float(monster.unit.y) - spot_y) <= reach; };
    return guard_reach_ <= 0 || within(guard_x_, guard_y_, guard_reach_) || (help_reach_ > 0 && within(help_x_, help_y_, help_reach_));
}

int Fighter::in_sight(const World& world, float radius) const {
    const auto& player = world.actor->player;
    return int(std::ranges::count_if(world.fight.monsters, [&](const Monster& monster) {
        return hostile(world, monster) && !ignores(monster.id) && off_player(world, monster) <= radius
            && clear_line(*world.level, float(player.x), float(player.y), float(monster.unit.x), float(monster.unit.y), kMissileMask); }));
}

int Fighter::choose(const World& world, float radius, int wanted, bool sweep, bool leveling) const {
    const auto& player = world.actor->player;
    int best = -1;
    float best_score = std::numeric_limits<float>::max();
    // A Barbarian alone fought the same few in the Catacombs till a new game, seven times over. Alone and clearing a level
    // only he and a Druid do: over 48 maps each (2026-12-26) they were out of the Den of Evil after 5.3 minutes, not 6.3, and
    // 10.6, not 15.3. An Amazon and a Necromancer gained nothing, and a Paladin fled 114 times, not 83, from amid the pack.
    // Not in the Throne, where a wave comes all at once: 24 runs there lost 208 heroes going for its raisers, 177 without.
    const int character_class = world.actor->character.character_class;
    const bool wades_in = character_class == d2d::d2s::kBarbarian || character_class == d2d::d2s::kDruid;
    const bool corpse_first = !sweep && blasts_immunes(world);
    const bool hunts_raisers = world.level->id != d2d::rules::EveQuest::kThrone
        && (!sweep || wades_in || follower_here(world));
    for (std::size_t index = 0; index < world.fight.monsters.size(); ++index) {
        const auto& monster = world.fight.monsters[index];
        if (!hostile(world, monster) || ignores(monster.id)) continue;
        const auto within = [&](float spot_x, float spot_y, float reach) { return std::hypot(float(monster.unit.x) - spot_x, float(monster.unit.y) - spot_y) <= reach; };
        const bool helps = help_reach_ > 0 && within(help_x_, help_y_, help_reach_);
        if (!in_bounds(monster)) continue;
        if (!shoots(world, *world.actor) && about_to_blow(world, monster)) continue;
        if (!sweep && int(index) != wanted && walks_past(world, monster)) continue;
        const float distance = off_player(world, monster);
        // Not the next level's, which walks its own ground.
        const bool elite = leveling && monster.boss != d2d::rules::Boss::none && world.level->inside(float(monster.unit.x), float(monster.unit.y));
        // One it's on already stays the one a little further off, or it'd turn back and forth at the rim.
        const float more = monster.id == target_ ? 3.f : 0.f;
        if (!sweep && !elite && distance > radius + more && int(index) != wanted) continue;
        float score = elite ? 2.f + distance * 0.1f : distance;
        if (!clear_line(*world.level, float(player.x), float(player.y), float(monster.unit.x), float(monster.unit.y), kMissileMask)) {
            // On a clear errand, path around walls to stragglers even outside the usual radius. So too to what the leader fights.
            if (!sweep && !elite && !helps && distance > 5.f + more && int(index) != wanted) continue;
            score += 5.f;
        } else if (world.level->id == d2d::rules::EveQuest::kChamber && monster.type == d2d::rules::EveQuest::kBaal && distance <= kPartyRange) {
            // A nearer double or tentacle can keep the whole party busy while Baal casts again.
            return int(index);
        }
        const bool others = left_to_party(world, monster);
        if (others) score += 10.f;
        if (corpse_first) score += after_weakest(world, monster, distance);
        // Killed first, its dead stay dead: in Act 1 the party fought the same Fallen over and over.
        if (hunts_raisers && !others && distance <= kRaiserReach && raises_dead(world, monster)
            && clear_line(*world.level, float(player.x), float(player.y), float(monster.unit.x), float(monster.unit.y), kMissileMask)) score -= 6.f;
        if (int(index) == wanted) score -= 2.f;
        if (monster.id == target_) score -= 1.5f;
        if (score < best_score) { best_score = score; best = int(index); }
    }
    return best;
}

const Attack* Fighter::attack_for(World& world, const Monster& monster, float distance, int& skill, bool& saving) const {
    const auto resists = monster.target(*world.game_data).res;
    const auto now_ms = world.now;
    const Attack* fallback = nullptr;
    int fallback_skill = 0;
    // A leader keeps three tenths of its mana for what no follower is on: those that are
    // hold the line while it comes back (`saving`: a spell was passed over for it). Kept for
    // everything, the party stood at Shenk's towers till a new game. In Act 5 a Sorceress casting
    // all she could drank twenty mana potions a minute, under the 25% she drinks at, and the
    // party went home for more each time. An act's boss is what it was kept for, and a fight with someone down in it:
    // at three tenths it drank nothing, and struck at Venom Lords with its staff, thirteen mana potions on it.
    saving = false;
    const auto& hero = *world.actor;
    // With potions at hand it drinks instead: two in five of a Sorceress's casts were Fire Bolts, for a thirtieth of her damage.
    const bool supplied = std::ranges::count_if(hero.character.items, [](const d2d::d2s::Item& item) {
        return item.panel != d2d::d2s::item_panel::kStash && is_mana(item.code); }) >= kManaAtHand;
    const bool keep = !supplied && !hero.offline_follower && party_on(world, monster) && !act_boss(world, monster)
        && std::ranges::none_of(world.players, [&](const auto& member) { return member->body && member->body->level == world.level; });
    const std::int64_t mana = hero.character.stats.get(d2d::d2s::kMana), reserve = hero.character.stats.get(d2d::d2s::kMaxMana) * 3 / 10;   // 256ths, as mana_cost is
    const Attack* trap = nullptr;               // the best of the traps, which come first
    int trap_skill = 0;
    const Attack* strike = nullptr;             // the best of an Amazon's, which come first
    int strike_skill = 0;
    float most = 0.f;
    for (const auto& attack : attacks_of(hero.character.character_class)) {
        if (trap && attack.style != AttackStyle::trap) break;
        const int found = skill_named(world, attack.name);
        if (found < 0 || !learned(world, found) || world.fight.skill_status(found, now_ms) != 0) continue;
        if (attack.name == "War Cry" && !sings(world, hero)) continue;
        if (keep) {
            const int level = d2d::game::skill_level(*world.game_data, hero.character, found, {});
            const std::int64_t cost = d2d::rules::mana_cost(world.game_data->skills.rows[std::size_t(found)], level);
            if (cost > 0 && mana - cost < reserve) { saving = true; continue; }
        }
        if (attack.style == AttackStyle::trap && !lays(world, monster, found)) continue;
        // Alex's way: Lightning Sentries till they drop, a Death Sentry for the corpses. Two in three of them had none.
        if (attack.name == "Death Sentry") {
            if (!blasts(world, monster)) continue;
            skill = found;
            return &attack;
        }
        if (resists[std::size_t(attack.resist)] >= 100) continue;
        if (attack.style == AttackStyle::trap && resists[std::size_t(attack.resist)] < 75) {
            if (const float worth = trap_worth(world, monster, attack, found); worth > most) { most = worth; trap = &attack; trap_skill = found; }
            continue;
        }
        // Charged Strike came first whatever its points: at 18 she gave up Power Strike at 12 for a fifth of its damage.
        if (attack.style == AttackStyle::melee && attack.resist == 3 && resists[3] < 75) {
            if (const float worth = strike_worth(world, monster, attack, found); worth > most) { most = worth; strike = &attack; strike_skill = found; }
            continue;
        }
        if (strike) break;
        if (attack.style == AttackStyle::around && distance > attack.range + 8.f) continue;
        // One point in it, for the traps after it, is no match for Fire Blast at ten.
        if (attack.name == "Shock Field" && resists[2] < 75 && points_in(world, "Fire Trauma") > points_in(world, "Shock Field")) continue;
        if (resists[std::size_t(attack.resist)] < 75) { skill = found; return &attack; }
        if (!fallback) { fallback = &attack; fallback_skill = found; }
    }
    if (trap) { skill = trap_skill; return trap; }
    if (strike) { skill = strike_skill; return strike; }
    if (fallback) { skill = fallback_skill; return fallback; }
    static constexpr Attack kSwing{ "Attack", AttackStyle::melee, 1.f, 0 };
    skill = 0;
    return &kSwing;
}

bool Fighter::engaged_near(const World& world, float spot_x, float spot_y, float reach) const {
    if (target_ < 0) return false;
    const auto fought = std::ranges::find(world.fight.monsters, target_, &Monster::id);
    return fought != world.fight.monsters.end() && hostile(world, *fought)
        && std::hypot(fought->unit.x - spot_x, fought->unit.y - spot_y) <= reach;
}

// Alex's: some of a pack pulled away from the rest and killed apart, and only when it's needed. A Barbarian alone in
// Nightmare fought nine at once, fled at 43% of his life and left the game at 25%. Over 40 fights of 20 minutes each
// (2026-12-27) he left it 0.6 times, not 1.6, and went to town 3.3 times, not 6.1, for as many of them killed. Drawn out
// each time they crowded him, well or not, he did no better, nor back eight cells, not fourteen. So too in the Chaos
// Sanctuary, from its uniques and their packs: in 25 games he left it 0.6 times, not 1.2, with eight in Act 5, not four. An
// Amazon, who shoots, gained nothing there.
bool Fighter::draw_out(World& world, std::vector<Command>& commands) {
    constexpr int kAtOnce = 2, kHurt = 70, kDraws = 8;               // percent of his life; and no more, till one falls
    constexpr float kAbout = 6.f, kKnown = 32.f, kTouch = 3.f, kBack = 14.f, kLeast = 4.f;       // cells
    constexpr int kWalkTicks = 200, kWaitTicks = 100;
    if (!fighting_alone(world)) return false;
    const auto& hero = *world.actor;
    const auto here_x = float(hero.player.x), here_y = float(hero.player.y);
    const auto off_here = [&](const std::pair<float, float>& spot) { return std::hypot(spot.first - here_x, spot.second - here_y); };
    if (draw_.level != world.level->id) draw_ = { .level = world.level->id };
    auto& came_by = draw_.came_by;
    if (came_by.empty() || off_here(came_by.back()) > 1.f) {
        // Back where he's been, the way between is a loop.
        const auto been = std::ranges::find_if(came_by, [&](const auto& spot) { return off_here(spot) < 1.5f; });
        if (been != came_by.end()) came_by.erase(std::next(been), came_by.end());
        else if (draw_.until <= now_) came_by.emplace_back(here_x, here_y);
    }
    const bool seals = world.level->id == d2d::rules::level_ids::kChaosSanctuary && hero.character.character_class == d2d::d2s::kBarbarian;
    int left = 0, about = 0;
    float nearest = kKnown;
    for (const auto& monster : world.fight.monsters) {
        if (!hostile(world, monster) || !(d2d::rules::monster_ids::is_council(monster.type) || (seals && monster.boss != d2d::rules::Boss::none))) continue;
        const float off = off_player(world, monster);
        if (off > kKnown) continue;
        ++left;
        nearest = std::min(nearest, off);
        if (off <= kAbout) ++about;
    }
    if (left < draw_.left) draw_.times = 0;
    draw_.left = left;
    if (left <= kAtOnce) { draw_.until = draw_.waits_till = 0; return false; }
    if (draw_.until > now_) {
        if (hero.pmode >= 0 || approach_.to(world, commands, draw_.back_x, draw_.back_y, 1.f) == Walker::State::walking) return true;
        draw_.until = 0;
        draw_.waits_till = now_ + kWaitTicks;
        approach_.reset();
    }
    if (draw_.waits_till > now_) {
        if (nearest > kTouch && about <= kAtOnce) return true;
        draw_.waits_till = 0;
    }
    if (about <= kAtOnce || draw_.times >= kDraws) return false;
    const std::int64_t life = hero.character.stats.fixed(d2d::d2s::kLife), most = hero.character.stats.fixed(d2d::d2s::kMaxLife);
    std::int64_t peak = life;
    for (const auto& seen : lives_)
        if (seen.tick > now_ - int(lives_.size())) peak = std::max(peak, seen.life);
    if (life * 100 > most * kHurt && (peak - life) * 6 < most) return false;                 // or a sixth of it in a second
    float gone = 0.f;
    std::size_t spot = came_by.size();
    while (spot > 1 && gone < kBack) {
        --spot;
        gone += std::hypot(came_by[spot].first - came_by[spot - 1].first, came_by[spot].second - came_by[spot - 1].second);
    }
    if (gone < kLeast) return false;                                 // no way back to speak of
    std::tie(draw_.back_x, draw_.back_y) = came_by[spot - 1];
    ++draw_.times;
    draw_.until = now_ + kWalkTicks;
    approach_.reset();
    static_cast<void>(approach_.to(world, commands, draw_.back_x, draw_.back_y, 1.f));
    return true;
}

bool Fighter::fight(World& world, Walker& walker, std::vector<Command>& commands, float radius, int wanted, bool sweep, bool leveling) {
    if (d2d::game::in_town(world.level)) return false;
    if (leave_blast(world, commands) || draw_out(world, commands) || leave_fire(world, commands) || cage(world, commands)) return true;
    if (leaves_kill(world)) {
        approach_.reset();
        if (world.actor->pmode < 0 && !raise(world, commands) && spent(world)) static_cast<void>(step_out(world, commands));
        return true;
    }
    int index = -1;
    if (commit_till_ > now_) {
        const auto kept = std::ranges::find(world.fight.monsters, target_, &Monster::id);
        if (kept != world.fight.monsters.end() && hostile(world, *kept) && in_bounds(*kept)) index = int(kept - world.fight.monsters.begin());
    } else if (commit_till_ > 0 && target_ >= 0) leave(target_, kIgnoreTicks);        // and it led nowhere
    if (index < 0) {
        commit_till_ = 0;
        index = choose(world, radius, wanted, sweep, leveling);
    }
    if (index < 0) {
        // Gone for and dropped again and again, unhurt: the way on leads it out of range, the way to it back.
        if (target_ >= 0) dropped(world, target_, true);
        target_ = -1;
        unhelped_ = 0;
        return false;
    }
    const auto& monster = world.fight.monsters[std::size_t(index)];
    const auto& lead = *world.actor;
    const auto& player = lead.player;
    const float distance = off_player(world, monster);
    if (monster.id != target_) {
        // Dropped for another as a corner hides it, and gone for again when a step towards that one brings it back in
        // sight: the leader stood by a cemetery wall, a tick for Blood Raven, a tick for a zombie of hers, till a new game.
        if (const auto old = std::ranges::find(world.fight.monsters, target_, &Monster::id);
            old != world.fight.monsters.end() && old - world.fight.monsters.begin() != wanted && hostile(world, *old) && old->hit_points >= target_life_
            && !clear_line(*world.level, float(player.x), float(player.y), float(old->unit.x), float(old->unit.y), kMissileMask)) dropped(world, old->id, false);
        if (target_ >= 0) turn();
        target_ = monster.id;
        target_life_ = monster.hit_points;
        target_off_ = distance;
        no_progress_ = 0;
        sent_ = -100;
        casts_ = 0;
        since_ = now_;
        since_life_ = monster.hit_points;
    } else if (index != wanted && world.split_levels && lead.offline_follower && lead.id == world.runner_id
               && now_ - since_ > kLongFightTicks && monster.hit_points >= since_life_) {
        // Two untouched champions at the usual boss allowance exhaust a
        // whole trip area. Keep fighting if any damage stuck, or if wanted.
        leave(monster.id, 8 * kIgnoreTicks);
        return true;
    } else if (index != wanted && now_ - since_ > (monster.boss == d2d::rules::Boss::none ? kLongFightTicks : kLongBossTicks)) {
        // Across lava or the void it's no danger from there, and has to fall twice as fast to be worth the time.
        const bool apart = !clear_line(*world.level, float(player.x), float(player.y), float(monster.unit.x), float(monster.unit.y), kWalkMask);
        if (std::int64_t(monster.hit_points) * 4 > std::int64_t(since_life_) * (apart ? 2 : 3)) leave(monster.id, 8 * kIgnoreTicks);
        since_ = now_;
        since_life_ = monster.hit_points;
        return true;
    } else if (monster.hit_points < target_life_ || distance < target_off_ - 1.f) {
        if (const auto left = ignored_.find(monster.id); left != ignored_.end() && monster.hit_points < target_life_) left->second.dropped = 0;
        target_life_ = monster.hit_points;
        target_off_ = std::min(target_off_, distance);
        no_progress_ = 0;
    } else if (target_life_ = std::max(target_life_, monster.hit_points);     // a life won back since isn't no blow landed
               ++no_progress_ > (index == wanted || at_blows(world, monster, distance) ? 4 * kNoProgressTicks : kNoProgressTicks)) {
        if (index == wanted) { ignored_[monster.id].until = now_ + kNoProgressTicks; target_ = -1; }
        else leave(monster.id, kIgnoreTicks);
        return true;
    }
    // Out of mana, a party's leader stood till it came back, a twentieth of the time, up to twelve seconds on end. What
    // the others are on he leaves to them and goes on his way; alone, in Hell or with a curse to cast he holds,
    // and where all have to fall: walking on, a party came through the Den of Evil with some left and gave it up.
    if (!sweep && !fighting_alone(world) && index != wanted && lead.pmode < 0 && distance > 1.5f && casts_spells(world) && lead.character.character_class != d2d::d2s::kNecromancer
        && lead.character.header.active_difficulty() < 2) {
        int unused = 0;
        bool short_of_mana = false;
        if (attack_for(world, monster, distance, unused, short_of_mana)->style == AttackStyle::melee && short_of_mana) { approach_.reset(); return false; }
    }
    walker.reset();                                   // the walk after a fight starts from where it ended
    const std::int64_t life = lead.character.stats.fixed(d2d::d2s::kLife);
    std::int64_t peak = life;
    for (const auto& seen : lives_)
        if (seen.tick > now_ - int(lives_.size())) peak = std::max(peak, seen.life);
    lives_[std::size_t(now_) % lives_.size()] = { now_, life };
    if (retreat_ > 0) {
        --retreat_;
        if (player.walking) return true;
        retreat_ = 0;
    }
    int skill = 0;
    bool saving = false;
    const Attack* attack = attack_for(world, monster, distance, skill, saving);
    // A caster in a pack that's taking a quarter of its life a second walks out of it, to
    // where fewest are, and takes them as they come after it. A Blessed Hammer Paladin
    // stood among four at Mephisto, casting, and died inside two seconds from full life.
    if (attack->style != AttackStyle::melee && (peak - life) * 4 > lead.character.stats.fixed(d2d::d2s::kMaxLife) && threats(world, kPressed) >= kPack
        && step_out(world, commands))
        return true;
    // Most of the Throne's dead stood among the monsters, spent, for seconds before they fell. One leaves
    // the melee to the others and shoots from where it's clear; cornered it still fights.
    const bool yields = spent(world);
    if (yields && step_out(world, commands)) return true;
    if (lead.pmode >= 0) return true;                 // mid swing, cast or get-hit
    // A leveling summoner blasts before he curses, whose curses took the time of his blasts: with step_behind, a tenth more
    // experience over 40 games from Act 2 (2026-12-25). Not in Hell, where Decrepify first cut a party's deaths.
    if (cry(world, commands)) return true;
    if (chains(world) && lead.character.header.active_difficulty() < 2 && explode(world, commands, monster, *attack, skill)) return true;
    if (curse(world, commands) || explode(world, commands, monster, *attack, skill) || raise(world, commands) || volley(world, commands) || static_field(world, walker, commands)) return true;
    if (left_to_party(world, monster)) {
        if (distance < kPressed && step_out(world, commands)) return true;
        if (distance > 1.5f) { approach_.reset(); return true; }
    }
    if (yields && attack->style == AttackStyle::melee && distance > 1.5f) { approach_.reset(); return true; }
    // Its spells waiting for mana, a caster doesn't wade in with its staff: it stands, and
    // strikes only what's on it. Swinging into the pack it went home for healing instead.
    // An Amazon's spear or bow is no staff: she fights on with it.
    if (saving && casts_spells(world) && attack->style == AttackStyle::melee && distance > 1.5f) { approach_.reset(); return true; }
    // Five skeletons with what they fight up to six steps from him did 220 damage a second, from seven none at all: he
    // stood at seven, where he'd throw Teeth from. Stepping back takes them along, so not while he's well.
    // Over a teleport pad of the Arcane Sanctuary they stand across the void from him till he's ten steps off, and he
    // waited for them beside goatmen till he died. Then he fights for himself.
    const bool holds = attack->name == "Teeth" && holds_fire(world);
    if (!holds || helped(world, monster)) unhelped_ = 0;
    else if (distance <= kSkeletonRange) ++unhelped_;
    const bool waits = holds && unhelped_ <= kCutOffTicks;
    const bool crowded = !waits || life * 10 < lead.character.stats.fixed(d2d::d2s::kMaxLife) * 7;
    const bool ranged = attack->style != AttackStyle::melee && attack->style != AttackStyle::around;
    const bool sight = distance <= 1.5f ? !walled_off(world, monster) : clear_line(*world.level, float(player.x), float(player.y), float(monster.unit.x), float(monster.unit.y), kMissileMask);
    // What stands across the void itself he leaves: they come to him ten steps on.
    if (holds && !waits && index != wanted && sight && !clear_line(*world.level, float(player.x), float(player.y), float(monster.unit.x), float(monster.unit.y), kWalkMask)) {
        leave(monster.id, kIgnoreTicks);
        return true;
    }
    const bool stormy = ranged && in_storm(world, monster);
    // A caster steps back from what has closed in, a few casts apart.
    // Baal and his double can land several nova missiles in one frame.
    // Give the ring room to spread before casting, still within party range.
    // Not for a Tornado: a Druid who may throw it from three cells walked in and out before Baal for half an hour.
    constexpr float kNovaRoom = 4.f;
    const bool nova = ranged && attack->range >= kNovaRoom && world.level->id == d2d::rules::EveQuest::kChamber
        && (monster.type == d2d::rules::EveQuest::kBaal || world.game_data->monsters.types[std::size_t(monster.type)].id == "baalclone");
    if (ranged && crowded && (nova ? distance < kNovaRoom : !stormy && casts_ >= 3 && distance < 2.2f)) {
        casts_ = 0;
        if (step_from(world, commands, monster, nova ? kPartyRange - 0.5f - distance : 4.f)) return true;
    }
    // In a corridor they queued behind him, whom they can't pass, while he can pass them: back through them he goes.
    if (waits && casts_ >= 3 && blocks_skeletons(world, monster, distance)) {
        casts_ = 0;
        if (step_behind(world, commands, monster)) return true;
    }
    // Leading a party it comes as near as its followers go with it (Brain::assist): from
    // further off it fought alone.
    const bool leading = !lead.offline_follower && follower_here(world);
    const float range = waits ? std::min(attack->range, kSkeletonRange) : stormy ? kStormRange : leading ? std::min(attack->range, kPartyRange) : attack->range;
    const bool in_range = attack->style == AttackStyle::melee ? distance <= 4.f && sight : distance <= range && sight;
    const bool shoots_far = index == wanted && (attack->style == AttackStyle::missile || attack->style == AttackStyle::spot);
    const bool perched = perch_.monster == monster.id && std::hypot(float(monster.unit.x) - perch_.at_x, float(monster.unit.y) - perch_.at_y) < 1.f;
    if (!in_range && perched) {
        if (!sight || distance > kFarShot) {
            if (approach_.to(world, commands, perch_.spot_x, perch_.spot_y, 0.3f) == Walker::State::walking) return true;
            perch_ = {};
            leave(monster.id, kIgnoreTicks);
            return true;
        }
        if (!shoots_far) return true;                                                  // his long shot's to come back yet
    } else if (!in_range) {
        // Round the corner till there's a clear line, however close it is already.
        const float reach = sight && commit_till_ == 0 ? std::max(std::min(range, 6.f) - 0.5f, 0.8f) : 0.8f;
        if (approach_.has_path() && reach != approach_reach_) turn();
        approach_reach_ = reach;
        const auto state = approach_.to(world, commands, float(monster.unit.x), float(monster.unit.y), reach);
        // Storm Casters fly: the Grand Vizier, hurt and alone, fled over the rock where no way leads, and heroes stood
        // eight or nine cells off, a shot clear, till a new game shut the seals again (a dozen times in some 80 games).
        // With rock between them there, he goes round to where there's none.
        if (state == Walker::State::walking) return true;
        if (!shoots_far || !sight || distance > kFarShot) {
            if (shoots_far) {
                if (const auto way = approach_.finder().to_shot(*world.level, float(player.x), float(player.y), float(monster.unit.x), float(monster.unit.y), kFarShot - 1.f); !way.points.empty()) {
                    perch_ = { monster.id, float(monster.unit.x), float(monster.unit.y), way.points.back().first, way.points.back().second };
                    approach_.reset();
                    return true;
                }
            }
            leave(monster.id, kIgnoreTicks);                                       // as near as it gets, and no use
            return true;
        }
    }
    approach_.reset();
    if (now_ - sent_ < kAttackTicks && (attack->style == AttackStyle::melee ? lead.attack_mon >= 0 : false)) return true;
    if (waits && now_ - sent_ < kAttackTicks) return true;                            // as near as he'd throw from, and backs off like one who does
    sent_ = now_;
    turns_ = commit_till_ = 0;
    ++casts_;
    if (waits) return true;
    if (attack->style == AttackStyle::melee) commands.emplace_back(cmd::UseSkill{ skill, float(monster.unit.x), float(monster.unit.y), monster.id, true });
    else if (attack->style == AttackStyle::around) commands.emplace_back(cmd::UseSkill{ skill, float(monster.unit.x), float(monster.unit.y), -1, true });
    else if (lead.character.character_class == d2d::d2s::kDruid) {
        // A Tornado's way, and where a Fissure opens, go by the subtile aimed at: from one spot at one spot every cast
        // misses or none does. So a subtile to the side of the last, over five.
        const float aside = float(shots_++ % 5 - 2) * 0.2f;
        commands.emplace_back(cmd::UseSkill{ skill, float(monster.unit.x) + aside, float(monster.unit.y), -1, true });
    } else commands.emplace_back(cmd::UseSkill{ skill, float(monster.unit.x), float(monster.unit.y), monster.id, true });
    return true;
}

// Amplify Damage doubles what the others' weapons do to them: where most uncursed ones stand, three at least, or on
// a unique, or any at all for one who holds his fire. The build has it below level 24, while the party fights with weapons. In Nightmare a curse costs more than
// it gives: over 24 games from the Keep, Decrepify on packs took deaths from 130 to 108 but Baal's from 9 to 2. In Hell
// Decrepify halves their speed and damage: over six pairs of games of 45 minutes, deaths fell from 55 to 41. Alone it's
// for an act's boss too, whom his skeletons meet without a party: Diablo struck them all down in 10 to 30 seconds.
bool Fighter::curse(World& world, std::vector<Command>& commands) {
    const auto& lead = *world.actor;
    if (lead.character.character_class != d2d::d2s::kNecromancer || now_ - cursed_at_ < kCurseTicks) return false;
    const bool hell = lead.character.header.active_difficulty() == 2;
    const bool duel = fighting_alone(world) && summons(world) && learned(world, skill_named(world, "Decrepify"))
        && std::ranges::any_of(world.fight.monsters, [&](const Monster& other) { return hostile(world, other) && act_boss(world, other) && off_player(world, other) <= kCurseReach; });
    const int skill = skill_named(world, hell || duel ? "Decrepify" : "Amplify Damage");
    if (skill < 0 || !learned(world, skill) || world.fight.skill_status(skill, world.now) != 0) return false;
    // Its own spells need the mana more.
    const int level = d2d::game::skill_level(*world.game_data, lead.character, skill, {});
    if (std::int64_t(d2d::rules::mana_cost(world.game_data->skills.rows[std::size_t(skill)], level)) * 4 > lead.character.stats.get(d2d::d2s::kMana)) return false;
    // A summoner's reaches as far as its points take it (Skills.txt's aurarangecalc, subtiles); the few of a leveling one, kCurseSpan.
    const auto& tables = world.game_data->skills;
    const float span = summons(world) ? float(d2d::rules::eval_calc(tables, tables.rows[std::size_t(skill)].aurarange, {}, skill, level)) / 5.f : kCurseSpan;
    const auto open = [&](const Monster& monster) {
        return hostile(world, monster) && !(monster.curse.skill == skill && world.now < monster.curse.until);
    };
    const Monster* best = nullptr;
    int most = holds_fire(world) ? 0 : kPack - 1;
    for (const auto& monster : world.fight.monsters) {
        if (!open(monster) || off_player(world, monster) > kCurseReach || (!duel && monster.id == cursed_ && now_ - cursed_at_ < 3 * kCurseTicks)) continue;
        if (!clear_line(*world.level, float(lead.player.x), float(lead.player.y), float(monster.unit.x), float(monster.unit.y), kMissileMask)) continue;
        int worth = int(std::ranges::count_if(world.fight.monsters, [&](const Monster& other) {
            return open(other) && std::hypot(other.unit.x - monster.unit.x, other.unit.y - monster.unit.y) <= span; }));
        if (monster.boss == d2d::rules::Boss::unique || monster.boss == d2d::rules::Boss::superunique) worth += kPack;
        if (duel && act_boss(world, monster)) worth += 10 * kPack;
        if (worth > most) { most = worth; best = &monster; }
    }
    if (!best) return false;
    cursed_ = best->id;
    cursed_at_ = now_;
    commands.emplace_back(cmd::UseSkill{ skill, float(best->unit.x), float(best->unit.y), best->id, false });
    return true;
}

// Alex's idea: Lightning Fury for the big packs, Charged Strike for the rest. Where the javelin strikes, a bolt goes to
// each of those within three cells (Skills.txt Param3), and each throw takes a javelin of the stack in her hand, the
// one she strikes with too: she keeps the last few.
bool Fighter::volley(World& world, std::vector<Command>& commands) {
    constexpr float kThrowReach = 8.f, kBoltReach = 3.f;     // cells
    const auto& hero = *world.actor;
    if (!throws_javelins(world, hero)) return false;
    const int skill = skill_named(world, "Lightning Fury");
    if (world.fight.skill_status(skill, world.now) != 0) return false;
    const int stack = world.fight.ammo_index();
    if (stack < 0 || hero.character.items[std::size_t(stack)].quantity <= kJavelinsKept) return false;
    const auto hurt = [&](const Monster& monster) { return hostile(world, monster) && monster.target(*world.game_data).res[3] < 100; };
    const Monster* best = nullptr;
    int most = kThrowPack - 1;
    for (const auto& monster : world.fight.monsters) {
        if (!hurt(monster) || off_player(world, monster) > kThrowReach) continue;
        const int struck = int(std::ranges::count_if(world.fight.monsters, [&](const Monster& other) {
            return hurt(other) && std::hypot(other.unit.x - monster.unit.x, other.unit.y - monster.unit.y) <= kBoltReach; }));
        if (struck <= most || !clear_line(*world.level, float(hero.player.x), float(hero.player.y), float(monster.unit.x), float(monster.unit.y), kMissileMask)) continue;
        most = struck;
        best = &monster;
    }
    if (!best) return false;
    commands.emplace_back(cmd::UseSkill{ skill, float(best->unit.x), float(best->unit.y), best->id, true });
    return true;
}

bool Fighter::supports(const World& world) {
    const int cry = skill_named(world, "War Cry");
    return world.actor->character.character_class == d2d::d2s::kBarbarian && cry >= 0 && learned(world, cry);
}

// War Cry (missile function 7, FUN_005ad3e0) stuns what it strikes for 25 ticks and 5 more a level, 5 seconds at 21:
// one in that time holds a whole pack, on two in reach, or on one with half his mana left. Nine in ten times a champion
// or a unique shrugs it off, an act's boss always (FUN_0057aae0): Battle Cry weakens those, by a quarter of their damage
// and half their defense. A monster has one curse (put_state), so not one that has a curse already.
// In 108 fights of the five at levels 66 to 70 with eight of Hell's monsters they lost 59 life a fight, not 167.
bool Fighter::cry(World& world, std::vector<Command>& commands) {
    if (!supports(world) || now_ - cried_at_ < kCryTicks) return false;
    const auto& lead = *world.actor;
    const auto ready = [&](int skill) {
        if (skill < 0 || !learned(world, skill) || world.fight.skill_status(skill, world.now) != 0) return false;
        const int level = d2d::game::skill_level(*world.game_data, lead.character, skill, {});
        return std::int64_t(d2d::rules::mana_cost(world.game_data->skills.rows[std::size_t(skill)], level)) <= lead.character.stats.get(d2d::d2s::kMana);
    };
    const auto shrugs = [&](const Monster& monster) {
        const auto& type = world.game_data->monsters.types[std::size_t(monster.type)];
        return type.boss_column || type.velocity == 0 || (monster.boss != d2d::rules::Boss::none && monster.boss != d2d::rules::Boss::minion);
    };
    int fresh = 0;
    bool elite = false;
    for (const auto& monster : world.fight.monsters) {
        if (!hostile(world, monster) || off_player(world, monster) > kCryReach) continue;
        if (!shrugs(monster)) fresh += monster.stunned_until <= world.now + std::uint32_t(kCryTicks) * d2d::game::kTickMs;
        else elite = elite || (off_player(world, monster) <= kWeakenReach && d2d::game::curse_takes(*world.game_data, monster) && (monster.curse.skill < 0 || monster.curse.until <= world.now));
    }
    const auto shout = [&](int skill) {
        cried_at_ = now_;
        commands.emplace_back(cmd::UseSkill{ skill, float(lead.player.x), float(lead.player.y), -1, false });
        return true;
    };
    const bool plenty = lead.character.stats.get(d2d::d2s::kMana) * 2 > lead.character.stats.get(d2d::d2s::kMaxMana);
    if (const int skill = skill_named(world, "War Cry"); fresh >= (plenty ? 1 : 2) && ready(skill)) return shout(skill);
    if (const int skill = skill_named(world, "Battle Cry"); elite && ready(skill)) return shout(skill);
    return false;
}

// A supporting Barbarian's shouts last minutes, not the seconds buffs_of trusts them: one is due when someone in reach
// hasn't it (raised, or out of reach the last time) or it runs out, and before the next fight sooner than in one.
bool Fighter::rally(World& world, std::vector<Command>& commands) {
    const auto& lead = *world.actor;
    const std::uint32_t due = world.now + std::uint32_t(hostiles(world, kForageClear) > 0 ? kShoutLeftFighting : kShoutLeft) * 1000;
    for (const std::string_view name : { "Battle Command", "Shout", "Battle Orders" }) {
        const int skill = skill_named(world, name);
        if (skill < 0 || !learned(world, skill)) continue;
        const auto cast = buffed_.find(name);
        const int cast_at = cast == buffed_.end() ? -1000 : cast->second;
        const bool lacking = std::ranges::any_of(world.players, [&](const auto& member) {
            return world.here(*member) && !member->ghost && !member->body
                && std::hypot(member->player.x - lead.player.x, member->player.y - lead.player.y) <= kShoutReach
                && std::ranges::none_of(member->self_states, [&](const auto& state) { return state.skill == skill && state.until > due; });
        });
        if (!lacking || now_ - cast_at < kShoutTicks || world.fight.skill_status(skill, world.now) != 0) continue;
        const int level = d2d::game::skill_level(*world.game_data, lead.character, skill, {});
        if (d2d::rules::mana_cost(world.game_data->skills.rows[std::size_t(skill)], level) > lead.character.stats.get(d2d::d2s::kMana)) continue;
        buffed_[name] = now_;
        commands.emplace_back(cmd::UseSkill{ skill, float(lead.player.x), float(lead.player.y), -1, false });
        return true;
    }
    return false;
}

// Find Item on what a champion, a unique or a superunique left (its drop rolls with his own magic find). On a plain
// corpse Find Potion while someone is short of them, else Find Item, unless a summoner is short of skeletons.
bool Fighter::forage(World& world, Walker& walker, std::vector<Command>& commands) {
    const auto& lead = *world.actor;
    if (lead.character.character_class != d2d::d2s::kBarbarian || d2d::game::in_town(world.level) || lead.held || hostiles(world, kForageClear) > 0) return false;
    const auto ready = [&](std::string_view name) {
        const int skill = skill_named(world, name);
        if (skill < 0 || !learned(world, skill)) return -1;
        const int level = d2d::game::skill_level(*world.game_data, lead.character, skill, {});
        return d2d::rules::mana_cost(world.game_data->skills.rows[std::size_t(skill)], level) <= lead.character.stats.get(d2d::d2s::kMana) ? skill : -1;
    };
    const int item = ready("Find Item"), potion = supports(world) && party_short_of_potions(world) ? ready("Find Potion") : -1;
    if (item < 0 && potion < 0) return false;
    if (lead.pmode >= 0) return true;
    const int plain = potion >= 0 ? potion : skeletons_short(world) ? -1 : item;
    const auto elite = [](const Monster& corpse) { return corpse.boss != d2d::rules::Boss::none && corpse.boss != d2d::rules::Boss::minion; };
    const auto rank = [&](const Monster& corpse) { return std::pair{ !elite(corpse), off_player(world, corpse) }; };
    const Monster* best = nullptr;
    for (const auto& corpse : world.fight.monsters)
        if (corpse.usable_corpse() && world.game_data->monsters.types[std::size_t(corpse.type)].corpse_sel && off_player(world, corpse) <= kForageReach
            && (plain >= 0 || (item >= 0 && elite(corpse))) && (!best || rank(corpse) < rank(*best))
            && clear_line(*world.level, float(lead.player.x), float(lead.player.y), float(corpse.unit.x), float(corpse.unit.y), kWalkMask)) best = &corpse;
    if (!best) return false;
    if (off_player(world, *best) > 1.2f) return walker.to(world, commands, float(best->unit.x), float(best->unit.y), 1.f) == Walker::State::walking;
    commands.emplace_back(cmd::UseSkill{ elite(*best) && item >= 0 ? item : plain, float(best->unit.x), float(best->unit.y), best->id, false });
    return true;
}

// Corpse Explosion does 70 to 120% of the dead one's life, half as fire, to those within half its range: with one point
// and two beside the corpse that's more than a Bone Spear of 20 does to the one it's thrown at. It asks no line of
// sight (Skills.txt's lineofsight, none), so a corpse round a corner will do. One who chains them waits for the mana for
// one: he drinks at a quarter of it, and stood between that and the mana for three.
// ponytail: a Bone Spear through several counts as one hit.
bool Fighter::explode(World& world, std::vector<Command>& commands, const Monster& monster, const Attack& attack, int attack_skill) {
    const auto& lead = *world.actor;
    if (lead.character.character_class != d2d::d2s::kNecromancer) return false;
    const int skill = skill_named(world, "Corpse Explosion");
    if (skill < 0 || !learned(world, skill) || world.fight.skill_status(skill, world.now) != 0) return false;
    const auto& tables = world.game_data->skills;
    const auto& row = tables.rows[std::size_t(skill)];
    const int level = d2d::game::skill_level(*world.game_data, lead.character, skill, {});
    if (std::int64_t(d2d::rules::mana_cost(row, level)) * (chains(world) ? 1 : 3) > lead.character.stats.get(d2d::d2s::kMana)) return false;
    const auto shot = d2d::rules::missile_damage(tables, tables.rows[std::size_t(attack_skill)], world.fight.calc_env(),
                                                 d2d::game::skill_level(*world.game_data, lead.character, attack_skill, {}));
    const int resist = std::min(monster.target(*world.game_data).res[std::size_t(attack.resist)], 100);
    float most = float(shot.elo + shot.ehi) / 512.f * float(100 - resist) / 100.f;       // 256ths, both ends
    const float reach = float(d2d::rules::eval_calc(tables, row.aurarange, {}, skill, level)) / 10.f;
    const int percent = (d2d::rules::eval_calc(tables, row.calc[0], {}, skill, level) + d2d::rules::eval_calc(tables, row.calc[1], {}, skill, level)) / 2;
    const Monster* best = nullptr;
    for (const auto& corpse : world.fight.monsters) {
        if (!corpse.usable_corpse() || off_player(world, corpse) > kCorpseReach || !world.fight.corpse_takes(row.srvstfunc, corpse)) continue;
        const float blast = float(d2d::rules::corpse_life_fine(world.game_data->monsters, corpse.type, corpse.difficulty, corpse.stats.level)) / 256.f * float(percent) / 100.f;
        float worth = 0.f;
        for (const auto& other : world.fight.monsters) {
            if (!hostile(world, other) || std::hypot(other.unit.x - corpse.unit.x, other.unit.y - corpse.unit.y) > reach) continue;
            const auto resists = other.target(*world.game_data).res;
            worth += std::min(blast * float(200 - std::min(resists[0], 100) - std::min(resists[2], 100)) / 200.f, float(other.hit_points));
        }
        if (worth <= most) continue;
        most = worth;
        best = &corpse;
    }
    if (!best) return false;
    commands.emplace_back(cmd::UseSkill{ skill, float(best->unit.x), float(best->unit.y), best->id, false });
    return true;
}

// A summoner's skeletons take the blows, so he raises one from the nearest corpse whenever he has fewer than he may.
// In a fight explode() has the corpses first, he does it with nothing pressing on him, and one with a monster in the
// blast's reach stays for it, once half his skeletons stand.
bool Fighter::raise(World& world, std::vector<Command>& commands) {
    const auto& lead = *world.actor;
    if (lead.pmode >= 0 || now_ - raised_at_ < kRaiseTicks || d2d::game::in_town(world.level) || !summons(world)) return false;
    const auto& tables = world.game_data->skills;
    const int skill = skill_named(world, "Raise Skeleton");
    const auto& row = tables.rows[std::size_t(skill)];
    const auto [have, most] = army_of(world);
    if (have >= most || world.fight.skill_status(skill, world.now) != 0 || hostiles(world, kPressed) > 0) return false;
    const int blast = skill_named(world, "Corpse Explosion");
    const bool spares = have * 2 >= most && blast >= 0 && learned(world, blast);
    const float reach = spares ? float(d2d::rules::eval_calc(tables, tables.rows[std::size_t(blast)].aurarange, {}, blast,
                                                             d2d::game::skill_level(*world.game_data, lead.character, blast, {}))) / 10.f : 0.f;
    const Monster* nearest = nullptr;
    for (const auto& corpse : world.fight.monsters) {
        if (!corpse.usable_corpse() || !world.fight.corpse_takes(row.srvstfunc, corpse)) continue;
        if (off_player(world, corpse) > (nearest ? off_player(world, *nearest) : kCorpseReach)) continue;
        if (spares && std::ranges::any_of(world.fight.monsters, [&](const Monster& other) {
                return hostile(world, other) && std::hypot(other.unit.x - corpse.unit.x, other.unit.y - corpse.unit.y) <= reach; })) continue;
        nearest = &corpse;
    }
    if (!nearest) return false;
    raised_at_ = now_;
    commands.emplace_back(cmd::UseSkill{ skill, float(nearest->unit.x), float(nearest->unit.y), nearest->id, false });
    return true;
}

constexpr float kRedeemReach = 3.f;                                // cells: its 16 subtiles
// Redemption gives 25 life and as much mana for a corpse, one in four of those within its reach every two seconds (Skills.txt).
// A Paladin alone has mana for a dozen hammers: 38 of 42 trips home from two levels of Act 5 were for it, and he had no
// gold for potions. So he stands till he's whole or the corpses are gone. Not in a party, whose others want them. His
// hammers leave them cells away, so he goes over: broke in Nightmare he had fought on with two percent of his mana.
bool Fighter::redeems(const World& world) {
    constexpr float kFarthest = 10.f, kCompany = 8.f;              // cells: as far as he goes for one, and who'd come
    const auto& lead = *world.actor;
    const int skill = lead.character.character_class == d2d::d2s::kPaladin && fighting_alone(world) ? skill_named(world, "Redemption") : -1;
    const auto& stats = lead.character.stats;
    const auto under = [&](int tenths) {
        return stats.get(d2d::d2s::kLife) * 10 < stats.get(d2d::d2s::kMaxLife) * tenths || stats.get(d2d::d2s::kMana) * 10 < stats.get(d2d::d2s::kMaxMana) * tenths; };
    redeeming_ = skill >= 0 && learned(world, skill) && !d2d::game::in_town(world.level) && under(redeeming_ ? 9 : 6) && hostiles(world, kCompany) == 0;
    if (!redeeming_) return false;
    dead_off_ = kFarthest;
    redeeming_ = false;
    for (const auto& corpse : world.fight.monsters) {
        const float off = off_player(world, corpse);
        if (!corpse.usable_corpse() || off >= dead_off_) continue;
        const auto& type = world.game_data->monsters.types[std::size_t(corpse.type)];
        if (!type.corpse_sel || type.no_aura) continue;
        const float dead_x = float(corpse.unit.x), dead_y = float(corpse.unit.y);
        if (off > kRedeemReach && !clear_line(*world.level, float(lead.player.x), float(lead.player.y), dead_x, dead_y, kWalkMask)) continue;
        redeeming_ = true;
        dead_off_ = off;
        dead_x_ = dead_x;
        dead_y_ = dead_y;
    }
    return redeeming_;
}

void Fighter::to_the_dead(World& world, Walker& walker, std::vector<Command>& commands) const {
    if (redeeming_ && dead_off_ > kRedeemReach) walker.to(world, commands, dead_x_, dead_y_, 1.f);
}

// Static Field takes a quarter of what life is left (FUN_005c9800), so it's worth most on what has most: a unique
// over two fifths of its life, or an act's boss down to a twelfth (Diablo has 41,000, and killed whole parties that
// had him at a fifth), and over the difficulty's floor (StaticFieldMin). It reaches a few cells from her: she steps
// in for it with seven tenths of her own life. One her spells do next to nothing to, right down: alone with fire she
// struck the Grand Vizier of Chaos with her staff, up to a hundred minutes a game. In Baal's throne room, where all of
// them have to die, any such one: a last Minion of Destruction, 95% fire and proof against cold, stood there till a new game.
bool Fighter::static_field(World& world, Walker& walker, std::vector<Command>& commands) {
    const auto& lead = *world.actor;
    if (lead.character.character_class != d2d::d2s::kSorceress || now_ - fielded_at_ <= kFieldTicks) return false;
    const int skill = skill_named(world, "Static Field");
    if (skill < 0 || !learned(world, skill) || world.fight.skill_status(skill, world.now) != 0) return false;
    const auto& tables = world.game_data->skills;
    const int level = d2d::game::skill_level(*world.game_data, lead.character, skill, {});
    const float reach = float(d2d::rules::eval_calc(tables, tables.rows[std::size_t(skill)].aurarange, {}, skill, level)) / 5.f - 0.2f;
    if (reach < kFieldReach) return false;
    const int floor = world.game_data->static_field_min[std::size_t(std::clamp(world.fight.game_difficulty, 0, 2))];
    const Monster* boss = nullptr;
    for (const auto& monster : world.fight.monsters) {
        if (!hostile(world, monster)) continue;
        const bool big = monster.boss == d2d::rules::Boss::unique || monster.boss == d2d::rules::Boss::superunique
            || act_boss(world, monster) || (world.level->id == d2d::rules::EveQuest::kThrone && shrugs_off(world, monster));
        const int least = act_boss(world, monster) ? std::max(floor + 5, 8) : shrugs_off(world, monster) ? floor + 3 : std::max(floor + 10, 40);
        if (!big || std::int64_t(monster.hit_points) * 100 <= std::int64_t(monster.stats.hit_points) * least) continue;
        if (monster.target(*world.game_data).res[3] >= 75) continue;                      // lightning
        if (!boss || off_player(world, monster) < off_player(world, *boss)) boss = &monster;
    }
    if (!boss) return false;
    const float distance = off_player(world, *boss);
    if (distance <= reach) {
        fielded_at_ = now_;
        commands.emplace_back(cmd::UseSkill{ skill, float(lead.player.x), float(lead.player.y), -1, false });
        return true;
    }
    if (distance > reach + (act_boss(world, *boss) ? kBossFieldStep : kFieldStep) || lead.character.stats.fixed(d2d::d2s::kLife) * 10 <= lead.character.stats.fixed(d2d::d2s::kMaxLife) * 7) return false;
    if (walker.to(world, commands, float(boss->unit.x), float(boss->unit.y), reach - 0.3f) == Walker::State::walking) return true;
    // As near as the ground lets her: her other spells, and another look in a while. She stood behind a wall for it.
    fielded_at_ = now_ + kFieldAgainTicks;
    return false;
}

// Straight away from the monster, or aside where the ground doesn't let it.
bool Fighter::step_from(const World& world, std::vector<Command>& commands, const Monster& monster, float step) {
    const auto& player = world.actor->player;
    // Right on top of it any way is away: from the same spot he was sent to where he stood.
    const bool on_top = std::hypot(float(player.x - monster.unit.x), float(player.y - monster.unit.y)) < 0.1f;
    const float away_x = on_top ? 1.f : float(player.x - monster.unit.x), away_y = on_top ? 0.f : float(player.y - monster.unit.y);
    const float length = std::hypot(away_x, away_y);
    for (const auto& [turn_x, turn_y] : { std::pair{ 1.f, 0.f }, std::pair{ 0.7f, 0.7f }, std::pair{ 0.7f, -0.7f }, std::pair{ 0.f, 1.f }, std::pair{ 0.f, -1.f } }) {
        const float to_x = float(player.x) + (away_x * turn_x - away_y * turn_y) / length * step;
        const float to_y = float(player.y) + (away_x * turn_y + away_y * turn_x) / length * step;
        if (!clear_line(*world.level, float(player.x), float(player.y), to_x, to_y, kWalkMask)) continue;
        // Not back through a warp: a fresh Move into its click box takes it.
        if (std::ranges::any_of(world.level->warps, [&](const d2d::game::LevelWarp& warp) { return World::warp_clicked(warp, to_x, to_y); })) continue;
        retreat_ = 22;
        commands.emplace_back(cmd::Move{ to_x, to_y, true });
        return true;
    }
    return false;
}

// Out from beside a boss about to blow up, a step further than its blast reaches (difficulty + 4 subtiles), or dolls.
bool Fighter::leave_blast(const World& world, std::vector<Command>& commands) {
    if (retreat_ > 0 && world.actor->player.walking) return false;       // fight() counts it down
    for (const auto& monster : world.fight.monsters) {
        const float reach = float(monster.difficulty + 4) / 5.f + 0.6f;
        if (off_player(world, monster) < reach && about_to_blow(world, monster) && step_from(world, commands, monster, 2.5f)) {
            approach_.reset();
            return true;
        }
    }
    const auto* doll = deadly_doll(world);
    if (!doll || !step_from(world, commands, *doll, 3.f)) return false;
    approach_.reset();
    return true;
}

// What burns every frame on the spot it lies on: fire walls, a meteor's fire, gas. The nearest ground clear of it, and of
// those the one with the fewest monsters about.
bool Fighter::leave_fire(const World& world, std::vector<Command>& commands) {
    constexpr float kBurns = 0.6f, kClear = 1.f;                  // cells from the middle of a flame
    const auto& lead = *world.actor;
    const auto& player = lead.player;
    if (lead.pmode >= 0 || (retreat_ > 0 && player.walking)) return false;
    const auto burning = [&](float spot_x, float spot_y, float reach) {
        return std::ranges::any_of(world.fight.missiles, [&](const auto& flame) {
            return !flame.friendly && flame.info && flame.info->size > 0 && (flame.info->emax > 0 || !flame.info->skill.empty())
                && std::hypot(flame.velocity_x, flame.velocity_y) < 0.1f && std::hypot(flame.x - spot_x, flame.y - spot_y) < reach; });
    };
    const auto here_x = float(player.x), here_y = float(player.y);
    if (!burning(here_x, here_y, kBurns)) return false;
    for (const float step : { 1.5f, 2.5f, 3.5f }) {
        float best_x = 0, best_y = 0;
        std::ptrdiff_t fewest = -1;
        for (int turn = 0; turn < 8; ++turn) {
            const float angle = float(turn) * 0.7854f;
            const float to_x = here_x + std::cos(angle) * step, to_y = here_y + std::sin(angle) * step;
            if (burning(to_x, to_y, kClear) || !clear_line(*world.level, here_x, here_y, to_x, to_y, kWalkMask)) continue;
            if (std::ranges::any_of(world.level->warps, [&](const d2d::game::LevelWarp& warp) { return World::warp_clicked(warp, to_x, to_y); })) continue;
            const auto about = std::ranges::count_if(world.fight.monsters, [&](const Monster& monster) {
                return hostile(world, monster) && std::hypot(float(monster.unit.x) - to_x, float(monster.unit.y) - to_y) <= kPressed; });
            if (fewest < 0 || about < fewest) { fewest = about; best_x = to_x; best_y = to_y; }
        }
        if (fewest < 0) continue;
        retreat_ = 22;
        approach_.reset();
        commands.emplace_back(cmd::Move{ best_x, best_y, true });
        return true;
    }
    return false;
}

bool Fighter::step_behind(const World& world, std::vector<Command>& commands, const Monster& monster) {
    const auto& player = world.actor->player;
    float furthest = off_player(world, monster) + 1.f, to_x = 0, to_y = 0;
    bool found = false;
    for (const auto& pet : world.actor->pets) {
        const float pet_x = float(pet.monster.unit.x), pet_y = float(pet.monster.unit.y);
        if (!pet.monster.alive() || pet.where != world.level || std::hypot(pet_x - float(player.x), pet_y - float(player.y)) > kBehindReach) continue;
        if (!clear_line(*world.level, float(player.x), float(player.y), pet_x, pet_y, kWalkMask)) continue;
        const float off = std::hypot(pet_x - float(monster.unit.x), pet_y - float(monster.unit.y));
        if (off <= furthest || std::ranges::any_of(world.level->warps, [&](const d2d::game::LevelWarp& warp) { return World::warp_clicked(warp, pet_x, pet_y); })) continue;
        furthest = off;
        to_x = pet_x;
        to_y = pet_y;
        found = true;
    }
    if (!found) return false;
    retreat_ = 22;
    commands.emplace_back(cmd::Move{ to_x, to_y, true });
    return true;
}
bool Fighter::step_out(const World& world, std::vector<Command>& commands) {
    const auto& player = world.actor->player;
    float pack_x = 0, pack_y = 0;
    int count = 0;
    for (const auto& monster : world.fight.monsters)
        if (hostile(world, monster) && off_player(world, monster) <= kPressed) {
            pack_x += float(monster.unit.x);
            pack_y += float(monster.unit.y);
            ++count;
        }
    if (count == 0) return false;
    float away_x = float(player.x) - pack_x / float(count), away_y = float(player.y) - pack_y / float(count);
    if (std::hypot(away_x, away_y) < 0.1f) away_x = 1.f;
    const float length = std::hypot(away_x, away_y);
    float best_x = 0, best_y = 0;
    int fewest = count;
    for (const float turn : { 0.f, 0.785f, -0.785f, 1.571f, -1.571f, 2.356f, -2.356f }) {
        const float to_x = float(player.x) + (away_x * std::cos(turn) - away_y * std::sin(turn)) / length * 5.f;
        const float to_y = float(player.y) + (away_x * std::sin(turn) + away_y * std::cos(turn)) / length * 5.f;
        if (!clear_line(*world.level, float(player.x), float(player.y), to_x, to_y, kWalkMask)) continue;
        if (std::ranges::any_of(world.level->warps, [&](const d2d::game::LevelWarp& warp) { return World::warp_clicked(warp, to_x, to_y); })) continue;
        const int there = int(std::ranges::count_if(world.fight.monsters, [&](const Monster& monster) {
            return hostile(world, monster) && std::hypot(float(monster.unit.x) - to_x, float(monster.unit.y) - to_y) <= kPressed; }));
        if (there < fewest) { fewest = there; best_x = to_x; best_y = to_y; }
    }
    if (fewest >= count) return false;                // no better ground in reach
    retreat_ = 22;
    casts_ = 0;
    approach_.reset();
    commands.emplace_back(cmd::Move{ best_x, best_y, true });
    return true;
}

void Fighter::tend_aura(World& world, std::vector<Command>& commands, bool fighting) {
    // The one that is on, not the one selected: a death ends it and leaves it selected, and a Paladin raised gave none.
    if (const int aura = redeeming_ ? skill_named(world, "Redemption") : aura_for(world, fighting); aura >= 0 && now_ - aura_at_ > 50 && world.actor->aura != aura) {
        aura_at_ = now_;
        commands.emplace_back(cmd::SelectSkill{ aura, false });
    }
}

// Alex's: an Assassin keeps Burst of Speed up, for her traps go down at the attack's speed, and Fade instead when her
// resistances want it: fire, cold or lightning under kFadeUnder without it, the difficulty's penalty counted.
bool Fighter::wants_fade(const World& world) {
    constexpr int kFadeUnder = 50, kAskTicks = 125;
    if (now_ - fade_asked_ < kAskTicks) return fades_;
    fade_asked_ = now_;
    const auto& hero = world.actor->character;
    const int fade = skill_named(world, "Fade");
    // The panel's own numbers have the Fade that's on in them.
    const auto bare = d2d::game::panel_stats(*world.game_data, hero.header, hero.items, hero.stats);
    fades_ = fade >= 0 && learned(world, fade) && std::ranges::any_of(std::array{ 0, 1, 2 }, [&](int which) { return bare.res[std::size_t(which)] < kFadeUnder; });
    return fades_;
}

bool Fighter::buff(World& world, std::vector<Command>& commands, bool fighting) {
    const auto& lead = *world.actor;
    if (d2d::game::in_town(world.level) || lead.pmode >= 0) return false;
    tend_aura(world, commands, fighting);
    if (supports(world)) return rally(world, commands);
    // In a fight too: a Holy Shield that runs out among them is what kills.
    for (const auto& [name, seconds, till_gone] : buffs_of(lead.character.character_class)) {
        const int skill = skill_named(world, name);
        if (skill < 0 || !learned(world, skill)) continue;
        if ((name == "Quickness" || name == "Fade") && wants_fade(world) != (name == "Fade")) continue;
        // A summoner's golem stands with his skeletons: another as soon as it falls, not by the clock.
        const bool golem = name == "Clay Golem" && summons(world);
        // And one where he is, when they're cut off from him.
        const bool alone = golem && fighting && unhelped_ > kCutOffTicks;
        if (golem && standing(world, skill) > 0 && !alone) continue;
        if (till_gone && still_on(world, skill)) continue;
        if (name == "Hurricane" && hostiles(world, kStormStart) == 0) continue;
        if (const auto cast = buffed_.find(name); cast != buffed_.end() && now_ - cast->second < (golem ? kGolemTicks : seconds * 25)) continue;
        if (world.fight.skill_status(skill, world.now) != 0) continue;
        // Not at the cost of the attacks: a third of the mana at hand at the most.
        const int level = d2d::game::skill_level(*world.game_data, lead.character, skill, {});
        if (std::int64_t(d2d::rules::mana_cost(world.game_data->skills.rows[std::size_t(skill)], level)) * (till_gone ? 1 : 3) > lead.character.stats.get(d2d::d2s::kMana)) continue;
        buffed_[name] = now_;
        commands.emplace_back(cmd::UseSkill{ skill, float(lead.player.x), float(lead.player.y), -1, false });
        return true;
    }
    return false;
}

}  // namespace d2d::autopilot
