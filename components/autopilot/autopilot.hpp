// SPDX-License-Identifier: GPL-3.0-or-later
// Native autopilot brain: one tick reads a Snapshot and the World behind it
// and returns commands the World already understands (protocol.hpp). Off
// until enabled.
#pragma once

#include "errands.hpp"
#include "fighter.hpp"
#include "route.hpp"
#include "types.hpp"
#include "walker.hpp"

#include <character.hpp>
#include <world.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace d2d::autopilot {

[[nodiscard]] Snapshot snapshot_from(d2d::game::World& world);
// Pause the offline leader during a rescue, leaving followers free to channel.
[[nodiscard]] bool waiting_for_rescue(const d2d::game::World& world);
// Save the current actor for a party restart.
[[nodiscard]] d2d::game::Character rejoining_member(d2d::game::World& world, int difficulty);
// The lead player as a save of this moment would load again, for a new game
// in `difficulty`: the item in hand back in the bags, a lost corpse along.
[[nodiscard]] d2d::game::Character rejoining(d2d::game::World& world, int difficulty);

// The character level an act's boss is left alone until.
[[nodiscard]] int readiness_level(int difficulty, int act, bool alone = false);
// How long three close calls send the leader off to train, unless a level comes first.
[[nodiscard]] int training_ticks(int difficulty, bool alone);

// Skills.txt names and the points each is to get, in order. builds.cpp
struct SkillPlan {
    std::string_view name;
    int want = 1;
    int from = 0;               // not before this level
    bool alone = false;         // only by a hero with no party
};
inline constexpr int kEndgameLevel = 24;
// The level a class goes over to its endgame plan at: that one, a Druid later.
[[nodiscard]] int endgame_level(int character_class);
[[nodiscard]] int endgame_level(const Snapshot& snap);        // later for some classes alone
// An offline follower walks onto gold this close; the leader leaves it to a poorer one.
inline constexpr float kPartyGoldReach = 3.f;
[[nodiscard]] std::vector<SkillPlan> skill_plan(int character_class, bool endgame);
[[nodiscard]] int next_skill_index(const Snapshot& snap, bool endgame);
// A follower is off to the Countess on its own: she's left to it, and the game goes on till it's back.
[[nodiscard]] bool runner_away(const d2d::game::World& world);
// Skill points the endgame plan has no use for: what a reset would free.
[[nodiscard]] int misspent_points(const Snapshot& snap);
inline constexpr int kMisspent = 8;   // this many are worth a reset
// A Barbarian's Battle Orders is that far behind what a fresh start at this level would give it.
[[nodiscard]] bool behind_plan(const Snapshot& snap);
// Akara's reset would put the points to better use.
[[nodiscard]] bool gains_by_reset(const Snapshot& snap);
[[nodiscard]] int next_stat(const Snapshot& snap);
[[nodiscard]] int skill_id_named(const Snapshot& snap, std::string_view name);
[[nodiscard]] int class_skill_index(const Snapshot& snap, std::string_view name);
[[nodiscard]] int aura_for(const d2d::game::World& world, bool fighting);

// Trade points for an identified rare ring, independent of the wearer's build.
[[nodiscard]] float rare_ring_points(const d2d::d2s::Item& ring);
// Any identified ring with at least 20% magic find belongs to the finder.
[[nodiscard]] bool magic_find_ring(const d2d::d2s::Item& item);
// Spare rare rings and magic find rings in the bag, after upgrades.
[[nodiscard]] std::optional<ItemFate> spare_ring_fate(const d2d::d2s::Item& item);
[[nodiscard]] ItemFate item_fate(const ItemView& item, int character_level);
[[nodiscard]] bool is_potion(std::string_view code);
[[nodiscard]] bool is_healing(std::string_view code);
[[nodiscard]] bool is_mana(std::string_view code);
[[nodiscard]] bool is_rejuv(std::string_view code);
[[nodiscard]] int potion_count(const Snapshot& snap, bool healing);
[[nodiscard]] int belt_slot_for(const Snapshot& snap, bool healing, bool mana, bool rejuv);
// A healing potion from the belt for the hero's own mercenary at half its life or less, while the hero keeps two.
bool heal_guard(const Snapshot& snap, Decision& decision);

