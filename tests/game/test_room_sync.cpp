// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// FUN_0061b730: a client's last room, against replay from the original inputs.
#include <ds1.hpp>
#include <outdoor_data.hpp>
#include <room_sync.hpp>
#include <spawning.hpp>
#include <tile_pick.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace {
using namespace d2d::game;
using namespace d2d::drlg;

void require(bool result, const char* message) {
    if (!result) throw std::runtime_error(message);
}

template<class Values, class Key>
bool match(const Values& left, const Values& right, Key key) {
    return std::ranges::equal(left, right, {}, key, key);
}

bool same_room(const BuiltRoom& left, const BuiltRoom& right) {
    const auto fields = [](const BuiltRoom& room) {
        return std::tie(room.x, room.y, room.width, room.height, room.kind, room.upper, room.step, room.plain, room.seed,
                        room.room1_seed, room.tile_seed.low, room.tile_seed.high, room.tile_dt1s, room.vis, room.starts);
    };
    const auto warp = [](const auto& entry) { return std::tie(entry.x, entry.y, entry.slot, entry.right); };
    return fields(left) == fields(right) &&
        match(left.tiles, right.tiles, [](const auto& tile) {
            return std::tie(tile.layer, tile.x, tile.y, tile.orient, tile.file, tile.index, tile.word, tile.next,
                            tile.door, tile.layers, tile.keep, tile.frame, tile.frames);
        }) &&
        match(left.chains, right.chains, [](const auto& chain) { return std::tie(chain.floor, chain.head); }) &&
        match(left.warps, right.warps, warp) && match(left.wall_warps, right.wall_warps, warp) &&
        match(left.units, right.units, [](const auto& unit) {
            return std::tie(unit.type, unit.id, unit.mode, unit.x, unit.y, unit.flags, unit.path, unit.actions);
        }) &&
        match(left.areas, right.areas, [](const auto& area) {
            return std::tie(area.left, area.top, area.right, area.bottom, area.id, area.skip,
                            area.full_left, area.full_top, area.full_right, area.full_bottom);
        }) &&
        match(left.shares, right.shares, [](const auto& share) {
            return std::tie(share.owner, share.tile, share.word, share.old_file, share.old_index, share.file, share.index);
        }) &&
        match(left.spawns, right.spawns, [](const auto& spawn) { return std::tie(spawn.x, spawn.y, spawn.index); }) &&
        match(left.warp_tiles, right.warp_tiles, [](const auto& record) { return std::tie(record.id, record.head, record.lit); });
}

void compare(const LaySide& side, const LaySide& reference) {
    require(side.order == reference.order && side.outside == reference.outside &&
            match(side.origins, reference.origins, [](const auto& origin) {
                return std::tie(origin.level, origin.dx, origin.dy);
            }), "layer order or origins");
    require(side.layer->own() == reference.layer->own(), "own count");
    require(std::ranges::equal(side.layer->rooms(), reference.layer->rooms(), same_room), "live layer");
    // release writes the current owner RNG streams and DT1 lists back to every room.
    auto first = *side.layer;
    auto second = *reference.layer;
    require(std::ranges::equal(std::move(first).release(), std::move(second).release(), same_room), "released layer");
}

