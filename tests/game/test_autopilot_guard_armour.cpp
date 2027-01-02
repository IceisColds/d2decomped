// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A hero's mercenary gets the armour and the helm the hero has no use for (d2d's own: game.exe has no autopilot), the
// better one in place of the worse, off the floor or from a shop. What a person gave him stays on, and what a person
// picked up isn't his.

#include <autopilot.hpp>
#include <by_hand.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <mercenaries.hpp>
#include <runewords.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, d2d::d2s::kSorceress, "Lyra", false, true, rng);
    Character sorceress;
    sorceress.name = "Lyra";
    sorceress.character_class = d2d::d2s::kSorceress;
    sorceress.header = std::move(fresh.header);
    sorceress.header.difficulty = { 0, 0x80, 0 };
    sorceress.stats = fresh.stats;
    sorceress.stats.values[d2d::d2s::kLevel] = 46;
    sorceress.stats.values[d2d::d2s::kGold] = 60000;
    sorceress.panel = panel_stats(*data, sorceress.header, sorceress.items, sorceress.stats);
    sorceress.fresh = true;
    sorceress.expansion = true;
    set_map_seed(*data, seed, 1);
    World world(&*data, -1, -1);
    world.enter(std::move(sorceress));
    auto& lyra = world.lead();
    lyra.autopiloted = true;
    const Level* town = data->level(d2d::rules::level_ids::kRogueEncampment);
    assert(town);
    world.arrive(town, town->start.first, town->start.second, "town");
    world.act_as(lyra);
    auto& header = lyra.character.header;
    for (const auto& row : data->rules.hirelings)
        if (row.version >= 100 && row.difficulty == 2 && d2d::autopilot::guard_with(world, row.id, 40, "Holy Freeze")) header.merc_type = std::uint16_t(row.id);
    header.merc_seed = 77;
    header.merc_exp = 100 * 41 * 40 * 40;
    world.spawn_merc();
    assert(lyra.merc && lyra.merc->alive());

    int next_id = 9000;
    auto& items = lyra.character.items;
    const auto piece = [&](const char* code, int defense, int quality = 2) {
        d2d::d2s::Item item;
        item.id = ++next_id;
        item.code = code;
        item.quality = quality;
        item.identified = true;
        item.ilvl = 45;
        item.defense = defense;
        item.durability = item.max_durability = 40;
        item.location = d2d::d2s::item_location::kStored;
        item.panel = d2d::d2s::item_panel::kInventory;
        return item;
    };
    const auto bag = [&](d2d::d2s::Item item) {
        std::erase_if(items, [](const auto& other) { return other.location == d2d::d2s::item_location::kStored; });
        lyra.held.reset();
        items.push_back(std::move(item));
        return next_id;
    };
    std::uint32_t now = 1000;
    const auto arm = [&] {
        std::vector<Order> orders;
        for (auto& command : d2d::autopilot::arm_mercenary(world)) orders.push_back({ lyra.id, std::move(command) });
        world.fight.monsters.clear();
        world.tick(orders, now + kTickMs, now);
        now += kTickMs;
        world.act_as(lyra);
        return !orders.empty();
    };
    const auto wears = [&](int slot) {
        const auto& worn = lyra.character.merc_items;
        const auto found = std::ranges::find(worn, slot, &d2d::d2s::Item::slot);
        return found == worn.end() ? -1 : found->id;
    };
    namespace body = d2d::d2s::body_location;
    // Too heavy for her, and no use to her: his, unless she needs the gold it sells for.
    lyra.character.stats.values[d2d::d2s::kGold] = lyra.character.stats.values[d2d::d2s::kGoldBank] = 0;
    bag(piece("chn", 75));
    assert(!d2d::autopilot::for_mercenary(world, items.back()) && d2d::autopilot::fate_of(world, items.back()) == d2d::autopilot::ItemFate::sell);
    lyra.character.stats.values[d2d::d2s::kGoldBank] = 400000;
    const int chain = bag(piece("chn", 75));
    assert(d2d::autopilot::fate_of(world, items.back()) == d2d::autopilot::ItemFate::keep);
    assert(arm() && wears(body::kTorso) == chain);
    const int splint = bag(piece("spl", 95));
    assert(arm() && wears(body::kTorso) == splint);
    bag(piece("chn", 75));
    assert(!arm() && wears(body::kTorso) == splint && !d2d::autopilot::for_mercenary(world, items.back()));
    const int helm = bag(piece("ghm", 34));
    assert(arm() && wears(body::kHead) == helm);
    std::puts("OK: he wears what she finds and can't use, the better one after");

    // Not what a person picked up, nor for a mercenary another would be hired in place of.
    auto theirs = piece("plt", 125);
    theirs.uid = 4242;
    bag(theirs);
    assert(d2d::autopilot::for_mercenary(world, items.back()));
    world.by_hand.gear.insert(theirs.uid);
    assert(!d2d::autopilot::for_mercenary(world, items.back()) && !arm());
    world.by_hand.gear.clear();
    const auto freezes = std::exchange(header.merc_type, std::uint16_t(0));
    assert(!d2d::autopilot::for_mercenary(world, items.back()) && !arm() && wears(body::kTorso) == splint);
    header.merc_type = freezes;

    // Resistances count beside the defense, and a helm that steals life goes before either.
    auto warded = piece("chn", 75, 4);
    for (const int resist : { int(d2d::d2s::kFireResist), int(d2d::d2s::kColdResist), int(d2d::d2s::kLightningResist) }) warded.props.push_back({ .stat = resist, .value = 10 });
    const int ward = bag(std::move(warded));
    assert(arm() && wears(body::kTorso) == ward);
    auto leech = piece("hlm", 15, 4);
    leech.props.push_back({ .stat = d2d::d2s::kLifeDrainMinDamage, .value = 4 });
    const int thirsty = bag(std::move(leech));
    assert(arm() && wears(body::kHead) == thirsty);
    bag(piece("ghm", 34));
    assert(!arm() && wears(body::kHead) == thirsty);
    std::puts("OK: resistances and stolen life count");

    // A shop's, while there's gold for it: the best the purse runs to, dead or alive.
    std::erase_if(items, [](const auto& other) { return other.location == d2d::d2s::item_location::kStored; });
    auto& store = lyra.store;
    store = {};
    store.npc = 0;
    store.npc_id = "charsi";
    store.header = header;
    store.tabs[0].push_back(piece("spl", 95));
    const int plate = store.tabs[0].emplace_back(piece("plt", 125)).id;
    assert(d2d::autopilot::guard_armour_purchase(world, store, 0) == -1);
    lyra.character.merc_items.clear();
    assert(d2d::autopilot::guard_armour_purchase(world, store, 60000) == plate);
    lyra.merc.reset();
    header.merc_dead = true;
    assert(d2d::autopilot::guard_armour_purchase(world, store, 60000) == plate);
    header.merc_seed = 0;
    assert(d2d::autopilot::guard_armour_purchase(world, store, 60000) == -1);
    std::puts("OK: bought when there's none");

    // A person's gift stays on him.
    header.merc_seed = 77;
    header.merc_dead = false;
    world.spawn_merc();
    auto gift = piece("chn", 75, 7);
    gift.location = d2d::d2s::item_location::kEquipped;
    gift.slot = body::kTorso;
    const int gift_id = gift.id;
    lyra.character.merc_items.push_back(std::move(gift));
    bag(piece("spl", 95));
    assert(!arm() && wears(body::kTorso) == gift_id && !d2d::autopilot::outfitted_here(world, lyra));
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_guard_armour: %s\n", error.what());
    return 1;
}
