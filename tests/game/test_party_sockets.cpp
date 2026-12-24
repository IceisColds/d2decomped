// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Spare runes go into the empty sockets of what the offline party wears (fill_socket: d2d's own): the resistance the
// hero has least of first, from anyone's bags, from Nightmare on. A runeword's runes and a player's own stay.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <runewords.hpp>
#include <sockets.hpp>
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

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    // The Barbarian's bags after the party's chores, in this difficulty, the leader played by a person or not.
    const auto fill = [&](int difficulty, bool by_hand) {
        d2d::rules::Rng rng(seed);
        const auto make = [&](int cls, const char* name) {
            auto fresh = new_character(*data, cls, name, false, true, rng);
            Character character;
            character.name = name;
            character.character_class = cls;
            character.header = std::move(fresh.header);
            character.header.difficulty = {};
            character.header.difficulty[std::size_t(difficulty)] = 0x80;
            character.stats = fresh.stats;
            character.stats.values[d2d::d2s::kLevel] = 50;
            character.stats.values[d2d::d2s::kStr] = 100;
            character.panel = panel_stats(*data, character.header, character.items, character.stats);
            character.fresh = true;
            character.expansion = true;
            return character;
        };
        set_map_seed(*data, seed, difficulty);
        World world(&*data, -1, -1);
        world.enter(make(d2d::d2s::kSorceress, "Leader"));
        auto& barbarian = world.join(make(d2d::d2s::kBarbarian, "Fighter"));
        barbarian.offline_follower = true;
        auto& lead = world.lead();
        lead.autopiloted = !by_hand;
        const auto* camp = data->level(d2d::rules::level_ids::kRogueEncampment);
        assert(camp);
        world.arrive(camp, camp->start.first, camp->start.second, "Rogue Encampment");
        int next_id = 9000;
        const auto give = [&](World::Player& hero, const char* code, int sockets, int slot) {
            d2d::d2s::Item item;
            item.id = ++next_id;
            item.code = code;
            item.quality = 2;
            item.identified = true;
            item.ilvl = 40;
            item.sockets = sockets;
            item.socketed = sockets > 0;
            if (sockets > 0) item.durability = item.max_durability = 40;
            if (slot > 0) {
                item.location = d2d::d2s::item_location::kEquipped;
                item.slot = slot;
            } else {
                item.location = d2d::d2s::item_location::kStored;
                item.panel = d2d::d2s::item_panel::kInventory;
                world.act_as(hero);
                const auto [column, row] = d2d::autopilot::room_in(world, d2d::d2s::item_panel::kInventory, item);
                assert(column >= 0);
                item.column = column;
                item.row = row;
            }
            hero.character.items.push_back(std::move(item));
            return next_id;
        };
        lead.character.items.clear();
        barbarian.character.items.clear();
        const int armor = give(barbarian, "brs", 3, d2d::d2s::body_location::kTorso);
        // More than any runeword of theirs wants, but for the one Tal.
        for (const char* rune : { "r08", "r08", "r08", "r08", "r09", "r09", "r09", "r09", "r10", "r10" }) give(lead, rune, 0, 0);
        give(barbarian, "r07", 0, 0);
        std::uint32_t now = 1000;
        for (int turn = 0; turn < 8; ++turn, now += kTickMs) {
            world.act_as(barbarian);
            std::vector<Order> given;
            for (auto& order : d2d::autopilot::fill_socket(world)) given.push_back({ barbarian.id, std::move(order) });
            world.act_as(lead);
            if (given.empty()) break;
            world.tick(given, now + kTickMs, now);
        }
        const auto worn = std::ranges::find(barbarian.character.items, armor, &d2d::d2s::Item::id);
        assert(worn != barbarian.character.items.end());
        std::vector<std::string> set;
        for (const auto& filler : worn->socketed_items) set.push_back(filler.code);
        std::ranges::sort(set);
        std::printf("difficulty %d by hand %d:", difficulty, int(by_hand));
        for (const auto& code : set) std::printf(" %s", code.c_str());
        std::printf(", %d items left with the leader\n", int(lead.character.items.size()));
        assert(std::ranges::contains(barbarian.character.items, "r07", &d2d::d2s::Item::code));      // a Stealth's
        return set;
    };
    assert((fill(1, false) == std::vector<std::string>{ "r08", "r09", "r10" }));      // one of each, not three of one
    assert(fill(0, false).empty());
    assert(fill(1, true).empty());
    std::puts("OK: spare runes fill the party's empty sockets");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_sockets: %s\n", error.what());
    return 1;
}
