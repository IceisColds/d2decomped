// SPDX-License-Identifier: GPL-3.0-or-later
// Carrying an errand out: the way there over edges, through warps,
// waypoints and portals, then the talk, the kill, the chest or the lever.
#include "autopilot.hpp"
#include "gear.hpp"
#include "runewords.hpp"

#include <d2s_items.hpp>
#include <item_price.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <monster_ids.hpp>
#include <object_ids.hpp>
#include <protocol.hpp>
#include <quests_act3.hpp>
#include <quests_act4.hpp>
#include <quests_act5.hpp>
#include <wear.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

namespace d2d::autopilot {

namespace {

using d2d::game::World;
namespace cmd = d2d::game::cmd;
namespace place = d2d::d2s::item_location;
namespace panel = d2d::d2s::item_panel;
namespace ids = d2d::rules::level_ids;
namespace operate_fn = d2d::rules::operate_fn;

constexpr int kAskTicks = 20;              // between two goes at the same object
constexpr int kTries = 10;                 // goes before an errand counts as failed

Spot spot_of(const World& world, int npc) {
    const auto& placed = world.level->npcs[std::size_t(npc)];
    if (!placed.path.empty() && std::size_t(npc) < world.npc_states.size()) return { float(world.npc_states[std::size_t(npc)].x), float(world.npc_states[std::size_t(npc)].y) };
    return { placed.x, placed.y };
}

// The nearest of the level's objects and townsfolk that `wanted` takes, -1 none.
int nearest_npc(const World& world, auto&& wanted) {
    const auto& player = world.actor->player;
    int best = -1;
    float best_off = std::numeric_limits<float>::max();
    for (std::size_t npc = 0; npc < world.level->npcs.size(); ++npc) {
        if (!wanted(world.level->npcs[npc]) || (npc < world.npc_states.size() && world.npc_states[npc].hidden)) continue;
        const auto [spot_x, spot_y] = spot_of(world, int(npc));
        if (const float off = std::hypot(spot_x - float(player.x), spot_y - float(player.y)); off < best_off) { best_off = off; best = int(npc); }
    }
    return best;
}

// How near to go to what's asked for, after `waited` ticks of asking from `radius` off. No answer: out of its reach
// there (a wall between), so closer, as the path leads round. One goal at a time, or it'd walk to and fro between two.
float asked_reach(int waited, float radius) { return std::min(radius, waited > 6 * kAskTicks ? 0.8f : waited > 3 * kAskTicks ? 1.2f : radius); }

// The level's object with that OperateFn: its index if its room is up, and its spot either way.
struct Placed { int npc = -1; std::optional<Spot> spot; };
Placed operated_by(const World& world, int operate) {
    const auto& player = world.actor->player;
    const int npc = nearest_npc(world, [&](const auto& object) { return object.operate_fn == operate; });
    return { npc, npc >= 0 ? std::optional<Spot>(spot_of(world, npc)) : placed_operate(*world.game_data, *world.level, operate, float(player.x), float(player.y)) };
}

const d2d::d2s::Item* carried(const World& world, std::string_view code) {
    const auto& lead = *world.actor;
    if (lead.held && lead.held->code == code) return &*lead.held;
    const auto found = std::ranges::find(lead.character.items, code, &d2d::d2s::Item::code);
    return found == lead.character.items.end() ? nullptr : &*found;
}

// What goes into the Cube for `code`.
std::vector<std::string_view> parts_of(std::string_view code) {
    if (code == "hst") return { "msf", "vip" };
    if (code == "qf2") return { "qf1", "qey", "qbr", "qhr" };
    return { "leg", "tbk" };
}

// What the leader never lays down: quest items, the Cube and the tomes, runes, and the potions it wants to carry.
// For something to sell only some of the potions stay, those in the belt with them, and all that isn't for sale. `pressed`
// keeps as few of the potions, and what isn't for sale may go.
bool never_dropped(const World& world, const d2d::d2s::Item& item, bool for_sale, bool pressed = false) {
    if (world.by_hand.has(item)) return true;                  // a person's
    const auto base = world.game_data->rules.item_base.find(item.code);
    if ((base != world.game_data->rules.item_base.end() && base->second.quest > 0) || item.code == "box" || item.code == "tbk" || item.code == "ibk") return true;
    if (const auto* info = d2d::rules::info_of(world.game_data->rules, item); info && d2d::rules::type_is(world.game_data->rules, info->type, "rune"))
        return rune_kept(world, item.code) || fate_of(world, item) != ItemFate::sell;
    constexpr int kRejuvsHeld = 4;                             // the others for a quest item's place
    if (is_rejuv(item.code)) return std::ranges::count_if(world.actor->character.items, [](const auto& had) { return had.panel != panel::kStash && is_rejuv(had.code); }) <= kRejuvsHeld;
    if (!is_healing(item.code) && !is_mana(item.code)) return for_sale && item.code != "tsc" && item.code != "isc" && fate_of(world, item) != ItemFate::sell;
    const bool healing = is_healing(item.code);
    constexpr int kHealingHeld = 8, kManaHeld = 4;
    return std::ranges::count_if(world.actor->character.items, [&](const auto& had) {
        return had.panel != panel::kStash && (healing ? is_healing(had.code) : is_mana(had.code)); }) <= (for_sale || pressed ? healing ? kHealingHeld : kManaHeld : potions_wanted(world, healing));
}

}  // namespace

bool lay_down(const World& world, std::vector<d2d::game::Command>& commands) {
    const auto& lead = *world.actor;
    if (!lead.held) return false;
    const auto base = world.game_data->rules.item_base.find(lead.held->code);
    const bool dear = lead.held->code == "box" || (base != world.game_data->rules.item_base.end() && base->second.quest > 0);
    if (!dear && !world.by_hand.has(*lead.held)) { commands.emplace_back(cmd::Drop{ lead.held->id }); return true; }
    const auto& tables = world.game_data->rules;
    const auto [width, height] = d2d::rules::item_size(tables, lead.held->code);
    for (const auto& item : lead.character.items) {
        if (item.location != place::kStored || item.panel != panel::kInventory || never_dropped(world, item, false) || keepsake(item)) continue;
        const auto [across, down] = d2d::rules::item_size(tables, item.code);
        if (across < width || down < height) continue;
        commands.emplace_back(cmd::ToGrid{ panel::kInventory, item.column, item.row });
        return true;
    }
    return false;
}

bool stow_part(const World& world, std::vector<d2d::game::Command>& commands) {
    const auto& lead = *world.actor;
    if (lead.held || !carried(world, "box")) return false;
    for (const std::string_view made : { std::string_view("hst"), std::string_view("qf2") })
        for (const auto part : parts_of(made)) {
            const auto* item = carried(world, part);
            if (!item || item->location != place::kStored || item->panel != panel::kInventory) continue;
            const auto [column, row] = room_in(world, panel::kCube, *item);
            if (column < 0) continue;
            commands.emplace_back(cmd::ToCursor{ item->id });
            commands.emplace_back(cmd::ToGrid{ panel::kCube, column, row });
            return true;
        }
    return false;
}

// d2d's own: in full bags the cheapest things were laid down one by one, wherever they lay, till a Flail's two by three
// cells happened to be free: every potion went, and with none left to go the quest began again. Of all the places of
// `wanted`'s size, the one that costs least is cleared, a thing a tick: moved to other free cells, or laid down.
// False when nothing may go. For something to sell a potion counts at what it costs to buy again.
// `pressed` is the second try, for a quest item: a rich Druid's bags were full of potions he wanted, so Khalim's Flail
// never fitted and he began the game again eight times over. Then all but a few of them may go.
static bool clear_place(const World& world, const d2d::d2s::Item& wanted, std::vector<d2d::game::Command>& commands, int sale, bool pressed) {
    constexpr std::int64_t kMoved = 1, kDropped = 10, kDear = 1000000, kKeepsake = 100 * kDear;    // what isn't for sale goes last
    struct Packed { const d2d::d2s::Item* item; int width, height; bool stays; std::int64_t worth; };
    const auto& tables = world.game_data->rules;
    const auto& character = world.actor->character;
    const auto& layout = world.game_data->inv_layout[std::size_t(character.header.cls % 7)];
    std::vector<Packed> bags;
    for (const auto& item : character.items) {
        if (item.location != place::kStored || item.panel != panel::kInventory) continue;
        const auto [width, height] = d2d::rules::item_size(tables, item.code);
        const bool cheap = is_potion(item.code) || item.code == "tsc" || item.code == "isc" || fate_of(world, item) == ItemFate::sell;
        const auto base = tables.item_base.find(item.code);
        const std::int64_t price = sale > 0 && is_potion(item.code) && base != tables.item_base.end() ? base->second.cost
                                                                                                      : std::max(d2d::rules::item_price(tables, item, "akara", true, character.header), 0);
        bags.push_back({ &item, width, height, never_dropped(world, item, sale > 0, pressed), kDropped + price + (cheap ? 0 : keepsake(item) ? kKeepsake : kDear) });
    }
    std::ranges::stable_sort(bags, [](const Packed& one, const Packed& other) { return std::pair(one.stays, one.worth) > std::pair(other.stays, other.worth); });
    std::vector<bool> taken(std::size_t(layout.cols * layout.rows));
    const auto fill = [&](std::vector<bool>& cells, int column, int row, int width, int height) {
        for (int down = row; down < std::min(row + height, layout.rows); ++down)
            for (int across = column; across < std::min(column + width, layout.cols); ++across) cells[std::size_t(down * layout.cols + across)] = true;
    };
    const auto free_in = [&](const std::vector<bool>& cells, int width, int height) {
        for (int row = 0; row + height <= layout.rows; ++row)
            for (int column = 0; column + width <= layout.cols; ++column) {
                bool open = true;
                for (int cell = 0; open && cell < width * height; ++cell) open = !cells[std::size_t((row + cell / width) * layout.cols + column + cell % width)];
                if (open) return std::pair{ column, row };
            }
        return std::pair{ -1, -1 };
    };
    for (const auto& one : bags) fill(taken, one.item->column, one.item->row, one.width, one.height);
    const auto [width, height] = d2d::rules::item_size(tables, wanted.code);
    std::int64_t least = std::numeric_limits<std::int64_t>::max();
    std::vector<d2d::game::Command> first;                     // of the best place, its first step
    for (int row = 0; row + height <= layout.rows; ++row)
        for (int column = 0; column + width <= layout.cols; ++column) {
            auto cells = taken;
            fill(cells, column, row, width, height);
            std::int64_t cost = 0;
            std::vector<d2d::game::Command> step;
            bool clears = true;
            for (const auto& one : bags) {
                if (one.item->column >= column + width || one.item->column + one.width <= column || one.item->row >= row + height || one.item->row + one.height <= row) continue;
                const auto [to_column, to_row] = free_in(cells, one.width, one.height);
                if (to_column < 0 && one.stays) { clears = false; break; }
                cost += to_column < 0 ? one.worth : kMoved;
                if (to_column >= 0) fill(cells, to_column, to_row, one.width, one.height);
                if (!step.empty()) continue;
                step.emplace_back(cmd::ToCursor{ one.item->id });
                if (to_column < 0) step.emplace_back(cmd::Drop{ one.item->id });
                else step.emplace_back(cmd::ToGrid{ panel::kInventory, to_column, to_row });
            }
            if (!clears || step.empty() || cost >= least) continue;
            least = cost;
            first = std::move(step);
        }
    if (sale > 0 && least >= sale) return false;
    // Rather than something dear in that place, or with none to clear, what sells for least goes from anywhere: the
    // rest can move there.
    if (least >= kDear)
        if (const auto cheapest = std::ranges::find(bags.rbegin(), bags.rend(), false, &Packed::stays); cheapest != bags.rend() && cheapest->worth < least) {
            first.clear();
            first.emplace_back(cmd::ToCursor{ cheapest->item->id });
            first.emplace_back(cmd::Drop{ cheapest->item->id });
        }
    commands.insert(commands.end(), std::make_move_iterator(first.begin()), std::make_move_iterator(first.end()));
    return !first.empty();
}

bool make_way(const World& world, const d2d::d2s::Item& wanted, std::vector<d2d::game::Command>& commands, int sale) {
    if (clear_place(world, wanted, commands, sale, false)) return true;
    const auto base = world.game_data->rules.item_base.find(wanted.code);
    return base != world.game_data->rules.item_base.end() && base->second.quest > 0 && clear_place(world, wanted, commands, sale, true);
}

// Hell's Frigid Highlands cleared room by room till the cages turned up took parties 29 minutes a game. This way it took 15,
// over seven pairs of games, and they were left more experience in five.
// A Necromancer alone, six pairs: less time there in five, and past the prisoners within three hours in five, not three.
// ponytail: the lower difficulties still clear it; not tried there.
bool straight_to_cages(const Snapshot& snap, const Errand& errand) {
    return errand.quest == d2d::rules::RescueQuest::kQuest && errand.kind == Errand::Kind::clear && snap.difficulty >= 2;
}

bool off_reach(const Snapshot& snap, float spot_x, float spot_y, float reach) { return std::hypot(spot_x - snap.x, spot_y - snap.y) > reach; }

int quarry(const World& world, int monster) {
    const auto& player = world.actor->player;
    const bool council = monster == kSuperUnique + d2d::rules::BlackenedTempleQuest::kCouncil[0];
    const bool ancient = std::ranges::contains(d2d::rules::RiteQuest::kAncients, monster);
    int best = -1;
    float best_off = std::numeric_limits<float>::max();
    for (std::size_t index = 0; index < world.fight.monsters.size(); ++index) {
        const auto& found = world.fight.monsters[index];
        if (found.align != 0 || !found.targetable()) continue;
        const bool wanted = monster >= kSuperUnique ? found.super == monster - kSuperUnique || (council && d2d::rules::monster_ids::is_council(found.type))
                                                : found.type == monster || (ancient && std::ranges::contains(d2d::rules::RiteQuest::kAncients, found.type));
        if (!wanted) continue;
        if (const float off = float(std::hypot(found.unit.x - player.x, found.unit.y - player.y)); off < best_off) { best_off = off; best = int(index); }
    }
    return best;
}

Walker::State Brain::stride(const Snapshot& snap, Decision& decision, float goal_x, float goal_y, float radius) {
    constexpr float kSameGoal = 3.f;           // cells a monster gone for may move
    auto& world = *snap.world;
    const bool same = pad_walk_.level == world.level && std::hypot(pad_walk_.goal_x - goal_x, pad_walk_.goal_y - goal_y) < kSameGoal;
    if (!same) pad_walk_ = {};
    if (pad_walk_.pad) {
        const auto& [pad, other] = *pad_walk_.pad;
        if (pad_walk_.asked > 0 && std::hypot(other.first - snap.x, other.second - snap.y) < std::hypot(pad.first - snap.x, pad.second - snap.y)) {
            pad_walk_ = {};                    // through: on from here
            walker_.reset();
            return Walker::State::walking;
        }
        if (off_reach(snap, pad.first, pad.second, PathFinder::kPadReach + 0.2f)) {
            const auto state = walker_.to(world, decision.commands, pad.first, pad.second, PathFinder::kPadReach);
            if (state != Walker::State::arrived) return state;
        }
        const int npc = nearest_npc(world, [&](const auto& object) {
            return object.operate_fn == operate_fn::kTeleportPad && std::hypot(object.x - pad.first, object.y - pad.second) < 1.f; });
        if (pad_walk_.asked++ % kAskTicks == 0 && npc >= 0) decision.commands.emplace_back(cmd::Interact{ npc });
        if (pad_walk_.asked <= 15 * kAskTicks) return Walker::State::walking;
        pad_walk_ = {};
        return Walker::State::stuck;
    }
    const auto state = walker_.to(world, decision.commands, goal_x, goal_y, radius);
    if (walker_.reached() || same || !off_reach(snap, goal_x, goal_y, radius + 0.2f)) return state;
    pad_walk_ = { world.level, goal_x, goal_y, walker_.finder().pad_towards(*world.game_data, *world.level, snap.x, snap.y, goal_x, goal_y, radius) };
    if (!pad_walk_.pad) return state;
    walker_.reset();
    return Walker::State::walking;
}

bool Brain::to(const Snapshot& snap, Decision& decision, float goal_x, float goal_y, float radius) {
    const auto state = stride(snap, decision, goal_x, goal_y, radius);
    if (state == Walker::State::stuck) { ++tries_; walker_.reset(); }
    return state == Walker::State::arrived;
}

// Lights the waypoint of a level passed through: the way back is short then.
// Whether that's what this tick went on. Its waiting is its own, and what it gives up is that level's waypoint: counted
// with the errand's, heroes gave up beside one at once, and lit no other till the next new game. From there a
// Necromancer who had fled Andariel walked ten levels back to her, twice.
bool Brain::light_waypoint(const Snapshot& snap, Decision& decision, int target) {
    auto& world = *snap.world;
    const int level = world.level->id;
    if (going_home_ || unlit_.contains(level) || !has_waypoint(*world.game_data, level) || waypoint_lit(world, level)) return false;
    const auto lamp = operated_by(world, operate_fn::kWaypoint);
    if (!lamp.spot) return false;
    if (lamp_.level != level) {
        lamp_ = { .level = level };
        if (target > 0 && waypoint_out_of_the_way(world, graph_, target)) { unlit_.insert(level); return false; }
    }
    const auto state = stride(snap, decision, lamp.spot->first, lamp.spot->second, 1.5f);
    if (state == Walker::State::stuck) {
        walker_.reset();
        if (++lamp_.tries > 3) unlit_.insert(level);
    } else if (state == Walker::State::arrived) {
        if (++lamp_.asked % kAskTicks == 1 && lamp.npc >= 0) decision.commands.emplace_back(cmd::Interact{ lamp.npc });
        if (lamp_.asked > 15 * kAskTicks) unlit_.insert(level);
    }
    return true;
}

// Their cage's portal opens once a freed prisoner has a hero within 16 subtiles (RescueQuest): a leader who
// broke the door from further off went on, searched the level again and again, and began a new game.
const d2d::game::Monster* Brain::freed_waiting(const World& world) const {
    if (given_up_.contains("Freed prisoners")) return nullptr;
    const auto waiting = std::ranges::find_if(world.fight.monsters, [&](const d2d::game::Monster& prisoner) {
        const int cage = prisoner.alive() ? world.rescue.cage_of(prisoner.id) : -1;
        return cage >= 0 && world.rescue.portal_due(cage) && std::ranges::contains(world.rescue.freed_ids, prisoner.id);
    });
    return waiting == world.fight.monsters.end() ? nullptr : &*waiting;
}

bool Brain::meet_freed(const Snapshot& snap, Decision& decision) {
    const auto* waiting = freed_waiting(*snap.world);
    if (!waiting) return false;
    if (to(snap, decision, waiting->unit.x, waiting->unit.y, 2.f)) ++wait_;
    if (tries_ > 3 || wait_ > 10 * kAskTicks) { given_up_.insert("Freed prisoners"); tries_ = wait_ = 0; }
    return true;
}

bool Brain::travel(const Snapshot& snap, Decision& decision, int level) {
    auto& world = *snap.world;
    if (level <= 0 || world.level->id == level) return true;
    if (!going_home_) phase_ = Phase::travel;
    if (breaking_.second >= 0 && break_way(snap, decision)) return false;
    if (back_out_level_ != world.level->id) back_out_ = 0;
    if (back_out_ == 0 && light_waypoint(snap, decision, level)) return false;
    const auto* scroll = carried(world, "tbk");
    if (!scroll || scroll->quantity <= 0) scroll = carried(world, "tsc");
    const bool can_leave = scroll && !snap.in_town && !no_way_home(world);
    const auto hop = next_hop_to(world, graph_, level, can_leave, mustering_ ? muster_from_ : 0);
    auto state = Walker::State::walking;
    // At the spot an object, a portal or a waypoint is used from: `ask` every so often.
    const auto use = [&](const std::optional<Spot>& spot, float radius, auto&& ask, bool at_once = false) {
        if (!spot) { if (explore(snap, decision)) state = Walker::State::stuck; return; }
        const float reach = asked_reach(wait_, radius);
        if (off_reach(snap, spot->first, spot->second, reach < radius ? reach + 0.2f : radius + 0.5f) && !to(snap, decision, spot->first, spot->second, reach)) return;
        if (++wait_ % kAskTicks == 1 || at_once) ask();
        if (wait_ > 25 * kAskTicks) { wait_ = 0; state = Walker::State::stuck; }
    };
    // On the side of the level that doesn't lead there: back out, and in again by another way. With stairs next as well:
    // a party fought over the Flayer Jungle's border into a corner of it gave up there at once, for a new game.
    const auto back_out = [&](int next) {
        for (const int other : graph_.from(world.level->id)) {
            if (other == next || !graph_.walks(world.level->id, other)) continue;
            walker_.reset();
            if (walker_.over(world, decision.commands, other) == Walker::State::stuck) continue;
            back_out_ = other;
            back_out_level_ = world.level->id;
            if (lamp_.level == back_out_level_) { unlit_.erase(back_out_level_); lamp_ = {}; }      // its waypoint may be on the other side too
            state = Walker::State::walking;
            return;
        }
    };
    if (back_out_ > 0 && (hop.kind == Hop::Kind::edge || hop.kind == Hop::Kind::warp)) {
        if (walker_.over(world, decision.commands, back_out_) != Walker::State::stuck) return false;
        back_out_ = 0;
        walker_.reset();
        if (break_way(snap, decision)) return false;
        if (++tries_ >= 4) failed(errand_, decision);
        return false;
    }
    switch (hop.kind) {
    case Hop::Kind::none:
        if (++wait_ > 100) { wait_ = 0; failed(errand_, decision); }
        return false;
    case Hop::Kind::edge:
        state = walker_.over(world, decision.commands, hop.level, hop.onward);
        if (state == Walker::State::stuck && !walker_.has_path()) back_out(hop.level);
        break;
    case Hop::Kind::warp:
        state = walker_.through(world, decision.commands, hop.index);
        if (state == Walker::State::stuck && !walker_.reached()) back_out(hop.level);
        break;
    case Hop::Kind::object: {
        const auto passage = operated_by(world, hop.index);
        use(passage.spot, 2.f, [&] { if (passage.npc >= 0) decision.commands.emplace_back(cmd::Interact{ passage.npc }); });
        break;
    }
    case Hop::Kind::portal: {
        const auto& entry = world.portal[std::size_t(hop.index)];
        // Diablo's bone prison between him and the portal he came by: another where he stands. A Necromancer who had
        // brought Diablo down to 3% stood in one for two minutes, on his way home, till a new game made Diablo whole.
        if (going_home_ && can_leave && std::size_t(hop.index) / 2 == world.actor->portal_pair / 2 && off_reach(snap, entry.x, entry.y, 2.5f)) {
            constexpr int kHeldTicks = 50;
            if (off_reach(snap, held_x_, held_y_, 1.f)) { held_x_ = snap.x; held_y_ = snap.y; held_ticks_ = 0; }
            else if (++held_ticks_ > kHeldTicks && world.actor->pmode < 0 && ticks_ - portal_at_ > 75) {
                held_ticks_ = 0;
                portal_at_ = ticks_;
                decision.commands.emplace_back(cmd::UseItem{ scroll->id });
                return false;
            }
        }
        // Into it at once: the count between two asks runs on from what he did before, so he stood by an open portal up
        // to 20 ticks with monsters on him, till his life was gone and he left the game.
        constexpr int kPortalAskTicks = 5;
        const bool idle = world.actor->pmode < 0 && world.actor->take_portal != hop.index && ticks_ - portal_asked_ >= kPortalAskTicks;
        use(Spot{ entry.x, entry.y }, 2.5f, [&] {
            portal_asked_ = ticks_;
            decision.commands.emplace_back(cmd::Interact{ -2000 - hop.index });
        }, idle);
        break;
    }
    case Hop::Kind::waypoint: {
        const auto lamp = operated_by(world, operate_fn::kWaypoint);
        use(lamp.spot, 1.5f, [&] { if (lamp.npc >= 0) decision.commands.emplace_back(cmd::Waypoint{ lamp.npc, hop.level }); });
        break;
    }
    case Hop::Kind::town_portal:
        if (world.actor->pmode < 0 && ticks_ - portal_at_ > 75) { portal_at_ = ticks_; decision.commands.emplace_back(cmd::UseItem{ scroll->id }); }
        break;
    }
    if (state == Walker::State::stuck) {
        walker_.reset();
        if (break_way(snap, decision)) return false;
        if (++tries_ >= 4) failed(errand_, decision);
    }
    return false;
}

int Brain::grind_spot(const Snapshot& snap) {
    // Short of both potions and gold: somewhere easier, till there's some again. Not at first: easier is
    // the moor it has just emptied, and the healer asks nothing.
    const bool poor = snap.level >= 10 && potion_count(snap, true) < 2 && snap.gold + snap.world->actor->character.stats.get(d2d::d2s::kGoldBank) < std::int64_t(snap.level) * 20;
    const bool gearing = ticks_ < gear_up_till_;
    // Back in Nightmare from Hell without a potion, a hero alone earns them around its third act: in the last he left
    // the game 10 times over 150 minutes, there 6, for about the same experience.
    const bool down = snap.difficulty == 1 && snap.level >= 66 && snap.world->players.size() < 2;
    const int suited = gearing && farm_difficulty_ < 0 ? std::max(snap.level - 20, 1) : broke_ ? std::max(snap.level - (down ? 22 : 8), 1) : poor ? std::max(snap.level - 4, 1) : snap.level;
    const int key = (suited * 1000 + snap.level_id) * 200 + int(cleared_.size());
    if (key == grind_key_ && ticks_ - grind_at_ < 250) return grind_spot_;
    grind_key_ = key;
    grind_at_ = ticks_;
    const auto pick = [&] { return grind_level(snap.difficulty, story_act(*snap.world), suited, [&](int level) {
        if (keep_shut(*snap.world, level)) return true;
        const auto feared = [&](int place) { const auto danger = dangers_.find(place); return danger != dangers_.end() && danger->second.till > ticks_; };
        return std::ranges::any_of(way_to(*snap.world, graph_, level), feared) || cleared_.contains(level) || feared(level) || (level != snap.level_id && next_hop_to(*snap.world, graph_, level, true).kind == Hop::Kind::none); }); };
    grind_spot_ = pick();
    if (grind_spot_ == 0 && !dangers_.empty()) {               // nowhere's safe: the easiest of them again
        dangers_.clear();
        grind_spot_ = pick();
    }
    return grind_spot_;
}

void Brain::failed(const Errand& errand, Decision& decision) {
    if (errand.kind == Errand::Kind::level_up && grind_spot_ > 0) {         // the next place will do as well
        cleared_.insert(grind_spot_);
        grind_key_ = -1;
        stage_ = tries_ = wait_ = 0;
        walker_.reset();
        return;
    }
    const int times = ++failures_[errand.label];
    stage_ = tries_ = wait_ = 0;
    walker_.reset();
    if (errand.optional || (status_.mode == Mode::farming && !farm_locked_)) {
        given_up_.insert(errand.label);
        return;
    }
    // The story can't go round it: a new game, and a level gained first when that didn't help.
    if (times >= 3) { failures_[errand.label] = 0; grind_to_ = status_.character_level + 1; }
    restart(decision, "Starting over");
}

// Walks every room of the level; true when it has seen them all. On a sweep, which goes for all
// that's alive however far, a room whose monsters are up needs no visit.
bool Brain::explore(const Snapshot& snap, Decision& decision, bool sweep, int object) {
    auto& world = *snap.world;
    const auto& rooms = world.level->rooms;
    auto& seen = explored_[world.level->id];
    if (seen.rooms.size() != rooms.size()) { seen.rooms.assign(rooms.size(), false); seen.target = -1; }
    const auto middle = [&](std::size_t room) {
        return Spot{ float(rooms[room].x) + float(rooms[room].width) / 2.f, float(rooms[room].y) + float(rooms[room].height) / 2.f };
    };
    const auto spawned = world.fight.spawning.levels.find(world.level);
    // Left behind, a room's monsters are put away till somebody's back (Fight::put_away): nothing strikes them, and the
    // Den was given up with 19 of them alive.
    std::set<std::size_t> asleep;
    if (sweep)
        for (const auto& monster : world.fight.monsters)
            if (monster.alive() && monster.away) asleep.insert(monster.away->room);
    const auto room_up = [&](std::size_t room) {
        return sweep && !asleep.contains(room) && spawned != world.fight.spawning.levels.end() && room < spawned->second.rooms_up.size() && spawned->second.rooms_up[room];
    };
    float nearest = std::numeric_limits<float>::max();
    int next = -1;
    for (std::size_t room = 0; room < rooms.size(); ++room) {
        if (seen.rooms[room]) continue;
        const auto [room_x, room_y] = middle(room);
        const float off = std::hypot(room_x - snap.x, room_y - snap.y);
        const bool there = off <= 6.f;
        if (there || room_up(room)) { seen.rooms[room] = there; if (seen.target == int(room)) seen.target = -1; }
        else if (off < nearest) { nearest = off; next = int(room); }
    }
    if (seen.target < 0) {
        if (next < 0) return true;
        const int holds = object >= 0 ? room_with_object(*world.level, object, seen.rooms, snap.x, snap.y) : -1;
        seen.target = holds >= 0 ? holds : next;
        walker_.reset();
    }
    const auto [goal_x, goal_y] = middle(std::size_t(seen.target));
    if (stride(snap, decision, goal_x, goal_y, 4.f) != Walker::State::walking) {
        seen.rooms[std::size_t(seen.target)] = true;          // as near as it gets
        seen.target = -1;
        walker_.reset();
    }
    return false;
}

void Brain::talk(const Snapshot& snap, Decision& decision, const Errand& errand) {
    auto& world = *snap.world;
    if (!travel(snap, decision, errand.level)) return;
    const int npc = nearest_npc(world, [&](const auto& townsman) { return townsman.hc_idx == errand.npc && townsman.root != "objects"; });
    if (npc < 0) {                                             // not up yet: to where the map has them
        auto spot = placed_monster(*world.game_data, *world.level, errand.npc);
        if (errand.npc == d2d::rules::PrisonQuest::kAnya) spot = placed_object(*world.level, d2d::rules::PrisonQuest::kAnyaMarker);
        if (spot && off_reach(snap, spot->first, spot->second, 3.f) && !to(snap, decision, spot->first, spot->second, 2.f) && tries_ < kTries) return;
        // The way there again once in a while: Tyrael's door takes half a second to open once Duriel's dead, and a hero
        // stood where it had ended, before the door. One in nine left the game there, and had Duriel to kill again.
        constexpr int kWaitTicks = 250, kAgainTicks = 50;
        if (++wait_ > kWaitTicks) failed(errand, decision);
        else if (wait_ % kAgainTicks == 0) walker_.reset();
        return;
    }
    if (stage_ == 0) {
        const auto [spot_x, spot_y] = spot_of(world, npc);
        if (!to(snap, decision, spot_x, spot_y, 2.2f)) {
            if (tries_ >= kTries) failed(errand, decision);
            return;
        }
        decision.commands.emplace_back(cmd::Chat{ npc });
        stage_ = 1;
        return;
    }
    if (stage_ == 1) {
        for (const auto& line : world.quest_talk(errand.npc, false)) decision.commands.emplace_back(cmd::QuestMessage{ npc, line.string });
        stage_ = 2;
        return;
    }
    if (stage_ == 2) decision.commands.emplace_back(cmd::Chat{ -1 });
    if (++stage_ < 12) return;                                 // the quest's answer comes with the next ticks
    stage_ = 0;
    if (++tries_ >= 4) failed(errand, decision);
}

void Brain::kill(const Snapshot& snap, Decision& decision, const Errand& errand) {
    auto& world = *snap.world;
    if (!travel(snap, decision, errand.level)) return;
    // The Arcane Sanctuary's first, and Travincal's: heroes who fled the Summoner walked the palace's cellars again.
    if (light_waypoint(snap, decision)) return;
    phase_ = Phase::combat;
    if (const int target = quarry(world, errand.monster); target >= 0) {
        const auto& monster = world.fight.monsters[std::size_t(target)];
        // Up to a cage's door, which the fighter leaves alone till the prisoners are up.
        static_cast<void>(to(snap, decision, float(monster.unit.x), float(monster.unit.y), errand.monster == d2d::rules::RescueQuest::kDoor ? 3.f : 6.f));
        return;
    }
    auto spot = errand.object >= 0 ? placed_object(*world.level, errand.object) : std::nullopt;
    if (!spot) spot = placed_monster(*world.game_data, *world.level, errand.monster);
    const float radius = errand.monster == d2d::rules::EveQuest::kBaalThrone ? 7.f : 3.f;
    if (spot && off_reach(snap, spot->first, spot->second, radius + 1.f) && !to(snap, decision, spot->first, spot->second, radius)) {
        if (tries_ >= kTries) failed(errand, decision);
        return;
    }
    // There, and it isn't: it may be on its way (Diablo, Baal's waves), else look round. A Teleport ends short of the
    // path's end, which would count as way left to go.
    if (spot && wait_ == 0) walker_.reset();
    if (spot && ++wait_ < 1500) return;
    if (!explore(snap, decision)) return;
    explored_.erase(world.level->id);
    fighter_.forget();
    if (++tries_ >= 2) failed(errand, decision);
}

void Brain::operate(const Snapshot& snap, Decision& decision, const Errand& errand) {
    auto& world = *snap.world;
    if (!travel(snap, decision, errand.level)) return;
    Placed object;
    object.npc = nearest_npc(world, [&](const auto& npc) { return npc.root == "objects" && npc.object_id == errand.object; });
    object.spot = object.npc >= 0 ? std::optional<Spot>(spot_of(world, object.npc)) : placed_object(*world.level, errand.object);
    // Frozen Anya is made at the river's marker once its room is up.
    if (!object.spot && errand.object == d2d::rules::PrisonQuest::kFana) object.spot = placed_object(*world.level, d2d::rules::PrisonQuest::kRiverMarker);
    if (!object.spot && errand.operate > 0) object = operated_by(world, errand.operate);
    if (!object.spot) {
        if (explore(snap, decision)) failed(errand, decision);
        return;
    }
    const float reach = asked_reach(wait_, 2.f);
    if (off_reach(snap, object.spot->first, object.spot->second, reach < 2.f ? reach + 0.2f : 2.5f) && !to(snap, decision, object.spot->first, object.spot->second, reach)) {
        if (tries_ >= kTries) failed(errand, decision);
        return;
    }
    if (errand.kind == Errand::Kind::wait || object.npc < 0) {
        if (wait_ == 0) walker_.reset();                 // as in kill
        if (++wait_ > 1500) failed(errand, decision);
        return;
    }
    const auto& held = world.actor->held;
    if (errand.kind == Errand::Kind::orifice && world.operated.contains({ world.level, object.npc })) {
        const auto* staff = carried(world, errand.code);
        if (held && held->code == errand.code) {
            if (++wait_ % kAskTicks == 1) decision.commands.emplace_back(cmd::ObjectItem{ object.npc, held->id, true });
        } else if (held) static_cast<void>(tidy_bags(snap, decision));
        else if (staff) decision.commands.emplace_back(cmd::ToCursor{ staff->id });
        return;
    }
    if (world.actor->pmode < 0 && wait_++ % kAskTicks == 0) decision.commands.emplace_back(cmd::Interact{ object.npc });
    // The journal's page read to the end is what opens the portal.
    if (errand.operate == operate_fn::kJournal && wait_ % kAskTicks == kAskTicks / 2) decision.commands.emplace_back(cmd::QuestMessage{ object.npc, d2d::rules::ArcaneQuest::kJournal });
    if (wait_ > kTries * 3 * kAskTicks) failed(errand, decision);
}

void Brain::cube(const Snapshot& snap, Decision& decision, const Errand& errand) {
    auto& world = *snap.world;
    if (errand.level > 0 && !travel(snap, decision, errand.level)) return;
    const auto& lead = *world.actor;
    if (++wait_ > 500) { failed(errand, decision); return; }
    const auto parts = parts_of(errand.code);
    if (lead.held) {
        if (std::ranges::contains(parts, std::string_view(lead.held->code)))
            if (const auto [column, row] = room_in(world, panel::kCube, *lead.held); column >= 0) {
                decision.commands.emplace_back(cmd::ToGrid{ panel::kCube, column, row });
                return;
            }
        static_cast<void>(tidy_bags(snap, decision));
        return;
    }
    const auto& items = lead.character.items;
    const auto in_cube = [](const d2d::d2s::Item& item) { return item.location == place::kStored && item.panel == panel::kCube; };
    // Anything else left in there comes out first.
    for (const auto& item : items)
        if (in_cube(item) && !std::ranges::contains(parts, std::string_view(item.code))) {
            decision.commands.emplace_back(cmd::ToCursor{ item.id });
            return;
        }
    for (const auto part : parts) {
        if (std::ranges::any_of(items, [&](const auto& item) { return item.code == part && in_cube(item); })) continue;
        if (const auto* item = carried(world, part)) decision.commands.emplace_back(cmd::ToCursor{ item->id });
        else failed(errand, decision);
        return;
    }
    if (wait_ % 10 == 0) decision.commands.emplace_back(cmd::Transmute{});
}

// Khalim's Will on the Compelling Orb, Hephasto's hammer on the soulstone:
// the quest weapon in hand, then the object till the quest has moved on. Room in the bags for the hero's own first:
// with none it was laid down and left there, a spear in five of six games of an Amazon alone (2026-12-26). She went on
// to Diablo with an axe or a wand, which none of her skills work with.
void Brain::wield_and_strike(const Snapshot& snap, Decision& decision, const Errand& errand) {
    auto& world = *snap.world;
    const auto& lead = *world.actor;
    const auto* weapon = carried(world, errand.code);
    if (!weapon) {                                             // the hammer: Hephasto has it
        if (world.level->id == errand.level && std::ranges::any_of(world.loot.ground, [&](const auto& lying) { return lying.item.code == errand.code; })) pick(snap, decision, errand);
        else kill(snap, decision, errand);
        return;
    }
    if (!travel(snap, decision, errand.level)) return;
    auto at_object = errand;
    at_object.kind = Errand::Kind::operate;
    const auto spot = placed_object(*world.level, errand.object);
    const bool wielded = weapon->location == place::kEquipped && !lead.held;
    if (wielded || (spot && off_reach(snap, spot->first, spot->second, 3.f))) { operate(snap, decision, at_object); return; }
    const auto& items = lead.character.items;
    const auto own = std::ranges::find_if(items, [&](const auto& item) {
        return item.location == place::kEquipped && item.slot == d2d::d2s::body_location::kRightArm && item.code != errand.code; });
    if (!lead.held && own != items.end() && room_in(world, panel::kInventory, *own).first < 0 && make_way(world, *own, decision.commands)) {
        if (++wait_ > 400) failed(errand, decision);
        return;
    }
    if (lead.held && lead.held->code == errand.code) decision.commands.emplace_back(cmd::ToBody{ d2d::d2s::body_location::kRightArm });
    else if (lead.held) static_cast<void>(tidy_bags(snap, decision));
    else decision.commands.emplace_back(cmd::ToCursor{ weapon->id });
    if (++wait_ > 400) failed(errand, decision);
}

void Brain::pick(const Snapshot& snap, Decision& decision, const Errand& errand) {
    auto& world = *snap.world;
    if (!travel(snap, decision, errand.level)) return;
    const auto lying = std::ranges::find_if(world.loot.ground, [&](const auto& item) { return item.item.code == errand.code; });
    if (lying == world.loot.ground.end() || world.actor->held) return;
    if (off_reach(snap, lying->x, lying->y, 2.f) && !to(snap, decision, lying->x, lying->y, 1.f)) return;
    if (room_in(world, panel::kInventory, lying->item).first < 0) {          // no room: what is worth least makes way
        if (!make_way(world, lying->item, decision.commands)) failed(errand, decision);
        return;
    }
    if (wait_++ % kAskTicks == 0) decision.commands.emplace_back(cmd::Pickup{ lying->id, false });
    if (wait_ > kTries * kAskTicks) failed(errand, decision);
}

// What the last one dropped is worth more than the seconds: the Countess's runes stayed behind with every run, the
// new game begun as she fell. These ticks go by only while there's nothing to fight or pick up (field).
bool Brain::lingers(const Snapshot& snap) {
    constexpr int kLingerTicks = 125;
    if (snap.in_town || wait_ >= kLingerTicks) return false;
    ++wait_;
    phase_ = Phase::loot;
    return true;
}

void Brain::run(const Snapshot& snap, Decision& decision, const Errand& errand) {
    using Kind = Errand::Kind;
    auto& world = *snap.world;
    switch (errand.kind) {
    case Kind::talk: talk(snap, decision, errand); return;
    case Kind::reach: static_cast<void>(travel(snap, decision, errand.level)); return;
    case Kind::kill: kill(snap, decision, errand); return;
    case Kind::operate: case Kind::orifice: case Kind::wait: operate(snap, decision, errand); return;
    case Kind::pick: pick(snap, decision, errand); return;
    case Kind::cube: cube(snap, decision, errand); return;
    case Kind::orb: case Kind::forge: wield_and_strike(snap, decision, errand); return;
    case Kind::clear:
        // Its waypoint first: a party back from town crossed the Bloody Foothills again and again for the Highlands' cages.
        if (!travel(snap, decision, errand.level) || light_waypoint(snap, decision) || meet_freed(snap, decision)
            || !explore(snap, decision, true, straight_to_cages(snap, errand) ? d2d::rules::RescueQuest::kCage : -1)) return;
        if (status_.mode == Mode::farming && !farm_locked_) { cleared_.insert(errand.level); return; }
        explored_.erase(errand.level);                          // some are left: once more
        fighter_.forget();
        // Empty, and the quest still open: only a death closes it, so not in this game.
        if (++tries_ >= 3 || (errand.quest == d2d::rules::DenQuest::kQuest && std::ranges::none_of(world.fight.monsters, &d2d::game::Monster::alive))) failed(errand, decision);
        return;
    case Kind::use:
        if (const auto* item = carried(world, errand.code); item && !world.actor->held && wait_++ % kAskTicks == 0) decision.commands.emplace_back(cmd::UseItem{ item->id });
        if (wait_ > kTries * kAskTicks) failed(errand, decision);
        return;
    case Kind::caravan: {
        if (!travel(snap, decision, errand.level)) return;
        const int npc = nearest_npc(world, [&](const auto& townsman) { return townsman.hc_idx == errand.npc; });
        if (npc < 0) {
            const auto spot = placed_monster(*world.game_data, *world.level, errand.npc);
            if (spot && off_reach(snap, spot->first, spot->second, 3.f) && !to(snap, decision, spot->first, spot->second, 2.f) && tries_ < kTries) return;
            if (++wait_ > 250) failed(errand, decision);
            return;
        }
        const auto [spot_x, spot_y] = spot_of(world, npc);
        if (to(snap, decision, spot_x, spot_y, 2.5f) && wait_++ % kAskTicks == 0) decision.commands.emplace_back(cmd::Caravan{ npc });
        if (wait_ > kTries * kAskTicks) failed(errand, decision);
        return;
    }
    case Kind::level_up: {
        const int level = grind_spot(snap);
        if (level == 0) restart(decision, "A new game to level in");
        else if (travel(snap, decision, level) && explore(snap, decision)) cleared_.insert(level);
        return;
    }
    case Kind::next_difficulty:
        if (world.level->id == d2d::rules::level_ids::kWorldstoneChamber && lingers(snap)) return;       // Baal's
        if (runner_away(world)) { plays_on_ = true; return; }
        decision.action = ClientAction::next_difficulty;
        status_.objective = "On to the next difficulty";
        phase_ = Phase::restart;
        return;
    case Kind::previous_difficulty:
        if (runner_away(world)) { plays_on_ = true; return; }
        decision.action = ClientAction::previous_difficulty;
        farm_difficulty_ = snap.difficulty;
        status_.objective = "Gearing up a difficulty down";
        phase_ = Phase::restart;
        return;
    case Kind::none: case Kind::finished:
        if (lingers(snap)) return;
        if (runner_away(world)) { plays_on_ = true; return; }
        // A target it couldn't get to is no run.
        if (status_.mode == Mode::farming && !given_up_.empty()) { restart(decision, "No way there: a new game"); return; }
        if (status_.mode == Mode::farming) ++status_.runs;
        setbacks_ = 0;
        restart(decision, "Run done: a new game");
        return;
    }
}

}  // namespace d2d::autopilot