// Drinks a potion of a kind asked for, the belt's first, else the bags'. Whether there was one.
bool drink(const Snapshot& snap, Decision& decision, bool healing, bool mana, bool rejuv);

// Who does what in each act's town (MonStats hcIdx), -1 nobody.
[[nodiscard]] int healer_npc(int act);
// What the dead mercenary costs to have back, and whether the purse runs to it with as much again left over.
[[nodiscard]] int revival_price(const d2d::game::World& world);
[[nodiscard]] bool affords_revival(const Snapshot& snap, int short_lives = 0);
[[nodiscard]] int repair_npc(int act);
[[nodiscard]] int hire_npc(int act);
[[nodiscard]] int town_of_act(int act);
[[nodiscard]] const NpcView* find_npc(const Snapshot& snap, int hc_idx);
// Where that one stands; before the rooms round them came up, where the
// town's map puts them.
[[nodiscard]] std::optional<Spot> whereabouts(const Snapshot& snap, int hc_idx);
[[nodiscard]] const NpcView* find_operate(const Snapshot& snap, int operate_fn);

// farm.cpp
[[nodiscard]] std::string_view farm_name(std::string_view key);
[[nodiscard]] int farm_level(std::string_view key);
// What a party of `heroes` runs once Hell's story is done: the player's own pick, else what pays best.
[[nodiscard]] std::string_view farm_after_story(const Status& status, std::size_t heroes);
[[nodiscard]] std::string_view next_farm_target(std::string_view key);
[[nodiscard]] std::vector<std::string_view> farm_targets();
// The run's next errand; Kind::none once it's done. `slain`: the bosses dead
// this game, `cleared`: the levels done.
[[nodiscard]] Errand farm_errand(const d2d::game::World& world, std::string_view key, const std::set<int>& slain, const std::set<int>& cleared);

inline constexpr float kPartyShopReach = 2.5f;     // cells: a follower this near the leader buys from its open shop
inline constexpr int kPartyShopTicks = 40;         // and in this many goes at most
inline constexpr float kPartyShopCall = 20.f;      // one this near who still has something to buy is waited for
inline constexpr int kPartyShopWait = 125;         // this many ticks at most

// The trips back to town, and what they can't mend.
struct TownTrips {
    enum : unsigned { kHealing = 1, kMana = 2, kSmith = 4, kBags = 8, kGuard = 16 };      // what for
    static constexpr int kAgainTicks = 1500;         // the least from one to the next
    int last = -100000;                              // the last one's end
    unsigned unmet = 0;                              // what it left as it was: that waits twice as long each time
    int futile = 0;                                  // how many in a row left something
    [[nodiscard]] bool due(unsigned needs, int now) const;
    void made(unsigned needs, int now);              // one's over, with these still there
};

// One stay in town: each chore runs once, and a vendor window stays
// open until shopping is done so it cannot flash open and closed.
struct TownMemory {
    bool in_visit = false;
    bool healed = false, gambled = false, stashed = false, hired = false, party_hired = false, respecced = false;
    bool shared = false;            // gear handed round the party
    bool cleared = false;           // keepsakes put by before the shops
    int unstashed = 0;              // pieces brought out of the stash to sell
    int stash_piece = -1;           // the next, -1 not looked for yet
    int fetched = 0;                // pieces brought out of it to wear
    int fetch_piece = -1;           // the next, -1 not looked for yet
    int sent = -1;                  // the last piece sent to the shared stash
    int socket_ticks = 0;           // beside Larzuk with a polearm for him
    int hire_ticks = 0;             // beside the hire NPC, for the followers' own mercenaries
    int respec_ticks = 0;           // beside Akara, for the followers to ask for theirs
    int vendor = 0;                 // which of the act's shops is next
    bool opened = false;            // its window was asked for
    bool bought_gear = false, repaired = false, gambling = false;
    int pieces = 0;                 // of gear bought from this one
    bool sold_potions = false;      // for room: the shops are gone round once more for others
    bool refilling = false;         // that round
    int mended = 0;                 // one by one, short of the price for all
    int wait_ticks = 0, heal_ticks = 0;
    int held_ticks = 0;             // this window kept open for the followers
    int last_item_count = -1;
    int buys_without_gain = 0;
    int gambles = 0;
    int short_lives = 0;            // times in a row the mercenary fell within minutes of coming back; outlives the visit
    std::int64_t gear_gold = -1;    // left of what it may spend on gear for now, -1 not worked out yet; outlives the visit
    int moves = 0;                  // items carried to and from the stash
    Walker walker;
};

