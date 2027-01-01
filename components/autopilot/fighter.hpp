// SPDX-License-Identifier: GPL-3.0-or-later
// Whom to fight, with what, and from where: one tick of combat at a time.
#pragma once

#include "walker.hpp"

#include <protocol.hpp>
#include <world.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace d2d::autopilot {

enum class AttackStyle {
    melee,      // walks up and swings at the unit
    missile,    // flies at it: a clear line
    spot,       // lands on its spot: a clear line
    around,     // cast where the player stands, among them
    trap,       // laid by it, a few at a time
};

struct Attack {
    std::string_view name;       // Skills.txt's
    AttackStyle style = AttackStyle::melee;
    float range = 1;             // cells
    int resist = 0;              // MonStats' ResDm, ResMa, ResFi, ResLi, ResCo, ResPo
};
// A class's attacks, best first (builds.cpp).
[[nodiscard]] const std::vector<Attack>& attacks_of(int character_class);
// Its lasting spells and how many seconds each is trusted to last.
// `till_gone`: cast again only once it's gone, those seconds at least between two.
struct Buff { std::string_view name; int seconds = 60; bool till_gone = false; };
[[nodiscard]] const std::vector<Buff>& buffs_of(int character_class);

// The skeletons of the hero whose turn it is, and the most he may have: 0 for one who's no summoner.
struct Army { int alive = 0, most = 0; };
[[nodiscard]] Army army_of(const d2d::game::World& world);

class Fighter {
public:
    // Fights the nearest hostile within `radius` cells, `wanted` (a monster's
    // index, -1 none) first. Whether it took the tick.
    bool fight(d2d::game::World& world, Walker& walker, std::vector<d2d::game::Command>& commands, float radius, int wanted = -1, bool sweep = false, bool leveling = false);
    // A Paladin's aura for a fight, or for the way (Vigor), in town too.
    void tend_aura(d2d::game::World& world, std::vector<d2d::game::Command>& commands, bool fighting);
    // Auras, armours, shouts: whether it cast one.
    bool buff(d2d::game::World& world, std::vector<d2d::game::Command>& commands, bool fighting);
    // A summoning Necromancer's next skeleton from a corpse near him. Whether he raised one.
    bool raise(d2d::game::World& world, std::vector<d2d::game::Command>& commands);
    // Whether a Paladin alone, worn down and with no one about, has corpses near his Redemption can take.
    bool redeems(const d2d::game::World& world);
    // Over to those corpses, then he stands.
    void to_the_dead(d2d::game::World& world, Walker& walker, std::vector<d2d::game::Command>& commands) const;
    // A Barbarian's Find Potion on a corpse close by while someone in the party is short of them, else Find Item: whether it took the tick.
    bool forage(d2d::game::World& world, Walker& walker, std::vector<d2d::game::Command>& commands);
    // The hostile monsters within `radius` cells.
    [[nodiscard]] int hostiles(const d2d::game::World& world, float radius) const;
    // Those who can hurt the hero from there: a pack left alone too, unless a wall's between.
    [[nodiscard]] int threats(const d2d::game::World& world, float radius) const;
    // Those of them with nothing between them and the player.
    [[nodiscard]] int in_sight(const d2d::game::World& world, float radius) const;
    [[nodiscard]] bool ignores(int monster) const;
    // Whether the monster it's fighting is still hostile and within `reach` cells of (x, y).
    [[nodiscard]] bool engaged_near(const d2d::game::World& world, float spot_x, float spot_y, float reach) const;
    void forget();
    void crossed();                              // over a level's edge on foot: those left alone stay so
    // Only what's within `reach` cells of (x, y) is fought from now on: a follower's leader stands there.
    void guard(float spot_x, float spot_y, float reach) { guard_x_ = spot_x; guard_y_ = spot_y; guard_reach_ = reach; help_reach_ = 0; }
    // Or within `reach` cells of there: what the leader is fighting.
    void help(float spot_x, float spot_y, float reach) { help_x_ = spot_x; help_y_ = spot_y; help_reach_ = reach; }
    void tick() { ++now_; }
    [[nodiscard]] PathFinder& approach_finder() { return approach_.finder(); }

private:
    [[nodiscard]] int choose(const d2d::game::World& world, float radius, int wanted, bool sweep, bool leveling) const;
    // `saving`: a spell passed over to keep mana in reserve.
    [[nodiscard]] const Attack* attack_for(d2d::game::World& world, const d2d::game::Monster& monster, float distance, int& skill, bool& saving) const;

