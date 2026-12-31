// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Khalim's Flail and full bags (d2d's own: game.exe has no autopilot): the leader clears the place of its size that
// costs least, moves what it won't part with, and lays down no quest item, kept rune or potion it needs. For loot worth
// more than they cost, spare potions go.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <quests.hpp>
#include <quests_act3.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace d2d::game;
namespace quest = d2d::rules::quest;

int main() try {
    namespace fs = std::filesystem;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kSorceress, "Leader", false, true, rng);
    Character character;
    character.name = "Leader";
    character.character_class = d2d::d2s::kSorceress;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.stats.values[d2d::d2s::kLevel] = 30;
    character.stats.values[d2d::d2s::kGoldBank] = 100000;        // not broke: it would earn some first
    character.items = std::move(fresh.items);
    character.fresh = true;
    character.expansion = true;
    for (int done = 1; done < d2d::rules::LamEsenQuest::kQuest + 1; ++done) {
        quest::set(character.header.quests[0], done, 0);
        quest::set(character.header.quests[0], done, 13);
    }
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    auto& lead = world.lead();
    const auto arrive = [&](int level_id) {
        const Level* there = data->level(level_id);
        assert(there);
        const auto [spot_x, spot_y] = there->nearest_free(there->start.first, there->start.second);
        world.arrive(there, spot_x, spot_y, "the test");
    };
    d2d::autopilot::Brain brain;
    brain.set_enabled(true);
    std::uint32_t now = 60 * kTickMs;
    std::string doing;
    bool restarted = false;
    const auto play = [&](int ticks, auto&& till) {
        for (int tick = 0; tick < ticks && !restarted && !till(); ++tick) {
            world.fight.monsters.clear();                  // the bags alone
            auto decision = brain.tick(d2d::autopilot::snapshot_from(world));
            if (decision.status.objective != doing) std::printf("%d %s\n", tick, (doing = decision.status.objective).c_str());
            restarted = decision.action != d2d::autopilot::ClientAction::none;
            std::vector<Order> orders;
            for (auto& command : decision.commands) orders.push_back({ lead.id, std::move(command) });
            world.tick(orders, now + kTickMs, now);
            now += kTickMs;
        }
    };
    // A visit to town first: she won't go back at once for full bags.
    arrive(d2d::rules::level_ids::kKurastDocks);
    play(6000, [&] { return !in_town(world.level); });
    assert(!in_town(world.level));
    arrive(d2d::rules::level_ids::kTravincal);

    auto& items = lead.character.items;
    const auto bagged = [](const d2d::d2s::Item& item) { return item.location == d2d::d2s::item_location::kStored && item.panel == d2d::d2s::item_panel::kInventory; };
    const auto stored = [](const d2d::d2s::Item& item) { return item.location == d2d::d2s::item_location::kStored; };
    std::erase_if(items, bagged);
    const auto& layout = data->inv_layout[std::size_t(lead.character.header.cls)];
    assert(layout.cols == 10 && layout.rows == 4);
    int next_id = 9000;
    const auto pack = [&](const char* code, int column, int row, int quality = 2) {
        auto& item = items.emplace_back();
        item.id = ++next_id;
        item.code = code;
        item.quality = quality;
        item.identified = true;
        item.ilvl = 30;
        item.durability = item.max_durability = 20;
        item.quantity = 5;
        item.location = d2d::d2s::item_location::kStored;
        item.panel = d2d::d2s::item_panel::kInventory;
        item.column = column;
        item.row = row;
        return item.id;
    };
    const auto has = [&](int item_id) { return std::ranges::contains(items, item_id, &d2d::d2s::Item::id); };
    const auto count = [&](bool healing) {
        return std::ranges::count_if(items, [&](const auto& item) { return healing ? d2d::autopilot::is_healing(item.code) : d2d::autopilot::is_mana(item.code); });
    };
    // A full belt, so that no potion leaves the bags for it.
    std::erase_if(items, [](const auto& item) { return item.location == d2d::d2s::item_location::kBelt; });
    const int boxes = data->belts[std::size_t(belt_index(*data, items))].boxes;
    for (int box = 0; box < boxes; ++box) {
        auto& potion = items.emplace_back();
        potion.id = ++next_id;
        potion.code = box % 4 < 2 ? "hp3" : "mp3";
        potion.quality = 2;
        potion.identified = true;
        potion.location = d2d::d2s::item_location::kBelt;
        potion.slot = box;
    }
    // Khalim's other pieces, the Cube and the tomes; a helm too heavy for her and a wand to sell; potions she wants in every third cell
    // of the rest, unique jewels in the others.
    std::vector<int> kept{ pack("box", 0, 0), pack("qey", 0, 2), pack("qbr", 1, 2), pack("qhr", 0, 3), pack("tbk", 2, 0), pack("ibk", 2, 2) };
    const int helm = pack("ghm", 5, 1), wand = pack("wnd", 8, 0);
    std::vector<int> jewels;
    for (int column = 0; column < layout.cols; ++column)
        for (int row = 0; row < layout.rows; ++row) {
            const bool covered = std::ranges::any_of(items, [&](const auto& item) {
                if (!bagged(item)) return false;
                const auto [width, height] = d2d::rules::item_size(data->rules, item.code);
                return column >= item.column && column < item.column + width && row >= item.row && row < item.row + height;
            });
            if (covered) continue;
            if ((column + row) % 3 == 0) kept.push_back(pack(count(true) < d2d::autopilot::potions_wanted(world, true) ? "hp3" : "mp3", column, row));
            else jewels.push_back(pack("jew", column, row, 7));
        }
    assert(count(true) <= d2d::autopilot::potions_wanted(world, true) && count(false) <= d2d::autopilot::potions_wanted(world, false));
    assert(d2d::autopilot::free_cells(world) == 0);
    world.loot.enter(world.level);
    world.loot.put({ .code = "qf1", .quality = 2 }, float(lead.player.x), float(lead.player.y), 1, world.fight.spawning.game, 1000);

    play(1500, [&] { return world.carries("qf1"); });
    const auto left = std::ranges::count_if(jewels, has);
    std::printf("helm %d, wand %d, %d of %d jewels left\n", int(has(helm)), int(has(wand)), int(left), int(jewels.size()));
    std::fflush(stdout);
    assert(!restarted && world.carries("qf1"));
    assert(std::ranges::all_of(kept, has));
    assert(!has(helm) && left >= std::ssize(jewels) - 2);
    std::puts("OK: the Flail fits, and nothing she needs is lost");

    // A mana potion with a box free in the belt: nothing's laid down for it.
    const auto spare = [&] {
        d2d::d2s::Item small;
        small.code = "jew";
        return d2d::autopilot::room_in(world, d2d::d2s::item_panel::kInventory, small);
    };
    for (auto [column, row] = spare(); column >= 0; std::tie(column, row) = spare()) pack("jew", column, row, 7);
    items.erase(std::ranges::find_if(items, [](const auto& item) { return item.location == d2d::d2s::item_location::kBelt && item.code == "mp3"; }));
    while (count(false) >= d2d::autopilot::potions_wanted(world, false))
        items.erase(std::ranges::find_if(items, [](const auto& item) { return item.location == d2d::d2s::item_location::kBelt && item.code == "mp3"; }));
    const auto beside_flail = [&](const d2d::d2s::Item& item) { return bagged(item) && item.code != "qf1"; };      // that goes into the Cube
    const auto packed = std::ranges::count_if(items, beside_flail), drinks = count(false);
    world.loot.put({ .code = "mp3", .quality = 2 }, float(lead.player.x), float(lead.player.y), 1, world.fight.spawning.game, 1000);
    play(300, [&] { return count(false) > drinks; });
    assert(count(false) == drinks + 1 && std::ranges::count_if(items, beside_flail) == packed);
    std::puts("OK: a potion for the belt costs nothing in the bags");

    // Nothing but what she needs and rejuvenation potions: four of those stay.
    std::erase_if(items, stored);
    pack("box", 0, 0), pack("qey", 0, 2), pack("qbr", 1, 2), pack("qhr", 0, 3), pack("tbk", 2, 0), pack("ibk", 2, 2);
    for (auto [column, row] = spare(); column >= 0; std::tie(column, row) = spare()) pack("rvs", column, row);
    world.loot.put({ .code = "qf1", .quality = 2 }, float(lead.player.x), float(lead.player.y), 1, world.fight.spawning.game, 1000);
    play(1500, [&] { return world.carries("qf1"); });
    assert(!restarted && world.carries("qf1") && std::ranges::count(items, "rvs", &d2d::d2s::Item::code) >= 4);
    std::puts("OK: rejuvenation potions make way too");

    // Rich and alone, the bags full of potions she wants and runes: some of the potions go, a few stay.
    std::erase_if(items, stored);
    lead.character.stats.values[d2d::d2s::kGoldBank] = 250000;
    pack("box", 0, 0), pack("qey", 0, 2), pack("qbr", 1, 2), pack("qhr", 0, 3), pack("tbk", 2, 0), pack("ibk", 2, 2);
    for (int column = layout.cols - 1; column >= 0; --column)
        for (int row = 0; row < layout.rows; ++row) {
            if (std::ranges::any_of(items, [&](const auto& item) {
                    const auto [width, height] = d2d::rules::item_size(data->rules, item.code);
                    return bagged(item) && column >= item.column && column < item.column + width && row >= item.row && row < item.row + height; })) continue;
            const bool drink = count(true) < d2d::autopilot::potions_wanted(world, true), mana = count(false) < d2d::autopilot::potions_wanted(world, false);
            pack(drink ? "hp3" : mana ? "mp3" : "r24", column, row);
        }
    const auto runes = std::ranges::count(items, "r24", &d2d::d2s::Item::code);
    std::printf("%d healing, %d mana, %d runes\n", int(count(true)), int(count(false)), int(runes));
    world.loot.put({ .code = "qf1", .quality = 2 }, float(lead.player.x), float(lead.player.y), 1, world.fight.spawning.game, 1000);
    play(1500, [&] { return world.carries("qf1"); });
    assert(!restarted && world.carries("qf1") && std::ranges::count(items, "r24", &d2d::d2s::Item::code) == runes);
    assert(count(true) >= 8 && count(false) >= 4);
    std::puts("OK: for a quest item even wanted potions make way");

    // Alone and short of gold, bags full of potions: a plate that sells for more than those in its place is taken, a cap isn't.
    lead.character.stats.values[d2d::d2s::kGoldBank] = 20000;
    std::erase_if(items, stored);
    pack("box", 0, 0), pack("tbk", 2, 0), pack("ibk", 2, 2);
    for (auto [column, row] = spare(); column >= 0; std::tie(column, row) = spare()) pack(column % 2 == 0 ? "hp3" : "mp3", column, row);
    const auto full = count(true) + count(false);
    world.loot.put({ .code = "cap", .quality = 2 }, float(lead.player.x), float(lead.player.y), 1, world.fight.spawning.game, 1000);
    world.loot.put({ .code = "ful", .quality = 2 }, float(lead.player.x), float(lead.player.y), 40, world.fight.spawning.game, 1000);
    play(1500, [&] { return world.carries("ful"); });
    assert(!restarted && world.carries("ful") && !world.carries("cap"));
    assert(count(true) + count(false) >= full - 6 && std::ranges::contains(items, "box", &d2d::d2s::Item::code));
    std::puts("OK: spare potions make way for what sells");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_make_way: %s\n", error.what());
    return 1;
}
