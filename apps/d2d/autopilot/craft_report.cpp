// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/craft_report.hpp"

#include <autopilot.hpp>
#include <cube.hpp>
#include <gamedata.hpp>
#include <item_text.hpp>
#include <world.hpp>

#include <algorithm>
#include <cstddef>
#include <format>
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

std::string recipe_name(const game::GameData& data, const rules::CubeRecipe& recipe) {
    const auto& result = recipe.outputs.front();
    if (result.flags & output::kMod) return {};
    if (result.quality == 8) return recipe.description.empty() ? "Crafted gear" : recipe.description;
    if (result.kind != output::kCode) return {};
    if (result.quality == 4 && (result.code == "amu" || result.code == "rin")) return "Magic " + base_name(data, result.code);
    if (rules::item_of_type(data.rules, result.code, "rune") || rules::item_of_type(data.rules, result.code, "gem"))
        return "Upgrade to " + base_name(data, result.code);
    return {};
}

}  // namespace

CraftReport scan_crafts(const game::World& world) {
    CraftReport report;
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
