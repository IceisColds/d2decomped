// SPDX-License-Identifier: GPL-3.0-or-later
#include "crafting.hpp"

#include "autopilot.hpp"
#include "gear.hpp"
#include "loot_filter.hpp"
#include "runewords.hpp"
#include "sharing.hpp"

#include <cube.hpp>
#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <hire.hpp>
#include <level.hpp>
#include <wear.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace d2d::autopilot {

namespace {

using d2d::d2s::Item;
using d2d::game::World;
using d2d::rules::CubeInput;
using d2d::rules::CubeRecipe;
using Hero = d2d::game::World::Player;
namespace cmd = d2d::game::cmd;
namespace place = d2d::d2s::item_location;
namespace panel = d2d::d2s::item_panel;

constexpr std::int64_t kGoldToSpare = 5000;      // a hero, on average: below it loot is for potions
constexpr int kTrials = 12;                      // of a recipe, to see whom what it makes would help
constexpr int kUnmade = -1;                      // the id of what the Cube made, till the next tick gives it one

// An item of the party's: whose, and its id.
struct Part { Hero* hero = nullptr; int id = -1; };

const Item* item_of(const Part& part) {
    const auto found = std::ranges::find(part.hero->character.items, part.id, &Item::id);
    return found == part.hero->character.items.end() ? nullptr : &*found;
}

bool is_type(const World& world, const Item& item, std::string_view type) {
    const auto* info = d2d::rules::info_of(world.game_data->rules, item);
    return info && d2d::rules::type_is(world.game_data->rules, info->type, type);
}

bool in_cube(const Item& item) { return item.location == place::kStored && item.panel == panel::kCube; }

// Whoever's things the party shares, standing in this town.
bool shares(const World& world, const Hero& hero) { return (hero.autopiloted || hero.offline_follower) && world.here(hero) && !hero.ghost && !hero.body; }

int difficulty_of(const World& world) { return world.lead().character.header.active_difficulty(); }

// The row the Cube would take these for, nullptr none.
const CubeRecipe* recipe_for(const World& world, const std::vector<const Item*>& cube, d2d::rules::CubeMatch& match) {
    const auto& lead = world.lead().character;
    const int row = d2d::rules::cube_recipe(world.game_data->rules, world.game_data->cube_recipes, cube, difficulty_of(world), lead.expansion, lead.header.cls, match);
    return row < 0 ? nullptr : &world.game_data->cube_recipes[std::size_t(row)];
}

// What three runes of a kind make, and the chipped gem that goes with them from Thul up (empty none).
struct Climb { std::string rune, gem; };

Climb next_rune(const World& world, const std::string& code) {
    Item rune;
    rune.code = code;
    rune.quality = 2;
    rune.identified = true;
    d2d::rules::CubeMatch match;
    Item gem;
    gem.quality = 2;
    gem.identified = true;
    for (const char* chipped : { "", "gcy", "gcv", "gcb", "gcg", "gcr", "gcw", "skc" }) {
        gem.code = chipped;
        std::vector<const Item*> cube(3, &rune);
        if (!gem.code.empty()) cube.push_back(&gem);
        const auto* recipe = recipe_for(world, cube, match);
        if (recipe && recipe->outputs[0].kind == d2d::rules::cube_out::kCode) return { recipe->outputs[0].code, gem.code };
    }
    return {};
}

// Loot nobody wears nor keeps, runes the runewords want among it.
bool expendable(World& world, Hero& hero, const Item& item) {
    if (world.by_hand.has(item) || magic_find_ring(item)) return false;
    if (item.location != place::kStored || (item.panel != panel::kInventory && item.panel != panel::kStash)) return false;
    if (!item.identified || item.runeword || !item.socketed_items.empty()) return false;
    if (is_type(world, item, "rune")) return rune_spare(world, item.code) > 0;
    if (is_type(world, item, "gem")) return true;
    if (is_type(world, item, "jewl")) return item.quality == 4 || item.quality == 6;
    if (item.quality != 4) return false;
    world.act_as(hero);
    const auto fate = fate_of(world, item);
    world.act_as(world.lead());
    return fate == ItemFate::sell || fate == ItemFate::stash;
}

// Whether the input takes the item, its count aside.
bool takes(const World& world, const CubeInput& input, const Item& item) {
    namespace cube_in = d2d::rules::cube_in;
    if ((input.flags & cube_in::kItem) && !(input.flags & cube_in::kUpgrade) && !input.code.empty() && input.code != item.code) return false;
    CubeRecipe alone;
    alone.inputs[0] = input;
    alone.inputs[0].qty = 0;
    return d2d::rules::cube_match(world.game_data->rules, alone, { &item }, difficulty_of(world), world.lead().character.expansion).has_value();
}

// The parts for a row out of what the party has to spare, none if one's missing. The first input last: it's the piece
// the item is made on, and looking at gear takes longest. Of those the highest level: what's made takes after it.
std::vector<Part> gather(World& world, const CubeRecipe& recipe) {
    std::vector<Part> parts;
    for (std::size_t slot = recipe.inputs.size(); slot-- > 0;) {
        const auto& input = recipe.inputs[slot];
        if (input.flags == 0) continue;
        for (int need = std::max(input.qty, 1); need > 0; --need) {
            Part best;
            int best_level = -1;
            for (const auto& hero : world.players) {
                if (!shares(world, *hero)) continue;
                for (const auto& item : hero->character.items) {
                    if (item.ilvl <= best_level || std::ranges::contains(parts, item.id, &Part::id)) continue;
                    if (!takes(world, input, item) || !expendable(world, *hero, item)) continue;
                    best = { hero.get(), item.id };
                    best_level = item.ilvl;
                }
            }
            if (!best.hero) return {};
            parts.push_back(best);
        }
    }
    return parts;
}

// The parts into the leader's empty Cube, the Transmute, and what it made into the bags. `code`: that, or as large.
std::vector<d2d::game::Command> transmute(World& world, const std::vector<Part>& parts, const std::string& code) {
    const auto& tables = world.game_data->rules;
    const auto& layout = world.game_data->cube_layout;
    auto& lead = world.lead();
    Item made;
    made.code = code;
    // The parts leave their own room to it: a leader with full bags never made a rune.
    const auto& character = lead.character;
    const auto& bags = world.game_data->inv_layout[std::size_t(character.header.cls % 7)];
    std::vector<const Item*> staying;
    for (const auto& item : character.items)
        if (item.location == place::kStored && item.panel == panel::kInventory && !std::ranges::contains(parts, item.id, &Part::id)) staying.push_back(&item);
    const auto [width_made, height_made] = d2d::rules::item_size(tables, made.code);
    const auto [column, row] = d2d::rules::free_spot(tables, staying, bags.cols, bags.rows, width_made, height_made, true);
    if (column < 0) return {};
    std::vector<Item> laid;
    laid.reserve(parts.size());
    std::vector<const Item*> placed;
    for (const auto& part : parts) {
        const auto* item = item_of(part);
        if (!item) return {};
        const auto [width, height] = d2d::rules::item_size(tables, item->code);
        const auto spot = d2d::rules::free_spot(tables, placed, layout.cols, layout.rows, width, height, true);
        if (spot.first < 0) return {};
        auto& copy = laid.emplace_back(*item);
        copy.panel = panel::kCube;
        copy.column = spot.first;
        copy.row = spot.second;
        placed.push_back(&copy);
    }
    for (const auto& part : parts) std::erase_if(part.hero->character.items, [&](const Item& item) { return item.id == part.id; });
    for (auto& item : laid) lead.character.items.push_back(std::move(item));
    return { cmd::Transmute{}, cmd::ToCursor{ kUnmade }, cmd::ToGrid{ panel::kInventory, column, row } };
}

// Three spare runes into the next up, on the way to one the party's runewords are short of, the lowest first: Eth, then
// Tal, Insight's Sol in Nightmare. Only if there are enough of them, and the gems, to get there.
std::vector<d2d::game::Command> climb(World& world) {
    if (!loot_filter().auto_cube) return {};
    std::vector<Part> runes;
    for (const auto& hero : world.players)
        if (shares(world, *hero))
            for (const auto& item : hero->character.items)
                if (item.location == place::kStored && item.panel != panel::kCube && is_type(world, item, "rune")) runes.push_back({ hero.get(), item.id });
    const auto with_code = [&](const std::string& code) {
        std::vector<Part> found;
        std::ranges::copy_if(runes, std::back_inserter(found), [&](const Part& part) { return item_of(part)->code == code; });
        return found;
    };
    if (std::ranges::none_of(runes, [&](const Part& part) { return with_code(item_of(part)->code).size() >= 3; })) return {};
    const auto gem_held = [&](const std::string& code) {
        for (const auto& hero : world.players)
            if (shares(world, *hero))
                for (const auto& item : hero->character.items)
                    if (item.code == code && item.location == place::kStored && (item.panel == panel::kInventory || item.panel == panel::kStash)) return Part{ hero.get(), item.id };
        return Part{};
    };
    struct Step { std::string rune; int spare; Part gem; bool open; };           // how many are over (under 0: short), the next one's gem, and whether it's there
    std::vector<Step> spares;
    for (std::string code = "r01"; !code.empty() && spares.size() < 33;) {
        auto higher = next_rune(world, code);
        const auto gem = higher.gem.empty() ? Part{} : gem_held(higher.gem);
        const bool open = higher.gem.empty() || gem.hero != nullptr;
        const int spare = rune_spare(world, code);
        spares.push_back({ std::move(code), spare, gem, open });
        code = std::move(higher.rune);
    }
    int carried = 0;
    for (std::size_t target = 0; target < spares.size(); ++target) {
        if (spares[target].spare < 0 && carried > 0)
            for (std::size_t from = target; from-- > 0;) {
                if (!spares[from].open) break;
                if (spares[from].spare < 3) continue;
                auto parts = with_code(spares[from].rune);
                if (parts.size() < 3) continue;
                parts.resize(3);
                if (spares[from].gem.hero) parts.push_back(spares[from].gem);
                return transmute(world, parts, spares[from].rune);
            }
        carried = spares[target].open ? std::max(spares[target].spare + carried, 0) / 3 : 0;
    }
    return {};
}

// The row for a polearm out of a kris, a diamond, a staff and a belt, nullptr none.
const CubeRecipe* polearm_row(const World& world) {
    const auto& recipes = world.game_data->cube_recipes;
    const auto found = std::ranges::find_if(recipes, [](const CubeRecipe& recipe) {
        const auto& output = recipe.outputs[0];
        return recipe.enabled && output.kind == d2d::rules::cube_out::kType && output.code == "pole" && output.quality == 4 && !output.prefixes.empty(); });
    return found == recipes.end() ? nullptr : &*found;
}

// Whether the hero has a desert guard with a plain weapon or none. A person's gift, magic or better, stays.
bool lacks_polearm(const World& world, const Hero& hero) {
    const auto& header = hero.character.header;
    if ((!hero.autopiloted && !hero.offline_follower) || !hero.character.expansion || hero.companion.hired || header.merc_seed == 0) return false;
    const int level = d2d::rules::merc_stats(world.game_data->rules, header.expansion(), header.merc_type, header.merc_exp).level;
    if (!guard_with(world, int(header.merc_type), level, {})) return false;
    return std::ranges::none_of(hero.character.merc_items, [](const Item& worn) {
        return worn.slot == d2d::d2s::body_location::kRightArm && (worn.runeword || worn.quality >= 4); });
}

bool plain_part(const World& world, const CubeInput& input, const Item& item) {
    return item.quality <= 3 && !item.socketed && !item.runeword && !world.by_hand.has(item) && takes(world, input, item);
}

// The party's first item for one of the row's inputs.
Part part_held(const World& world, const CubeInput& input) {
    for (const auto& hero : world.players) {
        if (!hero->autopiloted && !hero->offline_follower) continue;
        for (const auto& item : hero->character.items)
            if (item.location == place::kStored && (item.panel == panel::kInventory || item.panel == panel::kStash) && plain_part(world, input, item)) return { hero.get(), item.id };
    }
    return {};
}

// The polearm for the first mercenary without one, if most of what the row makes is of use to it.
std::vector<d2d::game::Command> make_polearm(World& world) {
    const auto* recipe = polearm_row(world);
    if (!recipe) return {};
    const auto owner = std::ranges::find_if(world.players, [&](const auto& hero) { return shares(world, *hero) && hero->merc && hero->merc->hit_points > 0 && lacks_polearm(world, *hero); });
    if (owner == world.players.end()) return {};
    std::vector<Part> parts;
    std::vector<const Item*> cube;
    for (const auto& input : recipe->inputs) {
        if (input.flags == 0) continue;
        const auto part = part_held(world, input);
        if (!part.hero || !shares(world, *part.hero)) return {};
        world.act_as(*part.hero);
        const bool to_wear = improves(world, *item_of(part));          // a bigger belt, say
        world.act_as(world.lead());
        if (to_wear) return {};
        parts.push_back(part);
        cube.push_back(item_of(part));
    }
    d2d::rules::CubeMatch match;
    if (recipe_for(world, cube, match) != recipe) return {};
    const auto& lead = world.lead().character;
    int usable = 0;
    for (int trial = 1; trial <= kTrials; ++trial) {
        d2d::rules::Rng dice{ std::uint32_t(trial) * 0x9E3779B1u };
        const auto made = d2d::rules::cube_make(world.game_data->rules, *recipe, match, cube, int(lead.stats.get(d2d::d2s::kLevel)), lead.expansion, difficulty_of(world), dice, nullptr);
        if (!made.items.empty() && mercenary_takes(world, **owner, made.items.front())) ++usable;
    }
    return usable * 2 < kTrials ? std::vector<d2d::game::Command>{} : transmute(world, parts, "hal");      // as large as they come
}

// The polearm in the leader's bags into the hands it was made for; a follower's guard gets it through the follower.
std::vector<d2d::game::Command> hand_polearm(World& world) {
    auto& lead = world.lead();
    const auto found = std::ranges::find_if(lead.character.items, [&](const Item& item) { return item.id != kUnmade && item.location == place::kStored && item.panel == panel::kInventory && cube_polearm(world, item); });
    if (found == lead.character.items.end()) return {};
    for (const auto& hero : world.players) {
        if (!shares(world, *hero) || !hero->merc || hero->merc->hit_points <= 0 || !lacks_polearm(world, *hero) || !mercenary_takes(world, *hero, *found)) continue;
        if (hero.get() == &lead) return { cmd::ToCursor{ found->id }, cmd::MercItem{ 0 } };
        world.act_as(*hero);
        const auto [column, row] = room_in(world, panel::kInventory, *found);
        world.act_as(lead);
        if (column < 0) continue;
        auto& gift = hero->character.items.emplace_back(std::move(*found));      // into the guard's hand by its own chores (arm_mercenary)
        gift.column = column;
        gift.row = row;
        lead.character.items.erase(found);
        return {};
    }
    return {};
}

// Rows that make a whole new piece of gear out of loot: the crafted ones, and three rings or amulets into the other.
bool makes_gear(const CubeRecipe& recipe) {
    namespace cube_out = d2d::rules::cube_out;
    const auto& output = recipe.outputs[0];
    if (!recipe.enabled || (output.flags & cube_out::kMod)) return false;
    return output.quality == 8 || (output.kind == cube_out::kCode && output.quality == 4 && (output.code == "amu" || output.code == "rin"));
}

// What the parts would make, tried with dice of its own: how much better the hero it helps most would be on average,
// 0 where most of what comes out helps nobody.
float worth(World& world, const CubeRecipe& recipe, const d2d::rules::CubeMatch& match, const std::vector<const Item*>& cube, std::string& code) {
    const auto& lead = world.lead().character;
    std::vector<float> gains(world.players.size());
    int helped = 0;
    for (int trial = 1; trial <= kTrials; ++trial) {
        d2d::rules::Rng dice{ std::uint32_t(trial) * 0x9E3779B1u };
        const auto made = d2d::rules::cube_make(world.game_data->rules, recipe, match, cube, int(lead.stats.get(d2d::d2s::kLevel)), lead.expansion, difficulty_of(world), dice, nullptr);
        if (made.items.empty()) return 0.f;
        code = made.items.front().code;
        bool helps = false;
        for (std::size_t index = 0; index < gains.size(); ++index) {
            auto& hero = *world.players[index];
            if (!shares(world, hero)) continue;
            world.act_as(hero);
            const float gain = wear_gain(world, made.items.front());
            gains[index] += gain;
            helps = helps || gain > 0.f;
        }
        helped += helps ? 1 : 0;
    }
    world.act_as(world.lead());
    return helped * 2 < kTrials ? 0.f : std::ranges::max(gains) / float(kTrials);
}

std::vector<d2d::game::Command> craft(World& world) {
    if (gold_each(world) < kGoldToSpare || party_short_of_potions(world)) return {};
    std::vector<Part> best;
    std::string best_code;
    float best_worth = 0.f;
    for (const auto& recipe : world.game_data->cube_recipes) {
        if (!makes_gear(recipe)) continue;
        auto parts = gather(world, recipe);
        if (parts.empty()) continue;
        std::vector<const Item*> cube;
        for (const auto& part : parts) cube.push_back(item_of(part));
        d2d::rules::CubeMatch match;
        if (recipe_for(world, cube, match) != &recipe) continue;       // an earlier row takes them, or it's not for this difficulty
        std::string code;
        if (const float value = worth(world, recipe, match, cube, code); value > best_worth) {
            best_worth = value;
            best = std::move(parts);
            best_code = std::move(code);
        }
    }
    return best.empty() ? std::vector<d2d::game::Command>{} : transmute(world, best, best_code);
}

// What came out goes to whom it improves most.
void hand_down(World& world) {
    auto& lead = world.lead();
    for (std::size_t index = 0; index < lead.character.items.size(); ++index) {
        const auto& item = lead.character.items[index];
        if (item.location != place::kStored || item.panel != panel::kInventory || !item.identified) continue;
        if (item.quality != 8 && !((item.quality == 4 || item.quality == 6) && (is_type(world, item, "ring") || is_type(world, item, "amul")))) continue;
        float best_gain = wear_gain(world, item);
        Hero* best = nullptr;
        for (const auto& hero : world.players) {
            if (hero.get() == &lead || !shares(world, *hero)) continue;
            world.act_as(*hero);
            if (const float gain = wear_gain(world, item); gain > best_gain) { best_gain = gain; best = hero.get(); }
        }
        std::pair<int, int> spot{ -1, -1 };
        if (best) {
            world.act_as(*best);
            spot = room_in(world, panel::kInventory, item);
        }
        world.act_as(lead);
        if (spot.first < 0) continue;
        auto& gift = best->character.items.emplace_back(std::move(lead.character.items[index]));
        gift.column = spot.first;
        gift.row = spot.second;
        lead.character.items.erase(lead.character.items.begin() + std::ptrdiff_t(index));
        --index;
    }
}

}  // namespace

