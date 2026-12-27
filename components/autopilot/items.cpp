// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot.hpp"

#include <d2s_items.hpp>

#include <algorithm>
#include <optional>
#include <string_view>

namespace d2d::autopilot {

namespace {

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix;
}

// Vendor stock also contains equipment with the same prefix (mpi).
bool potion_tier(std::string_view code, std::string_view prefix) {
    return code.size() == 3 && code.starts_with(prefix) && code[2] >= '1' && code[2] <= '5';
}

bool is_rune(std::string_view code) {
    return code.size() == 3 && code[0] == 'r' && code[1] >= '0' && code[1] <= '3' && code[2] >= '0' && code[2] <= '9';
}

bool is_gem(std::string_view code) {
    return starts_with(code, "gc") || starts_with(code, "gf") || starts_with(code, "gs")
        || starts_with(code, "gz") || starts_with(code, "gp") || starts_with(code, "gl")
        || starts_with(code, "sk");
}

bool is_charm(std::string_view code) {
    return code == "cm1" || code == "cm2" || code == "cm3";
}

bool is_jewelry(std::string_view code) {
    return code == "rin" || code == "amu" || code == "jew";
}

bool is_tome(std::string_view code) {
    return code == "tbk" || code == "ibk" || code == "tsc" || code == "isc" || code == "key";
}

}  // namespace

bool is_healing(std::string_view code) {
    return potion_tier(code, "hp") || code == "rvs" || code == "rvl";
}

bool is_mana(std::string_view code) {
    return potion_tier(code, "mp");
}

bool is_rejuv(std::string_view code) {
    return code == "rvs" || code == "rvl";
}

bool is_potion(std::string_view code) {
    return is_healing(code) || is_mana(code) || starts_with(code, "vps")
        || starts_with(code, "yps") || starts_with(code, "wms");
}

float rare_ring_points(const d2d::d2s::Item& ring) {
    namespace stat = d2d::d2s;
    const auto roll = [&](int id_stat) {
        int total = 0;
        for (const auto& prop : ring.props)
            if (prop.stat == id_stat) total += prop.value;
        return total;
    };
    const auto points = [](int value, int half, int full) {
        return value >= full ? 1.f : value >= half ? 0.5f : 0.f;
    };

    float score = roll(stat::kFasterCastRate) > 0 ? 1.f : 0.f;
    score += points(roll(stat::kStr), 7, 13);
    score += points(roll(stat::kDex), 5, 11);
    score += points(roll(stat::kMaxLife), 13, 27);
    score += points(roll(stat::kMaxMana), 31, 61);
    score += points(roll(stat::kToHit), 80, 100);
    score += points(roll(stat::kHitPointRegeneration), 4, 7);
    score += points(roll(stat::kMinDamage), 3, 6);
    score += points(roll(stat::kMagicFind), 8, 15);

    // All resistance is stored on each element. With at most three prefixes
    // at least one element has no single-resistance bonus.
    const int fire = roll(stat::kFireResist), cold = roll(stat::kColdResist);
    const int lightning = roll(stat::kLightningResist), poison = roll(stat::kPoisonResist);
    const int common = std::min({ fire, cold, lightning, poison });
    score += points(common, 4, 7);
    score += points(fire - common, 11, 21);
    score += points(cold - common, 11, 21);
    score += points(lightning - common, 11, 21);
    if (poison - common >= 21) score += 0.5f;

    // Dual leech counts once, at the weaker roll's tier.
    score += std::min(points(roll(stat::kLifeDrainMinDamage), 3, 6),
                      points(roll(stat::kManaDrainMinDamage), 2, 4));
    return std::min(score, 6.f);
}

bool magic_find_ring(const d2d::d2s::Item& item) {
    if (!item.identified || item.code != "rin") return false;
    int find = 0;
    for (const auto& prop : item.props)
        if (prop.stat == d2d::d2s::kMagicFind) find += prop.value;
    return find >= 20;
}

std::optional<ItemFate> spare_ring_fate(const d2d::d2s::Item& item) {
    constexpr float kStashPoints = 3.f;
    if (!item.identified || item.code != "rin" || item.location != d2d::d2s::item_location::kStored
        || item.panel != d2d::d2s::item_panel::kInventory) return std::nullopt;
    if (magic_find_ring(item)) return ItemFate::stash;
    if (item.quality != 6) return std::nullopt;
    return rare_ring_points(item) >= kStashPoints ? ItemFate::stash : ItemFate::sell;
}

