// SPDX-License-Identifier: GPL-3.0-or-later
// The Loot tab's list: what the heroes took off the floor since the character
// entered, and what became of it. docs/autopilot.md "Panel".
#pragma once

#include "autopilot/grail_history.hpp"
#include "autopilot/panel.hpp"

#include <grail.hpp>
#include <world.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace d2d::client {

// What the list files `item` under; none for what it leaves out.
[[nodiscard]] std::optional<autopilot_ui::LootKind> loot_kind(const d2d::game::GameData& game_data, const d2d::d2s::Item& item);

class LootLog {
public:
    // A game begins: the same character's list goes on, another's starts afresh.
    void enter(d2d::game::World& world, std::string_view character, const std::filesystem::path& history = {});
    // At offline entry, reconcile identified stash copies with existing pickup history.
    void import_stash(const d2d::game::World& world);
    autopilot::FarmStats statistics;
    autopilot_ui::Recap recap;
    autopilot_ui::Expeditions expeditions;
    void watch_decision(const d2d::game::World& world, const autopilot::Decision& decision);
    std::vector<GrailEntry> collection;
    bool grail_warning = false;
    [[nodiscard]] bool grail_persistent() const { return !grail_path_.empty(); }
    // Where each find is now, a few times a second.
    void follow(const d2d::game::World& world);
    // The same, at once.
    void look(const d2d::game::World& world);
    [[nodiscard]] std::span<const autopilot_ui::LootRow> rows() const { return rows_; }     // the oldest first
    [[nodiscard]] const std::array<int, autopilot_ui::kLootKinds>& counts() const { return counts_; }
    [[nodiscard]] std::int64_t gold() const { return gold_; }

private:
    // A find somebody still has. `id`: its unit id in this game, -1 not met in it yet.
    struct Followed { std::size_t row = 0; int id = -1; std::uint32_t uid = 0; std::string code, holder; bool identified = false; };

    void take(const d2d::game::World& world, const d2d::game::Loot::Taken& taken);

    void open_grail(const d2d::game::World& world, const std::filesystem::path& history);
    void identify(const d2d::d2s::Item& item, std::size_t row);
    void record_find(const d2d::d2s::Item& item, const GrailFind& find, std::size_t index);
    d2d::rules::Grail grail_;
    std::vector<std::string> grail_keys_;            // each of the collection's rows in the tables, which the file is matched by
    std::filesystem::path grail_path_;
    bool expansion_ = false, hardcore_ = false;
    std::unordered_map<std::size_t, GrailFind> pending_;
    std::string character_;
    std::vector<autopilot_ui::LootRow> rows_;
    std::vector<Followed> followed_;
    std::unordered_map<int, std::size_t> found_;     // the rows of this game's unit ids: one dropped and taken again is no second find
    std::array<int, autopilot_ui::kLootKinds> counts_{};
    std::int64_t gold_ = 0;
    int ticks_ = 0;
    int candidate_ = -1;
};

}  // namespace d2d::client
