// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: game
// Whoever makes a kill in a party, its drops roll with that hero's own magic find (FUN_005585d0 on the killer, or on
// its owner, FUN_0058f0d0) and nobody else's: a blow, a missile, a trap, a summon, a corpse blown up, a burn, poison,
// thorns and a mercenary, each by a follower with another hero after them. Needs the game data.

#include <ai.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <protocol.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace d2d::game;
using namespace d2d::d2s;

int main() try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int kSeed = 4660, kThorns = 78;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, kSeed);
    assert(data);
    if (!data->patched) return D2D_TEST_SKIPPED;
    set_map_seed(*data, kSeed, 0);
    Level open = *data->level(d2d::rules::level_ids::kBloodMoor);
    std::ranges::fill(open.walk, std::uint16_t(0));
    open.warps.clear();
    d2d::rules::Rng rng(kSeed);
    const auto skill = [&](std::string_view name) { return data->skills.by_name.at(std::string(name)); };
    const auto make = [&](int cls, const char* name, std::initializer_list<std::string_view> learned) {
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.header.merc_seed = 77;
        character.header.merc_type = 0;                          // Act 1's rogue
        character.stats = fresh.stats;
        character.stats.values[kLevel] = 40;
        character.stats.values[kDex] = 400;                      // so that blows land
        character.items = std::move(fresh.items);
        const auto& ids = data->skills.class_ids[std::size_t(cls)];
        for (const auto known : learned) character.stats.skills[std::size_t(std::ranges::find(ids, skill(known)) - ids.begin())] = 10;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    // A kill always leaves a piece of gear, no better than its killer's finds make it.
    data->monsters.types[std::size_t(data->monsters.by_id.at("goatman2"))].diff[0].treasure_class = "Act 1 Equip A";
    World world(&*data, -1, -1);
    world.enter(make(kSorceress, "Lyra", { "Fire Ball", "Fire Wall", "Hydra" }));
    world.join(make(kPaladin, "Galen", { "Blessed Hammer" })).offline_follower = true;
    world.join(make(kNecromancer, "Nox", { "Bone Spear", "Poison Nova", "Raise Skeleton", "Corpse Explosion" })).offline_follower = true;
    world.join(make(kAssassin, "Vex", { "Wake of Fire Sentry", "Lightning Sentry" })).offline_follower = true;
    world.join(make(kDruid, "Rowan", { "Eruption", "Tornado", "Summon Grizzly" })).offline_follower = true;
    world.join(make(kBarbarian, "Rurik", { "Bash", "War Cry" })).offline_follower = true;
    world.join(make(kAmazon, "Kira", { "Lightning Fury", "Jab" })).offline_follower = true;
    for (const auto& member : world.players) member->party = 1;
    world.act_as(world.lead());
    world.level = &open;
    world.fight.enter(&open);
    auto& fight = world.fight;
    std::uint32_t now = 3000 * kTickMs;
    const auto place = [](World::Player& who, float spot_x, float spot_y) {
        who.player.x = who.target_x = who.player.goal_x = spot_x;
        who.player.y = who.target_y = who.player.goal_y = spot_y;
        who.player.walking = false;
        who.player.path.clear();
    };
    // A cap of `finds` percent magic find, and thorns, on the hero.
    const auto wear = [&](World::Player& who, int finds, int thorns) {
        std::erase_if(who.character.items, [](const Item& item) { return item.code == "cap"; });
        Item cap;
        cap.code = "cap";
        cap.location = item_location::kEquipped;
        cap.slot = 1;
        cap.max_durability = cap.durability = 50;
        cap.identified = true;
        if (finds) cap.props.push_back({ .stat = kMagicFind, .value = finds });
        if (thorns) cap.props.push_back({ .stat = kThorns, .value = thorns });
        who.character.items.push_back(std::move(cap));
        who.character.panel = panel_stats(*data, who.character.header, who.character.items, who.character.stats);
    };
    enum class Way { blow, spot, corpse, summon, thorns, mercenary };
    struct Haul { int gear = 0, magic = 0, kills = 0; };
    // What the hero's kills one by one leave of weapons and armour, everyone else standing far off.
    const auto haul = [&](World::Player& hero, std::string_view name, Way way) {
        Haul total;
        for (int round = 0; round < 40 && total.gear < 20; ++round) {
            for (std::size_t each = 0; each < world.players.size(); ++each) {
                auto& member = *world.players[each];
                place(member, 60.5f + float(each), 60.5f);
                member.pets.clear();
                member.merc.reset();
                member.character.stats.values[kMaxLife] = member.character.stats.values[kLife] = 900 << 8;
                member.character.stats.values[kMaxMana] = member.character.stats.values[kMana] = 900 << 8;
            }
            place(hero, 40.5f, 40.5f);
            fight.monsters.clear();
            fight.missiles.clear();
            world.loot.ground.clear();
            const auto put = [&](int id, float spot_x, int life) {
                auto foe = make_monster(*data, data->monsters.by_id.at("goatman2"), spot_x, 40.5f, rng, 0);
                foe.id = id;
                foe.hit_points = life;
                foe.stats.hit_points = 1000;
                foe.stats.regen = 0;
                if (way != Way::thorns) foe.stun_until = foe.stunned_until = now + 1000000;
                fight.monsters.push_back(std::move(foe));
            };
            if (way == Way::corpse) {
                put(900001, 41.9f, 0);
                fight.monsters.back().mode = "DD";
                fight.monsters.back().no_drop = true;
            }
            put(900000, way == Way::mercenary ? 43.5f : 41.6f, 1);
            if (way == Way::summon) {
                world.act_as(hero);
                const auto& row = *data->skills.get(skill(name));
                fight.summon_one(row, data->monsters.row(row.summon), 10, fight.calc_env(), 41.1f, 41.1f, now);
                world.act_as(world.lead());
            }
            if (way == Way::mercenary) { world.act_as(hero); world.spawn_merc(); world.act_as(world.lead()); }
            const bool casts = way == Way::blow || way == Way::spot || way == Way::corpse;
            const auto dead = [&] { return std::ranges::none_of(fight.monsters, [](const Monster& monster) { return monster.id == 900000 && monster.alive(); }); };
            for (int frame = 0; frame < 400 && !dead(); ++frame) {
                std::vector<Order> orders;
                if (casts && frame % 40 == 0)
                    orders.push_back({ hero.id, cmd::UseSkill{ name.empty() ? 0 : skill(name), way == Way::corpse ? 41.9f : 41.6f, 40.5f, way == Way::corpse ? 900001 : way == Way::blow ? 900000 : -1, true } });
                now += kTickMs;
                world.tick(orders, now, now - kTickMs);
                std::erase_if(fight.monsters, [](const Monster& monster) { return monster.id < 900000; });
            }
            if (!dead()) continue;
            ++total.kills;
            for (const auto& ground : world.loot.ground) {
                const auto* info = d2d::rules::info_of(data->rules, ground.item);
                if (ground.item.code == "gld" || !info || info->kind == 0) continue;
                ++total.gear;
                total.magic += ground.item.quality >= 4 ? 1 : 0;
            }
        }
        return total;
    };
    struct Case { std::size_t hero; std::string_view name; Way way; };
    const std::vector<Case> cases{
        { 0, "Fire Ball", Way::spot }, { 0, "Fire Wall", Way::spot }, { 0, "Hydra", Way::spot },
        { 1, "", Way::blow }, { 1, "Blessed Hammer", Way::spot },
        { 2, "Bone Spear", Way::spot }, { 2, "Poison Nova", Way::spot }, { 2, "Raise Skeleton", Way::summon }, { 2, "Corpse Explosion", Way::corpse },
        { 3, "Wake of Fire Sentry", Way::spot }, { 3, "Lightning Sentry", Way::spot },
        { 4, "Eruption", Way::spot }, { 4, "Tornado", Way::spot }, { 4, "Summon Grizzly", Way::summon },
        { 5, "Bash", Way::blow }, { 5, "War Cry", Way::spot }, { 5, "thorns", Way::thorns },
        { 6, "Lightning Fury", Way::spot }, { 6, "Jab", Way::blow }, { 6, "mercenary", Way::mercenary },
    };
    constexpr int kAll = 1000000;                                 // about two pieces in three magic; one in twenty without
    int wrong = 0;
    for (const auto& one : cases) {
        auto& hero = *world.players[one.hero];
        const int thorns = one.way == Way::thorns ? 5000 : 0;
        for (const auto& member : world.players) wear(*member, member.get() == &hero ? kAll : 0, member.get() == &hero ? thorns : 0);
        const auto own = haul(hero, one.name, one.way);
        for (const auto& member : world.players) wear(*member, member.get() == &hero ? 0 : kAll, member.get() == &hero ? thorns : 0);
        const auto others = haul(hero, one.name, one.way);
        const bool right = own.gear >= 10 && own.magic * 3 > own.gear && others.gear >= 10 && others.magic * 4 < others.gear;
        wrong += right ? 0 : 1;
        std::printf("%-6s %-20s own finds: %d of %d magic (%d kills); the others' alone: %d of %d (%d kills)%s\n", hero.character.name.c_str(), std::string(one.name).c_str(), own.magic, own.gear,
                    own.kills, others.magic, others.gear, others.kills, right ? "" : "   WRONG");
        std::fflush(stdout);
    }
    assert(wrong == 0);
    std::printf("test_party_magic_find: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_magic_find: %s\n", error.what());
    return 1;
}