ItemFate item_fate(const ItemView& item, int character_level) {
    if (item.location == d2d::d2s::item_location::kEquipped) return ItemFate::wear;
    if (item.location == d2d::d2s::item_location::kBelt) return ItemFate::belt;
    if (is_potion(item.code) || is_tome(item.code)) return ItemFate::keep;
    if (!item.identified && item.quality >= 4) return ItemFate::identify;
    if (is_rune(item.code) || is_gem(item.code) || is_charm(item.code) || is_jewelry(item.code))
        return ItemFate::stash;
    if (item.quality == 7 || item.quality == 5) return ItemFate::stash;   // unique / set
    if (item.quality == 6 && item.ilvl >= std::max(character_level - 5, 1)) return ItemFate::stash;
    if (item.socketed && item.sockets >= 2) return ItemFate::stash;
    if (item.quality >= 4 && item.ilvl + 8 >= character_level) return ItemFate::keep;
    return ItemFate::sell;
}

int potion_count(const Snapshot& snap, bool healing) {
    int count = 0;
    for (const auto& item : snap.items) {
        if (item.location != d2d::d2s::item_location::kBelt && item.panel == d2d::d2s::item_panel::kStash) continue;
        if (healing ? is_healing(item.code) : is_mana(item.code)) ++count;
    }
    return count;
}

namespace {

bool wanted_potion(std::string_view code, bool healing, bool mana, bool rejuv) {
    return is_rejuv(code) ? rejuv : is_healing(code) ? healing : is_mana(code) && mana;
}

}  // namespace

bool drink(const Snapshot& snap, Decision& decision, bool healing, bool mana, bool rejuv) {
    if (const int slot = belt_slot_for(snap, healing, mana, rejuv); slot >= 0) {
        decision.commands.emplace_back(d2d::game::cmd::UseBelt{ slot, false });
        return true;
    }
    for (const auto& item : snap.items) {
        if (item.location != d2d::d2s::item_location::kStored || item.panel != d2d::d2s::item_panel::kInventory || !wanted_potion(item.code, healing, mana, rejuv)) continue;
        decision.commands.emplace_back(d2d::game::cmd::UseItem{ item.id });
        return true;
    }
    return false;
}

// As a player gives one, with shift and the belt's key. It heals him twice what it says (Fight::merc_drinks). He never
// had one: in Act 4 heroes alone went without him for half the time, and quit or died three times as often then. With
// none in the belt's front row, one from the bags or a box behind, set on him by hand: Vex carried eight healing potions
// while hers died over ten seconds. In Hell, 27 games of 150 minutes a way: he died 139 times, not 164; experience the same.
bool heal_guard(const Snapshot& snap, Decision& decision) {
    constexpr int kHeroKeeps = 2;
    if (!snap.world || snap.world->actor->companion.hired || !snap.world->actor->merc || potion_count(snap, true) <= kHeroKeeps) return false;
    const auto& guard = *snap.world->actor->merc;
    if (guard.hit_points <= 0 || guard.hit_points * 2 > snap.world->fight.merc_max_life()) return false;
    const int slot = belt_slot_for(snap, true, false, false);
    if (slot < 0) {
        const auto& hero = *snap.world->actor;
        const auto potion = std::ranges::find_if(hero.character.items, [](const d2d::d2s::Item& item) {
            const bool carried = item.location == d2d::d2s::item_location::kBelt
                || (item.location == d2d::d2s::item_location::kStored && item.panel == d2d::d2s::item_panel::kInventory);
            return carried && is_healing(item.code) && !is_rejuv(item.code); });
        if (hero.held || potion == hero.character.items.end()) return false;
        decision.commands.emplace_back(d2d::game::cmd::ToCursor{ potion->id });
        decision.commands.emplace_back(d2d::game::cmd::MercItem{ 0 });
        return true;
    }
    decision.commands.emplace_back(d2d::game::cmd::UseBelt{ slot, true });
    return true;
}

int belt_slot_for(const Snapshot& snap, bool healing, bool mana, bool rejuv) {
    for (const auto& item : snap.items) {
        // The front row: a key drinks the bottom box of its column.
        if (item.location != d2d::d2s::item_location::kBelt || item.slot < 0 || item.slot > 3) continue;
        if (wanted_potion(item.code, healing, mana, rejuv)) return item.slot;
    }
    return -1;
}

}  // namespace d2d::autopilot