void run(std::uint32_t seed) {
    auto assets = std::make_unique<OutdoorAssets>();
    auto& map = assets->maps.emplace_back(25, 9, 1, 1);
    for (auto& cell : map.floors().front().cells) cell = d2d::ds1::Map::tile(2);
    // Style 30 blank edge tiles are re-picked by the next room on the
    // owner's stream. Ordinary preset edges keep their first pick.
    for (const auto column : { 8u, 16u }) map.floors().front().cells[column] = d2d::ds1::Map::tile(0x1e00002u);
    auto& preset = assets->data.presets[1];
    preset.maps[0] = &map;
    preset.logicals = 1;
    preset.dt1_mask = 1;
    preset.kill_edge = 0;
    auto& file = assets->dt1s.emplace_back();
    file.tiles = { { 0, 0, 0, 1 }, { 0, 0, 0, 2 }, { 0, 30, 0, 1 }, { 0, 30, 0, 2 } };
    index_dt1_keys(file);
    Level level, neighbour;
    level.id = 2;
    neighbour.id = 3;
    level.assets = assets.get();
    level.tile_dt1s.heads.by_bit[0] = &file;
    for (int column = 0; column < 3; ++column) {
        auto& room = level.rooms.emplace_back();
        room.x = 8 * column;
        room.kind = 2;
        room.def = 1;
        room.seed = seed + std::uint32_t(column);
        room.rolled = true;
        room.units = { { 1, 11, 0, 2, 2 }, { 1, 12, 0, 42, 2 }, { 1, 13, 0, 82, 2 } };
    }
    Spawning spawning;
    spawning.room_order = { { &neighbour, 0 }, { &level, 0 } };
    std::vector<std::string> notes;
    const auto outside = [&](int pick) {
        NextDoorLay source;
        auto& room = source.rooms.emplace_back();
        room.x = -8;
        room.y = 0;
        room.tile_seed.low = seed;
        room.tile_dt1s.push_back(&file);
        room.tiles.push_back({ 1, 0, 0, 0, &file, pick, 6 });
        room.chains.push_back({ true, 0 });
        source.room_ids.push_back(0);
        source.came_up.push_back(0);
        NextDoorRooms next;
        next.sources.push_back(std::make_shared<const NextDoorLay>(std::move(source)));
        next.rooms = next.sources.front()->rooms;
        next.ids.emplace_back(&neighbour, 0);
        next.steps.push_back(0);
        next.origins.push_back({ &neighbour, -8, 0 });
        return next;
    };
    const auto original = outside(0);
    const auto repicked = outside(1);
    using Order = std::vector<std::size_t>;
    const auto sync = [&](LaySide& side, const Order& order, const NextDoorRooms& next, bool client = true) {
        return sync_side(level, side, order, next, &spawning, notes, client);
    };
    const auto replay = [&](const Order& order, const NextDoorRooms& next) {
        LaySide reference;
        require(sync(reference, order, next) == RoomSync::rebuilt, "fresh replay");
        return reference;
    };
    // List indices are reversed. Rooms 1 and 0 have no server step and tie at size().
    const Order prefix{ 2, 1 }, all{ 2, 1, 0 };
    auto side = replay({ 2 }, original);
    require(sync(side, prefix, original) == RoomSync::extended, "ordinary append");
    compare(side, replay(prefix, original));
    auto historical = side;
    // An ordinary sync rewrites steps even if no rooms come up. Restoring
    // the old steps later must not silently revalidate that prefix.
    auto moved = original;
    moved.steps[0] = 1;
    require(sync(historical, prefix, moved) == RoomSync::unchanged, "step update");
    require(sync(historical, prefix, original) == RoomSync::unchanged, "step restoration");
    require(sync(historical, all, original) == RoomSync::rebuilt, "lost step history");
    compare(historical, replay(all, original));
    auto stale = side;
    auto shifted = side;
    require(sync(side, all, original) == RoomSync::extended, "equal-step client append");
    compare(side, replay(all, original));
    for (std::size_t index = 0; index < 3; ++index) {
        const auto& room = side.layer->rooms()[index];
        require(!room.tiles.empty() && !room.areas.empty() && !room.shares.empty() && room.units.size() == 1, "empty coverage");
    }
    require(sync(stale, all, repicked) == RoomSync::rebuilt, "re-picked neighbour reused");
    compare(stale, replay(all, repicked));
    require(!same_room(side.layer->rooms().back(), stale.layer->rooms().back()), "re-pick invisible");
    auto removed = replay(prefix, original);
    require(sync(removed, all, {}) == RoomSync::rebuilt, "removed outside room");
    compare(removed, replay(all, {}));
    auto batch = replay({ 2 }, original);
    require(sync(batch, all, original) == RoomSync::extended, "ordered batch");
    compare(batch, replay(all, original));
    auto isolated = replay(prefix, {});
    require(sync(isolated, all, {}) == RoomSync::extended, "isolated append");
    compare(isolated, replay(all, {}));
    LaySide server;
    sync(server, prefix, original, false);
    require(sync(server, all, original, false) == RoomSync::rebuilt, "server shortcut");
    // Two tied appends in a row also exercise the remaining preset units,
    // area labels and owner streams from the first shortcut.
    spawning.room_order.pop_back();
    auto chain = replay({ 2 }, original);
    require(sync(chain, prefix, original) == RoomSync::extended, "first client tie");
    compare(chain, replay(prefix, original));
    require(sync(chain, all, original) == RoomSync::extended, "second client tie");
    compare(chain, replay(all, original));
    spawning.room_order.emplace_back(&level, 0);
    // The formerly client-only last room now has an earlier server step.
    spawning.room_order.emplace_back(&level, 2);
    auto earlier = replay(prefix, original);
    require(sync(earlier, all, original) == RoomSync::extended, "earlier last step");
    compare(earlier, replay(all, original));
    require(sync(shifted, all, original) == RoomSync::rebuilt, "changed prefix steps");
    compare(shifted, replay(all, original));
}
} // namespace

int main() try {
    for (const auto seed : { 1u, 0x1234u, 0x76543210u }) run(seed);
    std::puts("Room append and full replay agree");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