bool polearm_part(const World& world, const Item& item) {
    // Alone the Cube makes runes only (use_cube): a staff, a belt, a kris and a gem took up a third of the bags all game long.
    if (world.players.size() < 2 || item.quality > 3 || item.runeword || item.socketed) return false;
    const auto* recipe = polearm_row(world);
    if (!recipe || !std::ranges::contains(world.lead().character.items, "box", &Item::code)) return false;
    const auto input = std::ranges::find_if(recipe->inputs, [&](const CubeInput& wanted) { return wanted.flags != 0 && plain_part(world, wanted, item); });
    if (input == recipe->inputs.end()) return false;
    if (std::ranges::none_of(world.players, [&](const auto& hero) { return lacks_polearm(world, *hero); })) return false;
    const auto held = part_held(world, *input);
    return !held.hero || held.id == item.id;
}

bool sol_gem(const World& world, const Item& item) {
    // Amn's topaz and Sol's amethyst (cubemain.txt), one of each.
    if ((item.code != "gcy" && item.code != "gcv") || !sol_sought(world) || !std::ranges::contains(world.lead().character.items, "box", &Item::code)) return false;
    for (const auto& hero : world.players) {
        if (!hero->autopiloted && !hero->offline_follower) continue;
        const auto held = std::ranges::find_if(hero->character.items, [&](const Item& other) { return other.code == item.code && other.location == place::kStored; });
        if (held != hero->character.items.end()) return held->id == item.id;
    }
    return true;
}

bool cube_polearm(const World& world, const Item& item) {
    const auto* recipe = item.quality == 4 && item.prefix > 0 && is_type(world, item, "pole") ? polearm_row(world) : nullptr;
    return recipe && recipe->outputs[0].prefixes.front() == item.prefix;
}

std::vector<d2d::game::Command> use_cube(World& world) {
    auto& lead = world.lead();
    if (world.actor != &lead || !lead.autopiloted || lead.held || !d2d::game::in_town(world.level)) return {};
    const bool party = world.players.size() > 1;
    const auto& items = lead.character.items;
    if (!std::ranges::contains(items, "box", &Item::code)) return {};
    if (party) {
        if (auto orders = hand_polearm(world); !orders.empty()) return orders;
        hand_down(world);
    }
    // Whatever lies in it, a quest's part or a person's things, isn't the party's to use up.
    if (std::ranges::any_of(items, in_cube)) return {};
    if (!party) return climb(world);
    for (auto* make : { &climb, &make_polearm, &craft })
        if (auto orders = make(world); !orders.empty()) return orders;
    return {};
}

}  // namespace d2d::autopilot
