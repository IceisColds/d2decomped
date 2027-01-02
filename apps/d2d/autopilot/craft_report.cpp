// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/craft_report.hpp"

#include <autopilot.hpp>
#include <cube.hpp>
#include <gamedata.hpp>
#include <gear.hpp>
#include <inventory.hpp>
#include <item_gen.hpp>
#include <item_text.hpp>
#include <wear.hpp>
#include <world.hpp>

#include <algorithm>
#include <cstddef>
#include <format>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <utility>

namespace d2d::client::autopilot_ui {
namespace {

using d2s::Item;
namespace grid = d2s::item_panel;
namespace input = rules::cube_in;
namespace output = rules::cube_out;

struct Stock {
    const Item* item;
    std::string source;
};

std::string base_name(const game::GameData& data, const std::string& code) {
    const auto info = data.rules.item_info.find(code);
    const auto& key = info != data.rules.item_info.end() && !info->second.namestr.empty() ? info->second.namestr : code;
    if (const auto found = game::lookup_string(data, key)) return game::after_gender_tag(game::u16_to_utf8(*found));
    return key;
}

std::string ingredient_name(const game::GameData& data, const rules::CubeInput& part) {
    std::string name = part.flags & input::kType ? "Type " + part.code : base_name(data, part.code);
    if (part.code == "jewl" || part.code == "jew") name = "Jewel";
    if (part.quality == 4) name = "Magic " + name;
    if (part.flags & input::kUpgrade) name += " or higher tier";
    return name;
}

// A runeword's base type in plain words; its code for one a mod adds.
std::string type_name(const std::string& code) {
    constexpr std::pair<std::string_view, std::string_view> kNames[] = {
        { "axe", "axe" }, { "club", "club" }, { "h2h", "claw" }, { "hamm", "hammer" }, { "helm", "helm" }, { "mace", "mace" },
        { "mele", "melee weapon" }, { "miss", "bow or crossbow" }, { "pala", "Paladin shield" }, { "pole", "polearm" }, { "scep", "scepter" },
        { "shld", "shield" }, { "staf", "staff" }, { "swor", "sword" }, { "tors", "body armor" }, { "wand", "wand" }, { "weap", "any weapon" },
    };
    const auto* const named = std::ranges::find(kNames, code, &std::pair<std::string_view, std::string_view>::first);
    return named == std::end(kNames) ? code : std::string(named->second);
}

// Cubemain describes a craft as "magic boots + jewel + ... -> caster boots": what comes out.
std::string craft_name(const std::string& description) {
    constexpr std::string_view kArrow = "-> ";
    const auto arrow = description.rfind(kArrow);
    auto name = arrow == std::string::npos ? description : description.substr(arrow + kArrow.size());
    if (name.empty()) return "Crafted gear";
    if (name.front() >= 'a' && name.front() <= 'z') name.front() = char(name.front() - 'a' + 'A');
    return name;
}

std::string recipe_name(const game::GameData& data, const rules::CubeRecipe& recipe) {
    const auto& result = recipe.outputs.front();
    if (result.flags & output::kMod) return {};
    if (result.quality == 8) return craft_name(recipe.description);
    if (result.kind != output::kCode) return {};
    if (result.quality == 4 && (result.code == "amu" || result.code == "rin")) return "Magic " + base_name(data, result.code);
    if (rules::item_of_type(data.rules, result.code, "rune") || rules::item_of_type(data.rules, result.code, "gem"))
        return "Upgrade to " + base_name(data, result.code);
    return {};
}

// Check a hypothetical swap on copies. A replaced piece must not lend the
// strength needed for the new one, nor may the change disable other gear.
float upgrade_gain(const game::World& world, const game::World::Player& hero, const Item& made) {
    namespace body = d2s::body_location;
    const auto& data = *world.game_data;
    const auto& owner = hero.character;
    const int cls = owner.header.cls;
    const auto info = data.rules.item_info.find(made.code);
    if (info == data.rules.item_info.end() || cls < 0 || cls >= 7) return 0;
    const auto type = data.rules.types.find(info->second.type);
    if (type == data.rules.types.end()) return 0;
    const auto level = [&](const Item& item) { return game::required_level(data, item, cls); };
    const int needed = level(made);
    if (needed > owner.stats.get(d2s::kLevel)) return 0;
    float best = 0;
    for (const int slot : type->second.body) {
        if (slot < body::kFirst || slot > body::kLast) continue;
        const Item* old = nullptr;
        std::vector<Item> trial;
        for (const auto& item : owner.items) {
            if (item.location == d2s::item_location::kEquipped && item.slot == slot) old = &item;
            else if (game::gear_active(item)) trial.push_back(item);
        }
        if (old && (world.by_hand.has(*old) || !game::gear_active(*old))) continue;
        game::refresh_set_lists(data, trial);
        const auto wearer = [&] { return game::wearer(data, cls, trial, owner.stats); };
        const auto who = wearer();
        if (!rules::can_wear(data.rules, made, slot, who, needed)) continue;
        if (slot == body::kRightArm || slot == body::kLeftArm) {
            const int opposite = slot == body::kRightArm ? body::kLeftArm : body::kRightArm;
            const auto other = std::ranges::find(trial, opposite, &Item::slot);
            if (other != trial.end() && !rules::hands_ok(data.rules, made, *other, who)) continue;
        }
        trial.push_back(made);
        trial.back().location = d2s::item_location::kEquipped;
        trial.back().slot = slot;
        trial.back().panel = 0;
        game::refresh_set_lists(data, trial);
        rules::settle_requirements(data.rules, trial, wearer, level);
        if (!std::ranges::all_of(trial, game::gear_active)) continue;
        const float before = old ? autopilot::gear_score(world, hero, *old) : 0.f;
        best = std::max(best, autopilot::gear_score(world, hero, made) - before);
    }
    return best;
}

void runewords(const game::World& world, const std::vector<Stock>& stock, CraftReport& report) {
    const auto& data = *world.game_data;
    if (!world.lead().character.expansion) return;
    std::map<std::string, std::vector<const Stock*>> runes;
    std::vector<const Stock*> bases;
    for (const auto& part : stock) {
        const auto& item = *part.item;
        if (rules::item_of_type(data.rules, item.code, "rune")) runes[item.code].push_back(&part);
        else if (item.socketed && (item.quality == 2 || item.quality == 3) && rules::item_usable(item) &&
                 (item.max_durability <= 0 || item.durability > 0)) bases.push_back(&part);
    }
    for (const auto& word : data.rules.runewords) {
        if (!word.complete || (word.ladder && !data.rules.ladder_runewords) || word.runes.empty() ||
            word.runes.size() > 6 || word.itypes.empty()) continue;
        CraftOption option;
        const auto name = game::lookup_string(data, word.name);
        option.name = name ? game::u16_to_utf8(*name) : word.name;
        option.types = std::format("{} sockets", word.runes.size());
        for (const auto& code : word.itypes) option.types += ", " + type_name(code);
        for (const auto& code : word.etypes) option.types += ", no " + type_name(code);
        std::map<std::string, std::size_t> used;
        for (const auto& code : word.runes) {
            const auto& copies = runes[code];
            const auto index = used[code]++;
            const bool have = index < copies.size();
            if (!have) ++option.missing;
            option.parts.push_back({ base_name(data, code), have ? copies[index]->source : "", int(have), 1 });
        }
        for (const auto* base : bases) {
            if (base->item->sockets != int(word.runes.size())) continue;
            Item made = *base->item;
            for (const auto& code : word.runes) {
                Item rune;
                rune.code = code;
                rune.identified = true;
                rune.location = d2s::item_location::kSocketed;
                if (!rules::takes_socket(data.rules, rune, made)) break;
                made.socketed_items.push_back(std::move(rune));
            }
            if (rules::runeword_row(data.rules, made, data.rules.ladder_runewords) != &word || !rules::make_runeword(data.rules, made, data.rules.ladder_runewords)) continue;
            RuneBase choice;
            choice.label = (made.ethereal ? "Ethereal " : "") + base_name(data, made.code) + " / " + base->source;
            for (const auto& hero : world.players) {
                const float gain = upgrade_gain(world, *hero, made);
                if (gain <= 1.f) continue;
                choice.gain = std::max(choice.gain, gain);
                if (!choice.heroes.empty()) choice.heroes += ", ";
                choice.heroes += std::format("{} +{:.1f}", hero->character.name, gain);
            }
            option.bases.push_back(std::move(choice));
        }
        std::ranges::stable_sort(option.bases, std::greater{}, &RuneBase::gain);
        option.verified = !option.missing && !option.bases.empty();
        if (option.verified) ++report.ready;
        report.options.push_back(std::move(option));
    }
    std::ranges::stable_sort(report.options, {}, [](const CraftOption& option) {
        return option.missing + int(option.bases.empty());
    });
}

}  // namespace

CraftReport scan_crafts(const game::World& world, bool words) {
    CraftReport report;
    report.words = words;
    if (!world.game_data || world.players.empty()) return report;
    const auto& data = *world.game_data;
    const auto& leader = world.lead().character;
    const int difficulty = leader.header.active_difficulty();
    std::vector<Stock> stock;
    const auto add = [&](const Item& item, const std::string& source, bool pile = false) {
        if (!item.identified || item.runeword || !item.socketed_items.empty() || world.by_hand.has(item) ||
            autopilot::magic_find_ring(item)) return;
        if (item.quality > 4 && !(item.quality == 6 && rules::item_of_type(data.rules, item.code, "jewl"))) return;
        stock.push_back({ &item, pile ? source : std::format("{} [{},{}]", source, item.column + 1, item.row + 1) });
    };
    for (const auto& player : world.players) {
        const auto& hero = player->character;
        for (const auto& item : hero.items) {
            if (item.location != d2s::item_location::kStored) continue;
            if (item.panel != grid::kInventory && item.panel != grid::kStash && item.panel != grid::kCube) continue;
            if (item.code == "box") {
                if (player.get() == &world.lead()) report.cube = true;
                continue;
            }
            add(item, hero.name + (item.panel == grid::kInventory ? " / Bags" : item.panel == grid::kStash ? " / Stash" : " / Cube"));
        }
    }
    if (const auto& stash = world.shared_stash; stash && world.shares_stash(world.lead())) {
        report.shared = true;
        for (std::size_t index = 0; index < stash->tabs.size(); ++index)
            for (const auto& item : stash->tabs[index].items) add(item, std::format("Shared tab {}", index + 1));
        for (const auto& [code, pile] : stash->materials)
            for (const auto& item : pile) add(item, "Materials", true);
    }

    if (words) {
        runewords(world, stock, report);
        return report;
    }
    for (std::size_t row = 0; row < data.cube_recipes.size(); ++row) {
        const auto& recipe = data.cube_recipes[row];
        if (!rules::cube_row_open(recipe, difficulty, leader.expansion, leader.header.cls, recipe.numinputs, true) ||
            (recipe.op >= 1 && recipe.op <= 14) || recipe.numinputs < 1 || recipe.numinputs > 12) continue;
        CraftOption option;
        option.name = recipe_name(data, recipe);
        if (option.name.empty()) continue;
        std::vector<const Item*> sample;
        std::vector<bool> used(stock.size());
        int required = 0;
        for (const auto& part : recipe.inputs) {
            if (!(part.flags & (input::kItem | input::kType))) continue;
            const int need = std::max(1, part.qty);
            if (need > 12) { required = -1; break; }
            required += need;
            Ingredient line{ ingredient_name(data, part), {}, 0, need };
            rules::CubeRecipe single;
            single.inputs.front() = part;
            single.inputs.front().qty = 1;
            for (std::size_t index = 0; index < stock.size(); ++index) {
                if (used[index]) continue;
                const auto& [item, source] = stock[index];
                if ((part.flags & input::kItem) && !(part.flags & input::kUpgrade) && !part.code.empty() && part.code != item->code) continue;
                if (!rules::cube_match(data.rules, single, { item }, difficulty, leader.expansion)) continue;
                if (!line.have) line.source = source;
                ++line.have;
                if (line.have <= need) {
                    sample.push_back(item);
                    used[index] = true;
                }
            }
            option.missing += std::max(0, need - line.have);
            option.parts.push_back(std::move(line));
        }
        if (required != recipe.numinputs) continue;
        if (!option.missing) {
            rules::CubeMatch match;
            option.verified = rules::cube_recipe(data.rules, data.cube_recipes, sample, difficulty, leader.expansion, leader.header.cls, match) == int(row);
            if (option.verified) ++report.ready;
        }
        report.options.push_back(std::move(option));
    }
    std::ranges::stable_sort(report.options, [](const CraftOption& left, const CraftOption& right) {
        if (left.verified != right.verified) return left.verified;
        return left.missing < right.missing;
    });
    return report;
}

}  // namespace d2d::client::autopilot_ui
