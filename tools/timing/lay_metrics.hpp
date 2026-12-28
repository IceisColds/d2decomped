// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <ostream>
#include <string_view>
#include <tuple>

namespace d2d::timing {
enum class LayMetric : std::size_t {
    retirements, ring_creations, direct, secondary, camp_ns, sync_ns, server_ns, client_ns, copies,
    initial, shrink, reorder, outside_removed, own_interleaved, outside_interleaved,
    completed, identical, probe_ns, count
};

struct LayMetrics {
    static constexpr std::array names{
        "retirements", "ring_creations", "relevel_direct", "relevel_secondary",
        "camp_rooms_ns", "sync_side_ns", "server_compose_ns", "client_compose_ns", "built_room_copies",
        "rebuild_initial", "rebuild_shrink", "rebuild_reorder", "rebuild_outside_removed",
        "rebuild_own_interleaved", "rebuild_outside_interleaved", "lays_completed", "lays_identical", "lay_probe_ns"
    };
    static_assert(names.size() == std::size_t(LayMetric::count));
    std::array<std::int64_t, names.size()> values{};
    static void header(std::ostream& output, std::string_view prefix) {
        for (auto name : names) output << ',' << prefix << name;
    }
    void write(std::ostream& output) const {
        for (auto value : values) output << ',' << value;
    }
};

// Compare fields, never padding or just a hash. DT1 tile pointers identify
// tiles within the same live level. A missing client overlay shows the server.
template<class Map>
struct LayImage {
    decltype(Map::picks) picks, drawn;
    decltype(Map::room_tiles) lists;
    decltype(Map::patches) patches;
    decltype(Map::walk) walk, tile_walk;

    explicit LayImage(const Map& level)
        : picks(level.picks), drawn(level.drawn), lists(level.room_tiles), patches(level.patches),
          walk(level.walk), tile_walk(level.tile_walk) {}

    bool same(const Map& level) const {
        const auto pick_key = [](const auto& pick) {
            return std::tie(pick.layer, pick.orient, pick.tile, pick.hidden, pick.cell, pick.stamp, pick.no_fade,
                            pick.frame, pick.frames, pick.group, pick.pops, pick.warp_room, pick.warp_id, pick.warp_lit);
        };
        const auto same_cell = [&](const auto& before, const auto& after) {
            return std::ranges::equal(before, after, {}, pick_key, pick_key);
        };
        const auto patch_key = [](const auto& patch) { return std::tie(patch.x, patch.y, patch.old_tile, patch.tile); };
        const auto tile_key = [](const auto& tile) { return std::tie(tile.cell, tile.pick); };
        const auto same_list = [&](const auto& before, const auto& after) {
            return std::ranges::equal(before, after, {}, tile_key, tile_key);
        };
        const auto same_room = [&](const auto& before, const auto& after) {
            return std::ranges::equal(before, after, same_list);
        };
        return walk == level.walk && tile_walk == level.tile_walk &&
            std::ranges::equal(patches, level.patches, {}, patch_key, patch_key) &&
            std::ranges::equal(lists, level.room_tiles, same_room) &&
            std::ranges::equal(picks, level.picks, same_cell) &&
            ((drawn.empty() && level.drawn.empty()) ||
             std::ranges::equal(drawn.empty() ? picks : drawn, level.shown(), same_cell));
    }
};
} // namespace d2d::timing