void reset_town(TownMemory& town);
// Akara's reset is there to take and the points are in the wrong places.
[[nodiscard]] bool wants_respec(const Snapshot& snap);
// Whether a hero of the party wants Akara's reset, or will once she has paid them for the Den.
[[nodiscard]] bool party_wants_respec(d2d::game::World& world);
// What the acting follower has coming that the leader has had already: a reward to ask a townsman
// beside it for, one to use, Akara's reset.
[[nodiscard]] std::vector<d2d::game::Command> own_reward(d2d::game::World& world);
[[nodiscard]] bool town_has_code(const Snapshot& snap, std::string_view code);
// True when the visit's chores are done and the brain may leave town.
[[nodiscard]] bool tick_town(TownMemory& town, const Snapshot& snap, Status& status, Decision& decision);
// Bags put right between fights, anywhere: the hand emptied, finds
// identified, the better gear put on, the belt filled. Whether it did anything.
bool tidy_bags(const Snapshot& snap, Decision& decision);
// An offline follower's gear from the leader's open shop, with its own purse, -1 none.
[[nodiscard]] int party_gear_want(const Snapshot& snap);

// The index in fight.monsters of the nearest live one an errand's after, -1 none.
[[nodiscard]] int quarry(const d2d::game::World& world, int monster);
// Whether a party goes from cage to cage for the barbarians, and fights only who is near the way.
[[nodiscard]] bool straight_to_cages(const Snapshot& snap, const Errand& errand);
[[nodiscard]] bool off_reach(const Snapshot& snap, float spot_x, float spot_y, float reach);

// A boss an errand is after, over lava or the void, whom nothing thrown from this side brings lower any more.
class Stalemate {
public:
    // Once a tick; `apart` is whether no straight walk leads to him, `off` how many cells he is off. True after three
    // minutes near him without a new low.
    [[nodiscard]] bool over(int monster, std::int64_t life, bool apart, float off);

private:
    int monster_ = -1, ticks_ = 0;
    std::int64_t lowest_ = 0;
};

enum class Driver { solo, party, independent };

class Brain {
    friend struct CountessTrip;
public:
    void set_enabled(bool enabled);
    void set_paused(bool paused);
    void set_build(Build build) { status_.build = build; }
    void set_mode(Mode mode);
    void set_farm_target(std::string_view key);
    void toggle();
    void toggle_pause();
    void cycle_mode();
    void cycle_farm_target();
    // The client began another game after save_and_restart or next_difficulty.
    void new_game();
    void return_to_town() { going_home_ = fleeing_ = true; }
    void new_hero();
    [[nodiscard]] bool enabled() const { return status_.enabled; }
    [[nodiscard]] bool paused() const { return status_.paused; }
    [[nodiscard]] const Status& status() const { return status_; }
    [[nodiscard]] Decision tick(const Snapshot& snap);
    // One brain per seat. No decision for a missing seat or another level's turn.
    [[nodiscard]] std::optional<Decision> tick_for(d2d::game::World& world, int player_id, Driver driver);
    // Give living partners time to rescue the leader before requesting a new game.
    [[nodiscard]] Decision tick_party(d2d::game::World& world);
    // One local teammate's turn. Only the leader may change areas or restart.
    void assist(d2d::game::World& world, d2d::game::World::Player& member, std::vector<d2d::game::Order>& orders);

private:
    struct Explored { std::vector<bool> rooms; int target = -1; };

