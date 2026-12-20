// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: rules
// Paladin companion rules: hire, gear, backpack, pickup, skills, sidecar text.
// Made-up item rows; no game data.

#include <companion/companion.hpp>
#include <d2s_items.hpp>
#include <rules.hpp>
#include <wear.hpp>

#include <cassert>
#include <cstdio>
#include <exception>
#include <string>

int main() try {
    using namespace d2d::rules;
    Tables tables;
    tables.item_info["cap"] = { .width = 2, .height = 2, .type = "helm", .kind = 1 };
    tables.item_info["lea"] = { .width = 2, .height = 3, .type = "tors", .kind = 1 };
    tables.item_info["ssd"] = { .width = 1, .height = 3, .type = "swor", .kind = 2 };
    tables.item_info["buc"] = { .width = 2, .height = 2, .type = "shie", .kind = 1 };
    tables.item_info["rin"] = { .width = 1, .height = 1, .type = "ring", .kind = 0 };
    tables.types["helm"] = { .body = { d2d::d2s::body_location::kHead, 0 } };
    tables.types["tors"] = { .body = { d2d::d2s::body_location::kTorso, 0 } };
    tables.types["swor"] = { .body = { d2d::d2s::body_location::kRightArm, 0 } };
    tables.types["shie"] = { .body = { d2d::d2s::body_location::kLeftArm, 0 } };
    tables.types["ring"] = { .body = { d2d::d2s::body_location::kRightRing, d2d::d2s::body_location::kLeftRing } };

    Companion companion;
    assert(!companion.hired);
    assert(hire_companion(companion, 1));
    assert(companion.hired && !companion.dead && companion.level == 1);
    const auto offer = companion_offer(1);
    assert(offer.id == kPaladinOfferId && offer.name == kPaladinHireName && offer.cost == 0);

    d2d::d2s::Item helm{ .code = "cap", .identified = true };
    assert(companion_wear_slot(tables, helm, companion) == d2d::d2s::body_location::kHead);
    assert(companion_pickup(companion, helm, tables));
    assert(companion.items.size() == 1 && companion.items[0].slot == d2d::d2s::body_location::kHead);

    d2d::d2s::Item armour{ .code = "lea", .identified = true };
    auto held = companion_give(companion, armour, tables, d2d::d2s::body_location::kTorso);
    assert(!held && companion.items.size() == 2);

    d2d::d2s::Item sword{ .code = "ssd", .identified = true };
    assert(companion_pickup(companion, sword, tables));
    d2d::d2s::Item spare{ .code = "cap", .identified = true };
    assert(companion_pickup(companion, spare, tables));   // head taken: backpack
    bool bagged = false;
    for (const auto& item : companion.items)
        if (item.location == d2d::d2s::item_location::kStored) bagged = true;
    assert(bagged);

    auto taken = companion_take_slot(companion, d2d::d2s::body_location::kHead);
    assert(taken && taken->code == "cap");

    companion.skill_points = 2;
    assert(companion_learn(tables, companion, 0));
    assert(companion.skills[0] == 1 && companion.skill_points == 1);
    assert(companion_pin(tables, companion, companion_skill_id(tables, 0), false));
    assert(companion.pinned_skill == kPaladinSkillIds[0]);
    assert(companion_learn(tables, companion, 2));
    assert(companion_pin(tables, companion, companion_skill_id(tables, 2), true));
    assert(companion.pinned_aura == kPaladinSkillIds[2]);

    companion.dead = true;
    companion.life = 0;
    assert(resurrect_companion(companion) && !companion.dead && companion.life == companion.max_life);

    companion_gain_exp(companion, companion_exp_for_level(3));
    assert(companion.level >= 2 && companion.skill_points >= 1);

    const auto text = companion_write(companion);
    const auto back = companion_read(text);
    assert(back && back->hired && back->level == companion.level && back->skill_points == companion.skill_points);
    assert(back->pinned_aura == companion.pinned_aura && back->items.size() == companion.items.size());
    assert(back->skills[0] == companion.skills[0]);

    std::printf("OK: Paladin companion hire, gear, pickup, skills and sidecar text\n");
    return 0;
} catch (const std::exception& error) {
    std::printf("test_companion_rules: %s\n", error.what());
    return 1;
}
