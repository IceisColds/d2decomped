// SPDX-License-Identifier: GPL-3.0-or-later
// Made-up items, tables and characters for the shared stash's tests (test_stash_*.cpp,
// test_stash_save.cpp): no game files, invented numbers.
#pragma once

#include <character.hpp>
#include <d2s.hpp>
#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <rules.hpp>
#include <shared_stash.hpp>
#include <test_data.hpp>
#include <world.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace d2d::test {

inline constexpr std::uint32_t kNow = 1000;

// A folder of its own, gone at the end.
struct StashFolder {
    std::filesystem::path dir;
    explicit StashFolder(const std::string& name) : dir(std::filesystem::temp_directory_path() / ("d2d_" + name)) {
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
    }
    ~StashFolder() { std::error_code error; std::filesystem::remove_all(dir, error); }
    StashFolder(const StashFolder&) = delete;
    StashFolder& operator=(const StashFolder&) = delete;
};

struct StashData : TestData {
    StashData() {
        constexpr int kUnitIds = 0x202;                 // Malah's, which a corpse's save asks for
        data.mon_npc.resize(1);
        data.mon_bin.assign(kUnitIds, 0);
        data.town.id = d2d::rules::level_ids::kActTowns[0];
        for (auto& bag : data.inv_layout) { bag.cols = 10; bag.rows = 4; }
        data.stash_layout[0].cols = data.stash_layout[1].cols = 6;
        data.stash_layout[0].rows = 4;
        data.stash_layout[1].rows = 8;
        auto& tables = data.item_tables.emplace();
        tables.stats.resize(200);
        for (std::size_t id = 0; id < 16; ++id) tables.stats[id].csv_bits = 32;
        tables.stats[d2d::d2s::kMaxLife].save_bits = 9;
        tables.stats[d2d::d2s::kMaxLife].save_add = 32;
        base("rin", "ring", 1, 1);
        base("uap", "helm", 2, 2);
        tables.armor.insert("uap");
        base("cm2", "lcha", 1, 2);
        base("box", "misc", 2, 2);
        base("key", "key", 1, 1);
        tables.stackable.insert("key");
        data.rules.item_base["key"].stackable = true;
        data.rules.item_base["key"].max_stack = 12;
        base("msf", "staf", 1, 3).quest = 10;
        base("hp1", "hpot", 1, 1);
        base("r01", "rune", 1, 1);
        base("r02", "rune", 1, 1);
        base("gcv", "gem", 1, 1);
        base("pk1", "ques", 1, 2);
        for (const char* code : { "hp1", "r01", "r02", "gcv" }) tables.compact.insert(code);
    }
    d2d::rules::ItemBase& base(const std::string& code, const std::string& type, int width, int height) {
        auto& info = data.rules.item_info[code];
        info.type = type;
        info.width = width;
        info.height = height;
        return data.rules.item_base[code];
    }
};

inline d2d::d2s::Item bag_item(const std::string& code, int column = 0, int row = 0) {
    d2d::d2s::Item item;
    item.code = code;
    item.panel = d2d::d2s::item_panel::kInventory;
    item.column = column;
    item.row = row;
    item.identified = true;
    return item;
}

inline d2d::game::Character character(const std::string& name, std::vector<d2d::d2s::Item> items = {}, bool hardcore = false) {
    d2d::game::Character out;
    out.name = name;
    out.character_class = 0;
    out.expansion = true;
    out.header.name = name;
    constexpr int kHardcore = 0x04, kExpansion = 0x20;
    out.header.status = std::uint8_t(kExpansion | (hardcore ? kHardcore : 0));
    out.stats.values[d2d::d2s::kLevel] = 1;
    out.items = std::move(items);
    return out;
}

// Every copy of an item with this seed among a list's items.
inline std::ptrdiff_t copies(const std::vector<d2d::d2s::Item>& items, std::uint32_t uid) { return std::ranges::count(items, uid, &d2d::d2s::Item::uid); }

inline std::ptrdiff_t copies(const d2d::game::SharedStash& stash, std::uint32_t uid) {
    auto count = copies(stash.grail, uid);
    for (const auto& tab : stash.tabs) count += copies(tab.items, uid);
    for (const auto& [code, pile] : stash.materials) count += copies(pile, uid);
    return count;
}

}  // namespace d2d::test
