// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// What the autopilot's gear_score makes of what grows with the hero: so much life, mana, damage or defense a level, a
// percent more life or mana, and a percent more of the element the hero strikes with. A Harlequin Crest and a Stone of
// Jordan counted for little more than their skills. And Grief's damage, for who fights with it.

#include <autopilot.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <level.hpp>
#include <world.hpp>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <initializer_list>
#include <utility>

using namespace d2d::game;

int main() try {
    namespace fs = std::filesystem;
    namespace stat = d2d::d2s;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    d2d::rules::Rng rng(seed);
    auto fresh = new_character(*data, stat::kSorceress, "Lyra", false, true, rng);
    Character character;
    character.name = "Lyra";
    character.character_class = stat::kSorceress;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    character.panel = panel_stats(*data, character.header, character.items, character.stats);
    character.fresh = true;
    character.expansion = true;
    set_map_seed(*data, seed, 0);
    World world(&*data, -1, -1);
    world.enter(std::move(character));
    auto& stats = world.lead().character.stats;
    stats.values[stat::kLevel] = 80;
    stats.values[stat::kMaxLife] = 600 << 8;
    stats.values[stat::kMaxMana] = 400 << 8;
    const auto scored = [&](const char* code, int which, int value) {
        d2d::d2s::Item item;
        item.code = code;
        item.quality = 7;
        item.identified = true;
        item.props.push_back({ .stat = which, .value = value });
        return d2d::autopilot::gear_score(world, item);
    };
    const auto same = [&](int which, int value, int plain, int worth) {
        return std::abs(scored("rin", which, value) - scored("rin", plain, worth)) < 0.01f && scored("rin", plain, worth) > scored("rin", plain, 0) + 1.f; };
    constexpr int kLifePerLevel = 216, kManaPerLevel = 217, kFindPerLevel = 240;           // ItemStatCost.txt, in eighths
    assert(same(kLifePerLevel, 12, stat::kMaxLife, 120) && same(kManaPerLevel, 12, stat::kMaxMana, 120) && same(kFindPerLevel, 10, stat::kMagicFind, 100));
    assert(same(stat::kMaxLifePercent, 10, stat::kMaxLife, 60) && same(stat::kMaxManaPercent, 25, stat::kMaxMana, 100));
    stats.values[stat::kLevel] = 40;
    assert(same(kLifePerLevel, 12, stat::kMaxLife, 60));
    std::puts("OK: life, mana and magic find by the level, and a percent of them");

    // Faster cast by the step, on top of what's worn: a Sorceress's are at 63, 105 and 200. Hit recovery's at 30, 42, 60.
    {
        auto& worn = world.lead().character.items;
        const auto on_top_of = [&](int which, int already, int more) {
            d2d::d2s::Item helm{ .code = "cap", .location = d2d::d2s::item_location::kEquipped, .slot = d2d::d2s::body_location::kHead, .identified = true };
            helm.durability = helm.max_durability = 12;
            helm.props.push_back({ .stat = which, .value = already });
            worn.push_back(std::move(helm));
            const float worth = scored("rin", which, more) - scored("rin", which, 0);
            worn.pop_back();
            return worth;
        };
        assert(on_top_of(stat::kFasterCastRate, 95, 10) > on_top_of(stat::kFasterCastRate, 65, 10) * 4.f);
        assert(on_top_of(stat::kFasterCastRate, 65, 10) > 0.1f && on_top_of(stat::kFasterCastRate, 200, 10) < 0.01f);
        assert(on_top_of(stat::kFasterCastRate, 105, 20) < on_top_of(stat::kFasterCastRate, 85, 20) / 4.f);
        assert(on_top_of(stat::kFasterGetHitRate, 55, 5) > on_top_of(stat::kFasterGetHitRate, 43, 5) * 3.f);
        // The other helm's own go with it: no better for as much.
        d2d::d2s::Item helm{ .code = "cap", .location = d2d::d2s::item_location::kEquipped, .slot = d2d::d2s::body_location::kHead, .identified = true };
        helm.quality = 7;
        helm.durability = helm.max_durability = 12;
        helm.props.push_back({ .stat = stat::kFasterCastRate, .value = 20 });
        worn.push_back(std::move(helm));
        assert(std::abs(d2d::autopilot::gear_score(world, worn.back()) - scored("cap", stat::kFasterCastRate, 20)) < 0.01f);
        worn.pop_back();
        std::puts("OK: faster cast and hit recovery by the step");
    }

    // A weapon's damage and an armor's defense, by the level.
    assert(scored("7gd", stat::kMaxDamagePerLevel, 20) > scored("7gd", stat::kMaxDamagePerLevel, 0) + 1.f);
    assert(scored("7gd", stat::kMaxDamagePercentPerLevel, 16) > scored("7gd", stat::kMaxDamagePercentPerLevel, 0) + 1.f);
    assert(scored("uit", stat::kArmorPerLevel, 30) > scored("uit", stat::kArmorPerLevel, 0) + 1.f);
    std::puts("OK: damage and defense by the level");

    // More fire damage while fire's her best, more cold once Frozen Orb is.
    const auto learn = [&](const char* name) {
        const auto& ids = data->skills.class_ids[stat::kSorceress];
        stats.skills[std::size_t(std::ranges::find(ids, data->skills.by_name.at(name)) - ids.begin())] = 10;
    };
    const auto counts = [&](int which) { return scored("rin", which, 10) > scored("rin", which, 0) + 1.f; };
    learn("Fire Ball");
    assert(counts(stat::kPassiveFireMastery) && counts(stat::kPassiveFirePierce) && !counts(stat::kPassiveColdMastery) && !counts(stat::kPassiveLightningPierce));
    learn("Frozen Orb");
    assert(counts(stat::kPassiveColdMastery) && counts(stat::kPassiveColdPierce) && !counts(stat::kPassiveFireMastery));
    std::puts("OK: a percent of her own element");

    // Grief's damage goes on both ends of the blow; to a Sorceress it's nothing.
    assert(!counts(stat::kNormalDamage));
    world.lead().character.character_class = stat::kBarbarian;
    world.lead().character.header.cls = stat::kBarbarian;
    stats.skills.fill(0);
    assert(same(stat::kNormalDamage, 370, stat::kMinDamage, 740) && same(stat::kNormalDamage, 370, stat::kMaxDamage, 740));
    assert(scored("7wa", stat::kNormalDamage, 370) > scored("7wa", stat::kLightningMaxDamage, 370) + 100.f);
    std::puts("OK: a fighter's flat damage");

    // His weapon's speed and deadly strike multiply its damage: tools/weapon-dps measured Grief far ahead of the rest.
    const auto weapon = [&](const char* code, std::initializer_list<d2d::d2s::ItemProp> props) {
        d2d::d2s::Item item;
        item.code = code;
        item.quality = 2;
        item.identified = true;
        item.props = props;
        return d2d::autopilot::gear_score(world, item);
    };
    using Prop = d2d::d2s::ItemProp;
    const Prop quick{ .stat = stat::kFasterAttackRate, .value = 40 }, deadly{ .stat = stat::kDeadlyStrike, .value = 20 };
    const Prop hard{ .stat = stat::kNormalDamage, .value = 370 }, more{ .stat = stat::kMaxDamagePercent, .value = 380 };
    const float plain = weapon("7wa", {});
    assert(weapon("7wa", { hard, quick }) - weapon("7wa", { hard }) > (weapon("7wa", { quick }) - plain) * 5.f);
    assert(weapon("7wa", { hard, deadly }) - weapon("7wa", { hard }) > (weapon("7wa", { deadly }) - plain) * 5.f);
    assert(weapon("7wa", { hard, quick, deadly }) > weapon("7wa", { more, quick }) * 1.5f && weapon("7wa", { more, quick }) > plain * 3.f);
    // The rate stops at 175: with this much on his gloves more on the weapon adds nothing.
    auto& items = world.lead().character.items;
    d2d::d2s::Item gloves{ .code = "lgl", .location = d2d::d2s::item_location::kEquipped, .slot = d2d::d2s::body_location::kGloves, .identified = true };
    gloves.durability = gloves.max_durability = 12;
    gloves.props.push_back({ .stat = stat::kFasterAttackRate, .value = 400 });
    items.push_back(std::move(gloves));
    assert(std::abs(weapon("7cr", { hard, quick }) - weapon("7cr", { hard })) < 0.01f);
    items.pop_back();
    // Frenzy, a mastery and strength multiply the weapon's own damage, not a wand's lightning (Honor on a flail, 2026-12-28).
    const Prop honor{ .stat = stat::kMaxDamagePercent, .value = 160 }, spark{ .stat = stat::kLightningMaxDamage, .value = 432 };
    const Prop sure{ .stat = stat::kToHit, .value = 200 };
    assert(weapon("bwn", { spark }) > weapon("fla", { honor, deadly, sure }));
    const auto& own = data->skills.class_ids[stat::kBarbarian];
    for (const char* name : { "Frenzy", "Mace Mastery" }) stats.skills[std::size_t(std::ranges::find(own, data->skills.by_name.at(name)) - own.begin())] = 20;
    stats.values[stat::kStr] = 110;
    stats.values[stat::kDex] = 50;
    assert(weapon("fla", { honor, deadly, sure }) > weapon("bwn", { spark }) * 1.15f);
    std::puts("OK: a fighter's weapon by its damage and speed");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_gear_levels: %s\n", error.what());
    return 1;
}