    static constexpr int exit_life(int difficulty) { return difficulty >= 2 ? 30 : 25; }
    static constexpr int retreat_life(int difficulty) { return exit_life(difficulty) + 18; }
    Decision decide(const Snapshot& snap, bool independent);
    void protect_member(const Snapshot& snap, Decision& decision);
    void survive(const Snapshot& snap, Decision& decision, bool independent = false);
    // Its turn as the leader while a hero raises another.
    [[nodiscard]] Decision hold(d2d::game::World& world);
    void spend_points(const Snapshot& snap, Decision& decision);
    void field(const Snapshot& snap, Decision& decision);
    void restart(Decision& decision, std::string_view why);
    [[nodiscard]] bool loot(const Snapshot& snap, Decision& decision);
    // A shrine, a well or a chest close by, used on the way past.
    [[nodiscard]] bool break_way(const Snapshot& snap, Decision& decision);
    [[nodiscard]] bool wayside(const Snapshot& snap, Decision& decision);
    // Whether it still waits for what fell, before a new game.
    bool lingers(const Snapshot& snap);
    [[nodiscard]] bool wants_town(const Snapshot& snap) const;
    [[nodiscard]] unsigned needs_town(const Snapshot& snap) const;      // TownTrips' needs
    [[nodiscard]] Errand next(const Snapshot& snap);
    [[nodiscard]] Errand rune_run(const Snapshot& snap, const Errand& story);
    [[nodiscard]] bool earning_at_countess() const { return rune_run_ && rune_kind_ == 3; }
    [[nodiscard]] Errand socket_run(const Snapshot& snap, const Errand& story);
    [[nodiscard]] std::optional<Errand> shield_run(const Snapshot& snap, const Errand& story);
    [[nodiscard]] Errand hell_run(const Snapshot& snap, const Errand& story);
    bool plays_on_ = false;                                   // it would have left the game, but a runner's away
    [[nodiscard]] Errand meanwhile(const Snapshot& snap, const Errand& story);
    [[nodiscard]] Errand muster(const Snapshot& snap, const Errand& story);
    // Whether the player stands on `level`; walks on towards it when not.
    [[nodiscard]] bool travel(const Snapshot& snap, Decision& decision, int level);
    [[nodiscard]] bool light_waypoint(const Snapshot& snap, Decision& decision, int target = 0);
    // One of the freed prisoners who wait for their portal, null for none.
    [[nodiscard]] const d2d::game::Monster* freed_waiting(const d2d::game::World& world) const;
    // Up to them. Whether that's what this tick went on.
    [[nodiscard]] bool meet_freed(const Snapshot& snap, Decision& decision);
    void run(const Snapshot& snap, Decision& decision, const Errand& errand);
    void pick(const Snapshot& snap, Decision& decision, const Errand& errand);
    void talk(const Snapshot& snap, Decision& decision, const Errand& errand);
    void kill(const Snapshot& snap, Decision& decision, const Errand& errand);
    void operate(const Snapshot& snap, Decision& decision, const Errand& errand);
    void cube(const Snapshot& snap, Decision& decision, const Errand& errand);
    void wield_and_strike(const Snapshot& snap, Decision& decision, const Errand& errand);
    // Walks every room of the level; true when it has seen them all.
    // `object`, if any: the rooms the map has one in come first.
    [[nodiscard]] bool explore(const Snapshot& snap, Decision& decision, bool sweep = false, int object = -1);
    void failed(const Errand& errand, Decision& decision);
    // The level to gain experience on now: the hardest suited one there's a way to, 0 none.
    [[nodiscard]] int grind_spot(const Snapshot& snap);
    void note_danger(const Snapshot& snap);
    // The Decision Inspector's trace of this tick, into status_.decision (decision.cpp).
    void inspect(const Snapshot& snap, bool rescuing = false);
    [[nodiscard]] bool to(const Snapshot& snap, Decision& decision, float goal_x, float goal_y, float radius);
    // The walk there, over teleport pads where no floor leads.
    Walker::State stride(const Snapshot& snap, Decision& decision, float goal_x, float goal_y, float radius);