    // An act's boss nearly dead is left to a hero with more magic find, for a few seconds.
    bool leaves_kill(const d2d::game::World& world);
    int finish_on_ = -1, finish_since_ = 0;      // that boss, and since when
    int now_ = 0;
    [[nodiscard]] bool in_bounds(const d2d::game::Monster& monster) const;       // of guard() and help
    float guard_x_ = 0, guard_y_ = 0, guard_reach_ = 0;      // guard()'s, 0 anywhere
    float help_x_ = 0, help_y_ = 0, help_reach_ = 0;         // help()'s, 0 none
    int target_ = -1, target_life_ = 0;
    float target_off_ = 0;
    int no_progress_ = 0;
    int sent_ = 0, since_ = 0;     // when the last attack went out, and when it took this target up (a long fight's last look at it)
    int since_life_ = 0;           // the target's life then
    int retreat_ = 0;              // ticks of stepping back left
    struct Seen { int tick = -1000; std::int64_t life = 0; };
    std::array<Seen, 25> lives_{};  // the hero's life over the last second, a tick a slot
    int casts_ = 0;
    int unhelped_ = 0;             // ticks a summoner has waited by a monster none of his skeletons was at
    int shots_ = 0;                // a Druid's spells thrown: each a little beside the last
    int aura_ = -1, aura_at_ = -100;
    struct Left { int until = 0, times = 0, dropped = 0; };
    void leave(int monster, int ticks);          // alone for so long, twice that the next time
    // Gone for and dropped once more: left alone the fourth time, with what stands by it if nothing's in sight (`pack`).
    void dropped(const d2d::game::World& world, int monster, bool pack);
    // Walks out of the pack pressing on the hero, to the ground fewest are near. Whether it went.
    bool step_out(const d2d::game::World& world, std::vector<d2d::game::Command>& commands);
    // `step` cells away from the monster. Whether there was ground for it.
    bool step_from(const d2d::game::World& world, std::vector<d2d::game::Command>& commands, const d2d::game::Monster& monster, float step);
    // Back to where the last of his skeletons near him stands, off `monster`: they can't pass him, he can pass them.
    bool step_behind(const d2d::game::World& world, std::vector<d2d::game::Command>& commands, const d2d::game::Monster& monster);
    // Away from a boss whose death blast would kill the hero. Whether it went.
    bool leave_blast(const d2d::game::World& world, std::vector<d2d::game::Command>& commands);
    // Alone against the High Council, or a Barbarian at Diablo's seals, and losing: back the way the hero came, to fight the one or two who follow. Whether
    // that's what it's at.
    bool draw_out(d2d::game::World& world, std::vector<d2d::game::Command>& commands);
    struct Draw {
        int level = 0;                                   // where `came_by` is: the way in, a cell or so apart
        std::vector<std::pair<float, float>> came_by;
        float back_x = 0, back_y = 0;
        int until = 0, waits_till = 0;                   // on the way back, then standing there
        int times = 0, left = 0;                         // since one of them fell, and how many there were
    };
    Draw draw_;
    // Out of a monster's fire or gas that lies where the hero stands. Whether it went.
    bool leave_fire(const d2d::game::World& world, std::vector<d2d::game::Command>& commands);
    bool cage(d2d::game::World& world, std::vector<d2d::game::Command>& commands);     // a lone Necromancer's Bone Prison round a boss
    // A Necromancer's Amplify Damage on a pack or a boss.
    bool curse(d2d::game::World& world, std::vector<d2d::game::Command>& commands);
    // A Necromancer's Corpse Explosion, where it does more than the attack would to the monster.
    static bool explode(d2d::game::World& world, std::vector<d2d::game::Command>& commands, const d2d::game::Monster& monster, const Attack& attack, int attack_skill);
    // An Amazon's Lightning Fury into a big pack, while she has javelins to spare. Whether she threw.
    static bool volley(d2d::game::World& world, std::vector<d2d::game::Command>& commands);
    // Whether the acting hero is a Barbarian built for the party: he has War Cry.
    [[nodiscard]] static bool supports(const d2d::game::World& world);
    // His War Cry on a pack, his Battle Cry on what that can't stun.
    bool cry(d2d::game::World& world, std::vector<d2d::game::Command>& commands);
    int cried_at_ = -100;
    // His shouts, for everyone in reach who hasn't them or soon won't.
    bool rally(d2d::game::World& world, std::vector<d2d::game::Command>& commands);
    std::map<int, int> caged_;                  // whom a Bone Prison went round, and when
    int cursed_ = -1, cursed_at_ = -100;         // the monster it was cast at, and when
    int raised_at_ = -100;
    bool redeeming_ = false;
    float dead_x_ = 0.f, dead_y_ = 0.f, dead_off_ = 0.f;                  // the nearest of them
    // A Sorceress's Static Field on a boss, or the short step in to it.
    bool static_field(d2d::game::World& world, Walker& walker, std::vector<d2d::game::Command>& commands);
    int fielded_at_ = -100;
    std::unordered_map<int, Left> ignored_;      // by monster id
    std::unordered_map<std::string_view, int> buffed_;   // a buff -> when it was cast
    bool wants_fade(const d2d::game::World& world);
    int fade_asked_ = -1000;                             // when wants_fade last looked
    bool fades_ = false;                                 // and what it found
    Walker approach_;
    struct Perch { int monster = -1; float at_x = 0, at_y = 0, spot_x = 0, spot_y = 0; };
    Perch perch_;                                // where the one it's after, out of any way's reach, can be shot from
    float approach_reach_ = 0;                   // how near its target that way goes
    void turn();                                 // another target or way than a moment ago: committed after a run of them
    int turns_ = 0, turned_at_ = -100;           // that run, and when the last was
    int commit_till_ = 0;                        // it keeps to its target and the way round to it till then, 0 not
};

}  // namespace d2d::autopilot
