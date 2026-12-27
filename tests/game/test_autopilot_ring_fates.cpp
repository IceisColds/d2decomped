// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Rare rings nobody wears (rare_ring_points): a poor one is sold, unless a hero of the party would wear it a few levels
// on; a good one goes to the leader's stash, a follower's too, and to the shared stash when that's full.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <evaluation.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <item_gen.hpp>
#include <item_text.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <sharing.hpp>
#include <surplus.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

using namespace d2d::game;
using d2d::autopilot::fate_of;
using d2d::autopilot::ItemFate;
using d2d::autopilot::rare_ring_points;
namespace fs = std::filesystem;
namespace body = d2d::d2s::body_location;
namespace panel = d2d::d2s::item_panel;
namespace place = d2d::d2s::item_location;

namespace {

void pack(World& world, World::Player& hero, d2d::d2s::Item item, int where) {
    world.act_as(hero);
    const auto [column, row] = d2d::autopilot::room_in(world, where, item);
    assert(column >= 0);
    item.panel = where;
    item.column = column;
    item.row = row;
    hero.character.items.push_back(std::move(item));
}

bool has(const std::vector<d2d::d2s::Item>& items, int id) { return std::ranges::contains(items, id, &d2d::d2s::Item::id); }

struct Party {
    d2d::autopilot::Brain runner, helper;
    std::uint32_t now = 1000;
    // Till `done` or the visit is over.
    template <typename Done>
    void visit(World& world, Done&& done, int ticks = 3000) {
        for (int tick = 0; tick < ticks && !done(); ++tick) {
            auto decision = runner.tick_party(world);
            std::vector<Order> orders;
            for (auto& command : decision.commands) orders.push_back({ world.lead().id, std::move(command) });
            for (const auto& hero : world.players)
                if (hero->offline_follower) helper.assist(world, *hero, orders);
            world.tick(orders, now + kTickMs, now);
            world.act_as(world.lead());
            now += kTickMs;
        }
    }
};

}  // namespace

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    const auto folder = fs::temp_directory_path() / "d2d_test_autopilot_ring_fates";
    fs::remove_all(folder);
    fs::create_directories(folder);
    const CharacterStore store{ .dir = folder, .tables = &*data->item_tables };
    d2d::rules::Rng rng(seed);
    const auto make = [&](int cls, const char* name) {
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        std::erase_if(character.items, [](const auto& item) { return item.location == place::kStored; });
        character.stats.values[d2d::d2s::kLevel] = 30;
        character.stats.values[d2d::d2s::kGold] = 5000;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    set_map_seed(*data, seed, 0);
    const auto* camp = data->level(d2d::rules::level_ids::kRogueEncampment);
    assert(camp);
    const auto begin = [&](World& world, const char* name) {
        world.characters = &store;
        world.enter(make(d2d::d2s::kSorceress, name));
        world.lead().autopiloted = true;
        world.arrive(camp, camp->start.first, camp->start.second, "Rogue Encampment");
    };
    int next_id = 90000;
    // The first rare ring rolled that `suits`.
    const auto roll = [&](auto&& suits) {
        for (int tries = 0; tries < 200000; ++tries) {
            auto unit = rng;
            auto ring = d2d::rules::generate_item(data->rules, "rin", 60, 6, rng, &unit);
            ring.identified = true;
            ring.location = place::kStored;
            ring.panel = panel::kInventory;
            if (ring.quality != 6 || !suits(ring)) continue;
            ring.id = ++next_id;
            return ring;
        }
        std::abort();
    };
    const auto wear = [&](World::Player& hero, int skills) {
        for (const int slot : { body::kRightRing, body::kLeftRing }) {
            std::erase_if(hero.character.items, [&](const auto& item) { return item.location == place::kEquipped && item.slot == slot; });
            d2d::d2s::Item ring;
            ring.id = ++next_id;
            ring.code = "rin";
            ring.quality = 7;
            ring.identified = true;
            ring.location = place::kEquipped;
            ring.slot = slot;
            ring.props = { { .stat = d2d::d2s::kAllSkills, .value = skills } };
            hero.character.items.push_back(ring);
        }
    };

    World world(&*data, -1, -1);
    begin(world, "Leader");
    auto& lead = world.lead();
    world.act_as(lead);
    const auto needs = [&](const d2d::d2s::Item& ring) { return required_level(*data, ring, lead.character.header.cls); };

    // Poor, and for level 34 to 40: kept for a leader of 30 who'd be better off with it then, not once her rings beat it.
    const auto later = roll([&](const auto& ring) { return rare_ring_points(ring) < 3.f && needs(ring) > 33 && needs(ring) <= 40 && d2d::autopilot::gear_score(world, ring) > 30.f; });
    pack(world, lead, later, panel::kInventory);
    const auto fate = [&](int id) { return fate_of(world, *std::ranges::find(lead.character.items, id, &d2d::d2s::Item::id)); };
    assert(fate(later.id) == ItemFate::stash);
    auto& level = lead.character.stats.values[d2d::d2s::kLevel];
    level = needs(later) - 11;
    assert(fate(later.id) == ItemFate::sell);
    level = 30;
    wear(lead, 9);
    assert(fate(later.id) == ItemFate::sell);
    std::erase_if(lead.character.items, [&](const auto& item) { return item.id == later.id; });
    std::puts("OK: a poor ring's sold but for who grows into it");

    // Strong rings must not mask a future upgrade for a different slot.
    const auto spare = [&](const char* code) {
        d2d::d2s::Item piece;
        piece.id = ++next_id;
        piece.code = code;
        piece.quality = 6;
        piece.identified = true;
        piece.location = place::kStored;
        piece.panel = panel::kInventory;
        piece.props.push_back(d2d::d2s::ItemProp{ d2d::d2s::kMaxLife, 0, 35 });
        piece.props.push_back(d2d::d2s::ItemProp{ d2d::d2s::kLevelRequirement, 0, 40 - needs(piece) });
        return piece;
    };
    for (const char* code : { "amu", "lbt", "lgl", "ci0" }) {
        auto piece = spare(code);
        const auto grade = d2d::autopilot::grade_of(data->rules, piece);
        assert(grade && !grade->valuable() && needs(piece) == 40);
        level = 29;
        assert(fate_of(world, piece) == ItemFate::sell);
        level = 30;
        assert(fate_of(world, piece) == ItemFate::stash);
        piece.panel = panel::kStash;
        assert(fate_of(world, piece) == ItemFate::stash);
    }

    // A follower's good one, no use to either.
    auto& follower = world.join(make(d2d::d2s::kNecromancer, "Second"));
    follower.offline_follower = true;
    wear(follower, 9);
    // Only the follower is within ten levels. The leader must still accept the spare.
    level = 29;
    const auto boots = spare("lbt");
    pack(world, follower, boots, panel::kInventory);
    world.act_as(lead);
    const bool shared_boots = d2d::autopilot::share_gear(world);
    assert(shared_boots && !has(follower.character.items, boots.id) && has(lead.character.items, boots.id));
    assert(fate(boots.id) == ItemFate::stash);
    std::erase_if(lead.character.items, [&](const auto& item) { return item.id == boots.id; });
    level = 30;
    const auto good = roll([](const auto& ring) { return rare_ring_points(ring) >= 3.f; });
    pack(world, follower, good, panel::kInventory);
    world.act_as(lead);
    Party party;
    party.runner.set_enabled(true);
    const auto stashed = [&] { return std::ranges::any_of(lead.character.items, [&](const auto& item) { return item.id == good.id && item.panel == panel::kStash; }); };
    party.visit(world, stashed);
    assert(stashed() && !has(follower.character.items, good.id));
    std::puts("OK: a follower's good one in the leader's stash");

    // Her stash full: in the bags without the shared one, in there with it.
    d2d::d2s::Item key;
    key.code = "key";
    key.quality = 2;
    key.identified = true;
    key.location = place::kStored;
    for (key.id = ++next_id; d2d::autopilot::room_in(world, panel::kStash, key).first >= 0; key.id = ++next_id) pack(world, lead, key, panel::kStash);
    const auto another = roll([](const auto& ring) { return rare_ring_points(ring) >= 3.f; });
    pack(world, lead, another, panel::kInventory);
    assert(fate(another.id) == ItemFate::keep);
    // Boots take four cells of the bags: with no place for them they aren't carried about.
    auto bulky = spare("lbt");
    level = 30;
    assert(fate_of(world, bulky) != ItemFate::keep);
    std::puts("OK: no boots carried about for want of a place");
    const auto why = world.open_stash();
    assert(why.empty());
    assert(fate(another.id) == ItemFate::stash);
    party.runner = {};
    party.runner.set_enabled(true);
    const auto shared = [&] { return std::ranges::any_of(world.shared_stash->tabs, [&](const auto& tab) { return tab.name == d2d::autopilot::kSurplusTab && has(tab.items, another.id); }); };
    party.visit(world, shared);
    assert(shared() && !has(lead.character.items, another.id));
    std::puts("OK: her stash full, in the shared one");
    world.close_stash();
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_ring_fates: %s\n", error.what());
    return 1;
}
