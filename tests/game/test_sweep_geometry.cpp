// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// FUN_0066c370. Compare the original ordered lists, including cross-level
// appends, before any client-ring filtering or deduplication.
#include <ds1.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <spawning.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

using namespace d2d::game;

namespace {

// Frozen from gamedata.cpp at 6f32e4538. Keep the allocating implementation
// independent of production geometry, room lookup and ordering.
struct RoomRect { int left, top, width, height; };           // act tiles

// A level's rooms, act tiles, in the order they were made (Level::rooms).
// The camp (a preset level, no generated rooms) as 8x8 rooms, row by row:
// its preset split (FUN_00666680), each put at the head of the level's
// list, as game.exe's (tools/emu drlg.py, level +0x10).
std::vector<RoomRect> room_rects(const Level& level) {
    std::vector<RoomRect> rects;
    if (!level.rooms.empty()) {
        for (const auto& room : level.rooms) rects.push_back({ level.world_x + room.x, level.world_y + room.y, room.width, room.height });
        return rects;
    }
    const int width = level.ds1.width() - 1, height = level.ds1.height() - 1;   // the DS1's last column and row are its edge
    for (int vertical = 0; vertical < height; vertical += 8)
        for (int horizontal = 0; horizontal < width; horizontal += 8)
            rects.push_back({ level.world_x + horizontal, level.world_y + vertical, std::min(8, width - horizontal), std::min(8, height - vertical) });
    return rects;
}

std::size_t room_count(const Level& level) {
    return level.rooms.empty() ? std::size_t((level.ds1.width() + 6) / 8) * std::size_t((level.ds1.height() + 6) / 8) : level.rooms.size();
}

// FUN_00642630: the level's first room holding the point, right and bottom edges out (FUN_0066b980).
// game.exe walks its list newest first; rooms don't overlap, so the order doesn't matter.
int room_holding(const std::vector<RoomRect>& rects, const Level& level, float horizontal, float vertical) {
    const int tile_x = level.world_x + int(std::floor(horizontal)), tile_y = level.world_y + int(std::floor(vertical));
    for (std::size_t index = 0; index < rects.size(); ++index)
        if (tile_x >= rects[index].left && tile_y >= rects[index].top && tile_x < rects[index].left + rects[index].width && tile_y < rects[index].top + rects[index].height) return int(index);
    return -1;
}

// FUN_0066bc20's test: under 6 tiles apart on both axes.
bool close(const RoomRect& room, const RoomRect& other) {
    const int gap_x = room.left < other.left ? other.left - room.width - room.left : room.left - other.width - other.left;
    const int gap_y = room.top < other.top ? other.top - room.height - room.top : room.top - other.height - other.top;
    return gap_x < 6 && gap_y < 6;
}

struct NearRoom { const Level* level; int room; RoomRect rect; };

// FUN_0066bbc0: a bubble sort moving a room wholly left of or above the
// one before it ahead.
void sort_near(std::vector<NearRoom>& list) {
    for (std::size_t pass = list.size() ? list.size() - 1 : 0; pass > 0; --pass)
        for (std::size_t index = 0; index + 1 < list.size(); ++index) {
            const auto &first = list[index].rect, &second = list[index + 1].rect;
            if (second.left + second.width <= first.left || second.top + second.height <= first.top) std::swap(list[index], list[index + 1]);
        }
}

// A room's near list (room2 +8, FUN_0066c370): its level's rooms close to
// it in the level's list order (newest first), itself included, sorted;
// then, for each vis slot n its flags hold (+0x28 & 0x10 << n, FUN_00667970:
// a wall tile of type 10 / 11 and style n; none in level 0x85), that slot's
// level (FUN_0066c220). Its rooms are tested for the bit of a slot j of its
// own Vis that names this level (FUN_0066be80, list order): for a walk
// across (Warp n -1), each such room close to this one, the first j that
// finds any; for a warp, the first such room, j the k-th slot back with k
// this slot's rank among this level's slots to that level, else the first
// j that finds one (FUN_0066be10 links it). Each append sorts the list
// again (FUN_0066bda0). tools/emu/near_rooms.py (test_room_near --near).
// The flags are every preset room's walk slots (walk_slot_flags), its walls'
// slots, and a plain room's cell's contact slots (FUN_00675770).
std::vector<NearRoom> old_near_list(const GameData& game_data, const Level& level, int room) {
    const auto rects = room_rects(level);
    const auto& self = rects[std::size_t(room)];
    std::vector<NearRoom> list;
    for (std::size_t index = rects.size(); index-- > 0;)
        if (close(self, rects[index])) list.push_back({ &level, int(index), rects[index] });
    sort_near(list);
    const auto flagged = [](const Level& other) { return other.room_flags.size() == room_count(other); };
    const auto flags = flagged(level) ? level.room_flags[std::size_t(room)] : 0;
    if (flagged(level) && level.id != 0x85)
        for (std::size_t slot = 0; slot < 8; ++slot) {
            // The slot's level is built here as game.exe does (FUN_006424a0).
            const bool warp = level.vis_warp[slot] != -1;
            if (!(flags & (0x10u << slot)) || level.vis[slot] <= 0) continue;
            const Level* other = game_data.level(level.vis[slot]);
            if (!other || !flagged(*other)) continue;
            const auto other_rects = room_rects(*other);
            // FUN_0066be80 on the other level's slot j.
            const auto take = [&](std::size_t back) {
                bool found = false;
                for (std::size_t index = other_rects.size(); index-- > 0;) {
                    if (!(other->room_flags[index] & (0x10u << back))) continue;
                    if (warp) { list.push_back({ other, int(index), other_rects[index] }); sort_near(list); return true; }
                    if (close(self, other_rects[index])) { list.push_back({ other, int(index), other_rects[index] }); sort_near(list); found = true; }
                }
                return found;
            };
            bool done = false;
            if (warp) {
                const auto rank = std::count(level.vis.begin(), level.vis.begin() + std::ptrdiff_t(slot), level.vis[slot]);
                std::ptrdiff_t seen = 0;
                for (std::size_t back = 0; back < 8 && !done; ++back) {
                    if (other->vis[back] != level.id) continue;
                    if (seen++ == rank) { done = take(back); break; }
                }
            }
            for (std::size_t back = 0; back < 8 && !done; ++back)
                if (other->vis[back] == level.id) done = take(back);
        }
    for (const auto& neighbour : level.nearby) {
        // Two levels with flags: the slots' (above), a walk across too.
        if (flagged(level) && flagged(*neighbour.level)) continue;
        const auto other = room_rects(*neighbour.level);
        for (std::size_t index = other.size(); index-- > 0;)
            if (close(self, other[index])) { list.push_back({ neighbour.level, int(index), other[index] }); sort_near(list); }
    }
    for (const auto& warp : level.warps) {
        if (room_holding(rects, level, warp.x, warp.y) != room) continue;
        const Level* destination = game_data.level(warp.destination);
        if (!destination || destination->rooms.empty()) continue;
        if (flagged(level) && flagged(*destination)) continue;                // the flags' (above)
        const auto back = std::ranges::find(destination->warps, level.id, &Level::Warp::destination);
        if (back == destination->warps.end()) continue;
        const auto other = room_rects(*destination);
        if (const int there = room_holding(other, *destination, back->x, back->y); there >= 0) {
            list.push_back({ destination, there, other[std::size_t(there)] });
            sort_near(list);
        }
    }
    return list;
}

// automap_rooms returns near_list verbatim, including duplicates and act coordinates.
bool matches(const std::vector<NearRoom>& expected, const std::vector<AutomapRoom>& actual) {
    return std::ranges::equal(expected, actual, [](const NearRoom& before, const AutomapRoom& after) {
        return before.level == after.level && before.room == after.room &&
               before.rect.left == after.x && before.rect.top == after.y &&
               before.rect.width == after.width && before.rect.height == after.height;
    });
}

bool compare_level(const GameData& data, const Level& level, std::uint32_t seed, bool* swap_checked = nullptr) {
    const auto rects = room_rects(level);
    if (rects.empty()) throw std::runtime_error("empty level");
    bool across = false;
    for (std::size_t index = 0; index < rects.size(); ++index) {
        const auto& rect = rects[index];
        const float left = float(rect.left - level.world_x), top = float(rect.top - level.world_y);
        if (room_of(level, left, top) != int(index)) throw std::runtime_error("wrong room at upper left");
        const auto expected = old_near_list(data, level, int(index));
        auto actual = automap_rooms(data, level, left, top);
        if (!matches(expected, actual)) {
            std::fprintf(stderr, "seed %u level %d room %zu expected %zu entries, got %zu\n",
                         unsigned(seed), level.id, index, expected.size(), actual.size());
            throw std::runtime_error("ordered near list mismatch");
        }
        if (swap_checked && !*swap_checked && actual.size() >= 2) {
            std::swap(actual[0], actual[1]);
            if (matches(expected, actual)) throw std::runtime_error("missed swapped rooms");
            *swap_checked = true;
        }
        for (const auto& entry : expected)
            if (entry.level != &level && close(rect, entry.rect)) across = true;
    }
    return across;
}

// Exercise the same comparison without MPQs. Change geometry at the same
// address, then detach and destroy the neighbour before the last query.
void check_rebuild() {
    auto data = std::make_unique<GameData>();
    auto& source = data->town;
    source.id = 1;
    source.ds1 = d2d::ds1::Map(18, 12, 0, 0);
    auto& other = data->levels[2];
    other = std::make_unique<Level>();
    other->id = 2;
    other->world_x = 17;
    other->rooms.resize(2);
    other->rooms[1].y = 8;
    source.nearby.push_back({ other.get(), 17, 0 });
    bool swapped = false;
    if (!compare_level(*data, source, 0, &swapped) || !swapped) throw std::runtime_error("missing border or swap check");
    std::puts("Swapped entries rejected");
    source.ds1 = d2d::ds1::Map(20, 15, 0, 0);
    other->world_x = 19;
    source.nearby.front().dx = 19;
    if (!compare_level(*data, source, 0)) throw std::runtime_error("missing rebuilt border");
    source.vis[0] = 2;
    other->vis[0] = 1;
    source.vis_warp[0] = other->vis_warp[0] = -1;
    source.room_flags.assign(room_count(source), 0x10u);
    other->room_flags = { 0x10u, 0u };
    if (!compare_level(*data, source, 0) || !compare_level(*data, *other, 0))
        throw std::runtime_error("missing flagged link");
    source.vis_warp[0] = 1;
    compare_level(*data, source, 0);
    source.room_flags.clear();
    other->room_flags.clear();
    auto& outward = source.warps.emplace_back();
    outward.destination = 2;
    outward.x = 8.f;
    outward.y = 1.f;
    auto& back = other->warps.emplace_back();
    back.destination = 1;
    back.x = 1.f;
    back.y = 8.f;
    compare_level(*data, source, 0);
    source.warps.clear();
    source.nearby.clear();
    other.reset();
    if (compare_level(*data, source, 0)) throw std::runtime_error("freed neighbour retained");
}

}  // namespace