    Status status_{};
    Phase phase_ = Phase::idle;
    TownMemory town_{};
    Walker walker_;
    // Where stride() is off to, and the pad it steps on first (none: it asked, and there's no need or no use).
    struct PadWalk { const d2d::game::Level* level = nullptr; float goal_x = 0, goal_y = 0; std::optional<PathFinder::Pad> pad; int asked = 0; } pad_walk_{};
    Fighter fighter_;
    LevelGraph graph_;
    Errand errand_{};
    Stalemate stalemate_;
    int rescue_wait_ = 0;
    int supply_at_ = 0;                            // no supply run before this tick (assist)
    int behind_ticks_ = 0;                         // a follower's time without a cell's headway (assist)
    float behind_x_ = 0, behind_y_ = 0;
    int ticks_ = 0, errand_ticks_ = 0, stage_ = 0, tries_ = 0, wait_ = 0;
    int heal_at_ = -1000, guard_heal_at_ = -1000, mana_at_ = -1000;
    TownTrips trips_;
    int level_at_ = -1, still_ = 0;                // the watchdog's: where, and for how long nothing came of it
    std::int64_t town_exp_ = 0;                    // experience as it last came to town
    std::map<int, std::int64_t> progress_;         // by level
    std::map<int, int> worn_;                      // a boss about by its id -> its life when that last counted as progress
    bool was_dead_ = false, going_home_ = false, fleeing_ = false, town_done_ = false, farm_locked_ = false;
    bool baal_stocked_ = false;
    bool stocked_ = false;                         // home for potions before the Ancients, once a game
    float aim_x_ = 0, aim_y_ = 0;                   // a follower's: where the leader last struck or cast at a monster
    int aim_at_ = -1000;                            // and when
    int portal_at_ = -1000;
    int portal_asked_ = -1000;                      // the tick he last clicked a portal
    int on_spot_at_ = -1000;                       // when it was last on the level it gains experience on
    int back_out_ = 0, back_out_level_ = 0;        // the neighbour a dead-end piece of a level is left by
    int respec_trips_ = 0;                 // to Akara for the party's resets, this character
    // To the Countess this character: for Stealth's runes, Nightmare's for Insight's, and back in Normal for its low ones;
    // the last, alone, for gold and a Spirit's.
    std::array<int, 4> rune_runs_{};
    std::size_t rune_kind_ = 0;            // which of them it's on
    int socket_games_ = 0;                 // new games to take Larzuk a polearm, this character
    bool awaiting_sockets_ = false;        // this one's
    bool rune_run_ = false;                // one's on
    int shield_games_ = 0;                 // new games to look over Fara's shields, this character
    bool shield_game_ = false;             // this one's
    bool shield_trip_ = false;             // on the way there, over the games between
    bool mustering_ = false;               // a summoner alone raises a new army before he goes on
    int muster_from_ = 0;                  // from there: not back by the portal he left it by
    float held_x_ = 0, held_y_ = 0;        // where the way home has kept him, and for how long
    int held_ticks_ = 0;
    int gear_up_till_ = 0;                 // farming from somewhere easier till this tick
    int farm_difficulty_ = -1;             // the one left for that, to go back to
    int difficulty_at_ = -1;               // what dangers_ were met in
    bool guard_down_ = false;         // the mercenary's dead, and when it last wasn't:
    int guard_up_at_ = 0;
    bool broke_ = false;              // the party has no potions and no gold for any: it earns some before the story goes on
    std::int64_t loot_worth_ = -1;    // what its loot to sell would bring, looked at once a second while it's poor; -1 not yet
    int setbacks_ = 0, grind_to_ = 0, grind_till_ = 0, gear_gold_till_ = 0;     // close calls; the level to gain first, or till this tick
    int grind_spot_ = 0, grind_at_ = -1000, grind_key_ = -1;       // grind_spot's answer, when, and for what
    int loot_item_ = -1, loot_ticks_ = 0;
    std::set<std::tuple<int, int, int>> left_items_;     // level and subtile of what on the floor isn't worth another try
    int wayside_ = -1, wayside_ticks_ = 0, wayside_asks_ = 0;    // the object wayside() is on, for how long, and how long by it
    std::set<std::pair<int, int>> passed_by_;       // level and object it isn't to try again, this game
    std::set<std::pair<int, int>> broken_;      // barrels and urns asked to break, by level and index
    std::pair<int, int> breaking_{ 0, -1 };     // the one it's at
    int break_ticks_ = 0;
    std::set<std::string_view> given_up_;           // errands, by label, this game
    struct Lamp { int level = 0, tries = 0, asked = 0; } lamp_;     // light_waypoint's, at that level's
    std::set<int> unlit_;                           // levels whose waypoint it couldn't light, or passed by, this game
    std::map<std::string_view, int> failures_;      // over games
    struct Danger { int times = 0, till = 0, spells = 0; };
    std::map<int, Danger> dangers_;                 // levels it had to run from, over games: not to level in till that tick
    std::set<int> cleared_, slain_, visited_;
    std::set<std::tuple<int, int, int>> trail_;      // the ground walked on this errand: level, 8 x 8 cells
    std::map<int, Explored> explored_;
};

}  // namespace d2d::autopilot
