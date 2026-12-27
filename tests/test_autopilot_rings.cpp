// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
#include <autopilot.hpp>
#include <d2s_items.hpp>

#include <cassert>
#include <cstdio>
#include <exception>
#include <utility>

int main() try {
    using namespace d2d::autopilot;
    using namespace d2d::d2s;
    Item ring;
    ring.code = "rin";
    ring.quality = 6;
    ring.location = item_location::kStored;
    ring.panel = item_panel::kInventory;
    ring.identified = true;
    ring.props = { ItemProp{ kFasterCastRate, 0, 10 }, ItemProp{ kToHit, 0, 120 }, ItemProp{ kStr, 0, 15 },
                   ItemProp{ kMaxLife, 0, 20 }, ItemProp{ kColdResist, 0, 18 }, ItemProp{ kLightningResist, 0, 27 } };
    assert(rare_ring_points(ring) == 5.f);
    ring.props.pop_back();
    assert(rare_ring_points(ring) == 4.f);
    assert(spare_ring_fate(ring) == ItemFate::stash);
    ring.props.pop_back();
    assert(rare_ring_points(ring) == 3.5f);
    ring.props.pop_back();
    assert(rare_ring_points(ring) == 3.f);
    assert(spare_ring_fate(ring) == ItemFate::stash);
    ring.props.back().value = 12;
    assert(rare_ring_points(ring) == 2.5f);
    assert(spare_ring_fate(ring) == ItemFate::sell);

    ring.identified = false;
    assert(!spare_ring_fate(ring));
    ring.identified = true;
    ring.panel = item_panel::kStash;
    assert(!spare_ring_fate(ring));
    ring.panel = item_panel::kInventory;
    ring.location = item_location::kEquipped;
    assert(!spare_ring_fate(ring));
    ring.location = item_location::kStored;
    ring.code = "amu";
    assert(!spare_ring_fate(ring));
    ring.code = "rin";
    ring.quality = 7;
    assert(!spare_ring_fate(ring));
    ring.quality = 6;

    ring.props = { ItemProp{ kMagicFind, 0, 10 }, ItemProp{ kMagicFind, 0, 10 } };
    for (const int quality : { 4, 5, 6, 7, 8 }) {
        ring.quality = quality;
        assert(magic_find_ring(ring));
        assert(spare_ring_fate(ring) == ItemFate::stash);
    }
    ring.quality = 4;
    ring.props.back().value = 9;
    assert(!magic_find_ring(ring) && !spare_ring_fate(ring));
    ring.props.back().value = 10;
    ring.identified = false;
    assert(!magic_find_ring(ring));
    ring.identified = true;
    ring.quality = 6;

    const auto check = [&](int stat, int half, int full) {
        ring.props = { ItemProp{ stat, 0, half - 1 } };
        assert(rare_ring_points(ring) == 0.f);
        ring.props.front().value = half;
        assert(rare_ring_points(ring) == 0.5f);
        ring.props.front().value = full - 1;
        assert(rare_ring_points(ring) == 0.5f);
        ring.props.front().value = full;
        assert(rare_ring_points(ring) == 1.f);
    };
    check(kStr, 7, 13);
    check(kDex, 5, 11);
    check(kMaxLife, 13, 27);
    check(kMaxMana, 31, 61);
    check(kToHit, 80, 100);
    check(kHitPointRegeneration, 4, 7);
    check(kMinDamage, 3, 6);
    check(kFireResist, 11, 21);
    check(kColdResist, 11, 21);
    check(kLightningResist, 11, 21);

    // Magic find: a point at most, but nearly all a ring can have is worth keeping by itself.
    for (const auto& [find, points] : { std::pair{ 7, 0.f }, std::pair{ 8, 0.5f }, std::pair{ 14, 0.5f }, std::pair{ 15, 1.f }, std::pair{ 25, 1.f } }) {
        ring.props = { ItemProp{ kMagicFind, 0, find } };
        assert(rare_ring_points(ring) == points);
        assert(spare_ring_fate(ring) == (find >= 20 ? ItemFate::stash : ItemFate::sell));
    }
    ring.props.front().value = 19;
    assert(spare_ring_fate(ring) == ItemFate::sell);
    ring.props.front().value = 20;
    assert(spare_ring_fate(ring) == ItemFate::stash);

    ring.props = { ItemProp{ kFireResist, 0, 4 }, ItemProp{ kLightningResist, 0, 4 },
                   ItemProp{ kColdResist, 0, 4 }, ItemProp{ kPoisonResist, 0, 4 } };
    assert(rare_ring_points(ring) == 0.5f);
    for (auto& prop : ring.props) prop.value = 11;
    assert(rare_ring_points(ring) == 1.f);
    ring.props.front().value += 11;
    ring.props.push_back(ItemProp{ kPoisonResist, 0, 20 });
    assert(rare_ring_points(ring) == 1.5f);
    ring.props.back().value = 21;
    assert(rare_ring_points(ring) == 2.f);

    ring.props = { ItemProp{ kLifeDrainMinDamage, 0, 8 }, ItemProp{ kStamina, 0, 40 } };
    assert(rare_ring_points(ring) == 0.f);
    ring.props.push_back(ItemProp{ kManaDrainMinDamage, 0, 2 });
    assert(rare_ring_points(ring) == 0.5f);
    ring.props.back().value = 4;
    assert(rare_ring_points(ring) == 1.f);
    ring.props.front().value = 3;
    assert(rare_ring_points(ring) == 0.5f);
    ring.props.front().value = 0;
    assert(rare_ring_points(ring) == 0.f);

    ring.props = { ItemProp{ kFasterCastRate, 0, 10 }, ItemProp{ kStr, 0, 13 }, ItemProp{ kDex, 0, 11 },
                   ItemProp{ kToHit, 0, 100 }, ItemProp{ kMaxMana, 0, 61 }, ItemProp{ kFireResist, 0, 21 } };
    assert(rare_ring_points(ring) == 6.f);
    ring.props.push_back(ItemProp{ kMaxLife, 0, 40 });
    assert(rare_ring_points(ring) == 6.f);
    std::printf("autopilot rare rings: ok\n");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_rings: %s\n", error.what());
    return 1;
}