int main() try {
    check_rebuild();
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !*root || !std::filesystem::exists(std::filesystem::path(root) / "d2data.mpq")) {
        std::puts("SKIP: set D2_MPQ_DIR for generated maps");
        return D2D_TEST_SKIPPED;
    }
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    namespace ids = d2d::rules::level_ids;
    for (const auto seed : { 0x1234u, 0x31415926u, 0x76543210u }) {
        auto data = load_game_data(root, patch ? patch : "", seed);
        if (!data) throw std::runtime_error("game data load failed");
        // Resolve Act I before either implementation queries a lazy link.
        for (int number = 1; number < 137; ++number)
            if (ids::act_of(number) == 0) (void)data->level(number);
        data->poll_levels();
        const auto* moor = data->level(ids::kBloodMoor);
        const auto* den = data->level(ids::kDenOfEvil);
        if (!moor || !den || moor->rooms.empty() || den->rooms.empty() || !data->town.rooms.empty())
            throw std::runtime_error("expected preset camp, outdoor Moor and maze Den");
        const bool camp_border = compare_level(*data, data->town, seed);
        const bool moor_border = compare_level(*data, *moor, seed);
        compare_level(*data, *den, seed);
        if (!camp_border || !moor_border) throw std::runtime_error("missing cross-level border");
        std::printf("Seed %u passed all camp, Moor and Den rooms\n", seed);
    }
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
