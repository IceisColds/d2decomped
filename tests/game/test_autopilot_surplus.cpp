// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// With the shared stash open the autopilot's leader puts the uniques, sets and elite bases nobody wears in tabs of its
// own there, more tabs as they fill, and a rune its full stash has no place for on the rune's pile; what somebody grows
// into comes back. A person's tabs are left alone. Without it the leader's own stash is all there is, as before.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <runewords.hpp>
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
namespace fs = std::filesystem;
namespace panel = d2d::d2s::item_panel;
namespace place = d2d::d2s::item_location;

namespace {

int next_id = 90000;

d2d::d2s::Item find(const GameData& data, const std::string& code, int quality, int unique_id = -1) {
    d2d::d2s::Item item;
    item.id = ++next_id;
    item.uid = std::uint32_t(item.id);
    item.code = code;
    item.quality = quality;
    item.identified = true;
    item.ilvl = 80;
    item.location = place::kStored;
    item.panel = panel::kInventory;
    item.durability = item.max_durability = 20;
    if (quality == 7) item.unique_id = unique_id;
    item.defense = data.rules.item_base.at(code).maxac;
    return item;
}

void pack(World& world, World::Player& hero, d2d::d2s::Item item, int where) {
    world.act_as(hero);
    const auto [column, row] = d2d::autopilot::room_in(world, where, item);
    assert(column >= 0);
    item.panel = where;
    item.column = column;
    item.row = row;
    hero.character.items.push_back(std::move(item));
}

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

std::ptrdiff_t held(const std::vector<d2d::d2s::Item>& items, const std::string& code) { return std::ranges::count(items, code, &d2d::d2s::Item::code); }

}  // namespace

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    const auto folder = fs::temp_directory_path() / "d2d_test_autopilot_surplus";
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
        character.stats.values[d2d::d2s::kLevel] = 30;
        character.stats.values[d2d::d2s::kGold] = 5000;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    const auto cap_row = int(std::ranges::find(data->rules.uniques, std::string("Harlequin Crest"), &d2d::rules::Special::index) - data->rules.uniques.begin());
    const auto shako = [&] {
        auto cap = find(*data, "uap", 7, cap_row);
        cap.props = { { .stat = d2d::d2s::kAllSkills, .value = 2 }, { .stat = d2d::d2s::kMaxLife, .value = 100 } };
        return cap;
    };
    set_map_seed(*data, seed, 0);
    const auto* camp = data->level(d2d::rules::level_ids::kRogueEncampment);
    assert(camp);
    const auto begin = [&](World& world) {
        world.characters = &store;
        world.enter(make(d2d::d2s::kSorceress, "Leader"));
        world.lead().autopiloted = true;
        world.arrive(camp, camp->start.first, camp->start.second, "Rogue Encampment");
    };

    {   // Off: into the leader's own stash.
        World world(&*data, -1, -1);
        begin(world);
        pack(world, world.lead(), shako(), panel::kInventory);
        Party party;
        party.runner.set_enabled(true);
        const auto stashed = [&] { return std::ranges::any_of(world.lead().character.items, [](const auto& item) { return item.code == "uap" && item.panel == panel::kStash; }); };
        party.visit(world, stashed);
        assert(stashed() && !d2d::autopilot::shares_out(world));
        std::puts("OK: off, the leader's own stash");

        // Grown up to it, she puts it on.
        auto& stats = world.lead().character.stats.values;
        stats[d2d::d2s::kLevel] = 70;
        stats[d2d::d2s::kStr] = 100;
        party.runner = {};
        party.runner.set_enabled(true);
        const auto worn = [&] { return std::ranges::any_of(world.lead().character.items, [](const auto& item) { return item.code == "uap" && item.location == place::kEquipped; }); };
        party.visit(world, worn);
        assert(worn());
        std::puts("OK: worn once she can");

        // A helm that steals life stays in the stash till her mercenary has the level for it.
        const auto crest_row = int(std::ranges::find(data->rules.sets, std::string("Tal Rasha's Horadric Crest"), &d2d::rules::Special::index) - data->rules.sets.begin());
        auto crest = find(*data, "xsk", 5);
        crest.set_id = crest_row;
        crest.props = { { .stat = d2d::d2s::kLifeDrainMinDamage, .value = 10 } };
        auto& hero = world.lead();
        const auto guard = std::ranges::find_if(data->rules.hirelings, [](const auto& row) { return row.version >= 100 && row.cls == 338 && row.difficulty == 2; });
        assert(guard != data->rules.hirelings.end());
        auto& header = hero.character.header;
        const auto at_level = [&](std::uint32_t level) {
            header.merc_exp = (level + 1) * std::uint32_t(guard->exp_per_level) * level * level;
            hero.merc.reset();
            world.spawn_merc();
            assert(hero.merc && hero.merc_st.level == int(level));
        };
        header.merc_seed = 77;
        header.merc_type = std::uint16_t(guard->id);
        pack(world, hero, crest, panel::kStash);
        const auto his = [&] { return std::ranges::contains(hero.character.merc_items, std::string("xsk"), &d2d::d2s::Item::code); };
        // In town again for each: she goes on with the story once her chores are done.
        for (const std::uint32_t level : { 60U, 68U }) {
            world.arrive(camp, camp->start.first, camp->start.second, "Rogue Encampment");
            at_level(level);
            party.runner = {};
            party.runner.set_enabled(true);
            party.visit(world, his);
            std::printf("level %d: crest worn %d, still stashed %d\n", hero.merc_st.level, int(his()), int(std::ranges::any_of(hero.character.items, [](const auto& item) { return item.code == "xsk" && item.panel == panel::kStash; })));
            std::fflush(stdout);
            assert(his() == (level == 68U));
        }
        std::puts("OK: the mercenary's helm comes out of the stash once he can wear it");

        // A Vampire Gaze, which steals less and takes a fifth off a blow, goes in its place only with his resistances full.
        const auto gaze_row = int(std::ranges::find(data->rules.uniques, std::string("Vampiregaze"), &d2d::rules::Special::index) - data->rules.uniques.begin());
        auto gaze = find(*data, "xh9", 7, gaze_row);
        gaze.props = { { .stat = d2d::d2s::kLifeDrainMinDamage, .value = 8 }, { .stat = d2d::d2s::kDamageResist, .value = 20 } };
        pack(world, hero, gaze, panel::kStash);
        const auto gazes = [&] { return std::ranges::contains(hero.character.merc_items, std::string("xh9"), &d2d::d2s::Item::code); };
        for (const int resist : { 40, 80 }) {
            world.arrive(camp, camp->start.first, camp->start.second, "Rogue Encampment");
            at_level(68);
            hero.merc_st.resist = resist;
            party.runner = {};
            party.runner.set_enabled(true);
            party.visit(world, gazes);
            assert(gazes() == (resist == 80));
        }
        std::puts("OK: a Vampire Gaze once his resistances are full");
    }

    World world(&*data, -1, -1);
    begin(world);
    const auto why = world.open_stash();
    assert(why.empty() && d2d::autopilot::shares_out(world));
    auto& stash = *world.shared_stash;
    stash.tabs.front().name = "Mine";
    auto& lead = world.lead();
    // The leader's stash full of keys; a unique, two archon plates and a rune in the bags, and a Tal for her Stealth.
    for (auto key = find(*data, "key", 2); d2d::autopilot::room_in(world, panel::kStash, key).first >= 0; key = find(*data, "key", 2)) pack(world, lead, key, panel::kStash);
    const auto bagged = [&](const d2d::d2s::Item& item) { return item.location == place::kStored && item.panel == panel::kInventory && (item.code == "uap" || item.code == "utp" || item.code == "r20"); };
    std::erase_if(lead.character.items, [](const auto& item) { return item.location == place::kStored && item.panel == panel::kInventory; });
    pack(world, lead, shako(), panel::kInventory);
    pack(world, lead, find(*data, "utp", 2), panel::kInventory);
    pack(world, lead, find(*data, "utp", 2), panel::kInventory);
    pack(world, lead, find(*data, "r20", 2), panel::kInventory);
    pack(world, lead, find(*data, "r07", 2), panel::kInventory);
    world.act_as(lead);
    assert(d2d::autopilot::rune_kept(world, "r07") && d2d::autopilot::fate_of(world, lead.character.items.back()) == d2d::autopilot::ItemFate::keep);
    Party party;
    party.runner.set_enabled(true);
    party.visit(world, [&] { return std::ranges::none_of(lead.character.items, bagged); });
    assert(std::ranges::none_of(lead.character.items, bagged));
    assert(stash.tabs.size() == 2 && stash.tabs[0].items.empty() && stash.tabs[1].name == d2d::autopilot::kSurplusTab);
    assert(held(stash.tabs[1].items, "uap") == 1 && held(stash.tabs[1].items, "utp") == 2 && stash.materials["r20"].size() == 1);
    assert(held(lead.character.items, "r07") == 1 && stash.materials["r07"].empty());
    std::puts("OK: on, a tab of its own and the rune's pile");

    // Eight plates to a tab at most: more tabs as they come.
    for (int plate = 0; plate < 12; ++plate) {
        std::erase_if(lead.character.items, bagged);
        const auto item = find(*data, "utp", 2);
        pack(world, lead, item, panel::kInventory);
        world.act_as(lead);
        assert(d2d::autopilot::fate_of(world, lead.character.items.back()) == d2d::autopilot::ItemFate::stash);
        for (const auto& order : d2d::autopilot::send_surplus(world, lead.character.items.back())) world.apply(order, party.now);
        assert(!std::ranges::contains(lead.character.items, item.id, &d2d::d2s::Item::id));
    }
    std::ptrdiff_t plates = 0;
    for (const auto& tab : stash.tabs) plates += held(tab.items, "utp");
    std::printf("%d plates in %d tabs\n", int(plates), int(stash.tabs.size()));
    assert(plates == 14 && stash.tabs.size() > 2 && stash.tabs[0].items.empty());

    // Saved, read back, and whoever grows into the cap gets it; one in a person's tab stays.
    stash.tabs[0].items.push_back(shako());
    stash.tabs[0].items.back().panel = panel::kStash;
    world.act_as(lead);
    assert(world.save().empty());
    world.close_stash();
    const auto again = world.open_stash();
    assert(again.empty());
    auto& follower = world.join(make(d2d::d2s::kNecromancer, "Second"));
    follower.offline_follower = true;
    follower.character.stats.values[d2d::d2s::kLevel] = 70;
    follower.character.stats.values[d2d::d2s::kStr] = 100;
    auto club = find(*data, "clb", 7);
    club.props.clear();
    const int club_id = club.id;
    pack(world, follower, club, panel::kInventory);
    world.act_as(lead);
    party.runner = {};
    party.runner.set_enabled(true);
    const auto wears = [&] { return std::ranges::any_of(follower.character.items, [](const auto& item) { return item.code == "uap" && item.location == place::kEquipped; }); };
    auto& reopened = *world.shared_stash;
    const auto put_by = [&] { return std::ranges::any_of(reopened.tabs, [&](const auto& tab) { return std::ranges::contains(tab.items, club_id, &d2d::d2s::Item::id); }); };
    party.visit(world, [&] { return wears() && put_by(); });
    assert(wears() && put_by());
    assert(held(reopened.tabs[0].items, "uap") == 1 && held(reopened.tabs[1].items, "uap") == 0 && held(lead.character.items, "uap") == 0);
    std::puts("OK: saved, and back to who has grown into it");
    world.close_stash();
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_surplus: %s\n", error.what());
    return 1;
}
