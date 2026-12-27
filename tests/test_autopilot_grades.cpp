// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <evaluation.hpp>
#include <loot_filter.hpp>

#include <cassert>
#include <cstdio>
#include <exception>
#include <string_view>
#include <vector>

int main() try {
    using namespace d2d::autopilot;
    using namespace d2d::d2s;
    Item item;
    item.location = item_location::kStored;
    item.panel = item_panel::kInventory;
    item.quality = 6;
    item.identified = true;
    // A strong ring must not mask an upgrade for another slot. An unused
    // second slot must not make a downgrade look like an upgrade.
    namespace body = body_location;
    std::vector<Item> outfit(2);
    for (auto& worn : outfit) worn.location = item_location::kEquipped;
    outfit[0].slot = body::kRightRing;
    outfit[0].id = 100;
    item.id = 12;
    const auto score = [](const Item& piece) { return float(piece.id); };
    for (const int slot : { body::kNeck, body::kFeet, body::kGloves, body::kHead }) {
        outfit[1].slot = slot;
        outfit[1].id = 9;
        const auto later = [&](int levels) { return future_upgrade(levels, { slot, 0 }, item, outfit, score); };
        assert(!later(0) && later(1) && later(10) && !later(11));
        outfit[1].id = 10;
        assert(!later(5));
        outfit[1].id = 20;
        assert(!later(5));
        outfit[1].location = item_location::kStored;
        assert(later(5));
        outfit[1].location = item_location::kEquipped;
    }
    outfit[1].slot = body::kLeftRing;
    outfit[1].id = 8;
    assert(future_upgrade(5, { body::kRightRing, body::kLeftRing }, item, outfit, score));
    item.code = "amu";
    const auto add = [&](int stat, int value, int param = 0) { item.props.push_back(ItemProp{ stat, param, value }); };
    const auto check = [&](std::string_view type, float expected) {
        const auto grade = trade_grade(item, type);
        assert(grade && grade->points == expected && grade->valuable() == (expected >= 4.f));
    };
    add(83, 2, 1);
    add(kFasterCastRate, 10);
    add(kStr, 20);
    add(kMaxLife, 39);
    check("amul", 3.5f);
    item.props.back().value = 40;
    check("amul", 4.f);

    item.code = "ci0";
    check("circ", 3.5f);
    item.sockets = 1;
    check("circ", 4.f);
    item.sockets = 2;
    add(kFasterMoveVelocity, 30);
    check("circ", 5.5f);
    item.props[1].value = 20;
    check("circ", 6.f);
    assert(!trade_grade(item, "helm"));
    item.quality = 8;
    assert(!trade_grade(item, "circ"));
    item.quality = 6;
    item.identified = false;
    assert(!trade_grade(item, "circ"));
    item.identified = true;

    item.code = "lbt";
    item.sockets = 0;
    item.props.clear();
    add(kFasterMoveVelocity, 30);
    add(kFireResist, 27);
    add(kColdResist, 30);
    add(kLightningResist, 26);
    check("boot", 3.5f);
    add(kFasterGetHitRate, 10);
    check("boot", 4.5f);
    LootFilter filter;
    filter.stash[std::size_t(RareFamily::boots)] = -1.f;
    assert(!trade_grade(item, "boot", filter));
    item.code = "lgl";
    item.props.clear();
    add(188, 2, 16);
    add(kFasterAttackRate, 20);
    add(kStr, 10);
    add(kLifeDrainMinDamage, 2);
    check("glov", 3.5f);
    add(kManaDrainMinDamage, 3);
    check("glov", 4.5f);

    filter.stash.fill(6.f);
    item.code = "rin";
    item.props = { ItemProp{ kStr, 0, 15 }, ItemProp{ kDex, 0, 11 }, ItemProp{ kFasterCastRate, 0, 10 } };
    const auto ring = trade_grade(item, "ring", filter);
    assert(ring && ring->points == 3.f && ring->valuable());
    filter.skillers = true;
    filter.small_charm_life = 18;
    item.props.clear();
    item.code = "cm1";
    add(kMaxLife, 17);
    assert(!protected_charm(item, filter));
    item.props.back().value = 18;
    assert(protected_charm(item, filter));
    item.code = "cm3";
    add(188, 1, 16);
    assert(protected_charm(item, filter));
    item.identified = false;
    assert(!protected_charm(item, filter));
    std::puts("autopilot grades: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_grades: %s\n", error.what());
    return 1;
}
