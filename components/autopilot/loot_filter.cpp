// SPDX-License-Identifier: GPL-3.0-or-later
#include "loot_filter.hpp"

#include <userdir.hpp>

#include <algorithm>
#include <charconv>
#include <format>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace d2d::autopilot {
namespace {

int number(std::string_view value, int low, int high, int fallback) {
    int parsed = 0;
    if (value.empty()) return fallback;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size() || parsed < low || parsed > high) return fallback;
    return parsed;
}

float threshold(std::string_view value, float fallback) {
    if (value == "off") return -1.f;
    const bool half = value.ends_with(".5");
    if (half || value.ends_with(".0")) value.remove_suffix(2);
    const int whole = number(value, 0, half ? 5 : 6, -1);
    return whole < 0 ? fallback : float(whole) + (half ? 0.5f : 0.f);
}

std::filesystem::path filter_path() { return userdir::user_dir("d2d") / "autopilot-loot.cfg"; }

LootFilter& active() {
    static LootFilter filter = load_filter(filter_path());
    return filter;
}

}  // namespace

bool LootFilter::reserves(std::string_view code) const {
    if (code.size() != 3 || code.front() != 'r') return false;
    const int rune = number(code.substr(1), 1, 33, 0);
    return rune > 0 && (rune >= rune_from || reserved[std::size_t(rune)]);
}

LootFilter load_filter(const std::filesystem::path& file) {
    userdir::Config cfg;
    userdir::load_cfg(file, cfg);
    LootFilter filter;
    for (std::size_t index = 0; index < kFamilyNames.size(); ++index)
        filter.stash[index] = threshold(cfg[std::string(kFamilyNames[index])], filter.stash[index]);
    filter.highlight = threshold(cfg["Highlight"], filter.highlight);
    const float poison = threshold(cfg["Poison"], filter.poison);
    if (poison >= 0 && poison <= 1) filter.poison = poison;
    filter.rune_from = number(cfg["RuneFrom"], 1, 33, filter.rune_from);
    for (std::size_t rune = 1; rune < filter.reserved.size(); ++rune)
        filter.reserved[rune] = cfg[std::format("KeepR{:02}", rune)] == "on";
    filter.small_charm_life = number(cfg["SmallCharmLife"], 1, 20, 0);
    filter.skillers = cfg["Skillers"] == "on";
    filter.auto_cube = cfg["AutoCube"] != "off";
    return filter;
}

const LootFilter& loot_filter() { return active(); }

bool save_thresholds(const LootFilter& edited) {
    std::vector<std::pair<std::string, std::string>> changes;
    for (std::size_t index = 0; index < kFamilyNames.size(); ++index) {
        const float value = edited.stash[index];
        changes.emplace_back(kFamilyNames[index], value < 0 ? "off" : std::format("{:g}", value));
    }
    if (!userdir::save_cfg(filter_path(), changes)) return false;
    active().stash = edited.stash;
    return true;
}

}  // namespace d2d::autopilot
