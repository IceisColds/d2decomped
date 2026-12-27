// SPDX-License-Identifier: GPL-3.0-or-later
#include "evaluation.hpp"

#include "autopilot.hpp"

#include <rules.hpp>

#include <algorithm>

namespace d2d::autopilot {

namespace {

namespace stat = d2d::d2s;
constexpr int kClassSkills = 83, kSkillTab = 188;

std::optional<RareFamily> family_of(const stat::Item& item, std::string_view type) {
    if (item.code == "amu") return RareFamily::amulet;
    if (type == "boot") return RareFamily::boots;
    if (type == "glov") return RareFamily::gloves;
    if (type == "circ") return RareFamily::circlet;
    return std::nullopt;
}

int roll(const stat::Item& item, int id_stat) {
    int total = 0;
    for (const auto& prop : item.props)
        if (prop.stat == id_stat) total += prop.value;
    return total;
}

float points(int value, int half, int full) {
    return value >= full ? 1.f : value >= half ? 0.5f : 0.f;
}

float resistance(const stat::Item& item, RareFamily family, float poison_weight) {
    // A rare has at most three prefixes. At least one element has no individual bonus.
    const int fire = roll(item, stat::kFireResist), cold = roll(item, stat::kColdResist);
    const int lightning = roll(item, stat::kLightningResist), poison = roll(item, stat::kPoisonResist);
    const int common = std::min({ fire, cold, lightning, poison });
    float score = points(common, 7, 14);
    constexpr int half = 14, full = 27;
    for (const int value : { fire, cold, lightning }) score += points(value - common, half, full);
    if (poison - common >= full) score += poison_weight;
    return score;
}

float rare_points(const stat::Item& item, RareFamily family, float poison_weight) {
    const auto tier = [&](int which, int half, int full) { return points(roll(item, which), half, full); };
    float score = resistance(item, family, poison_weight);
    const bool circlet = family == RareFamily::circlet;
    if (family != RareFamily::boots) {
        // Different skill tabs aren't additive. Count the strongest skill bonus once.
        int best = 0;
        for (const auto& prop : item.props)
            if (prop.stat == kClassSkills || prop.stat == kSkillTab || prop.stat == stat::kAllSkills)
                best = std::max(best, prop.value);
        score += points(best, 1, 2);
    }
    if (family == RareFamily::boots || circlet) score += tier(stat::kFasterMoveVelocity, 20, 30);
    if (family == RareFamily::boots || family == RareFamily::gloves) {
        score += tier(stat::kDex, 5, 10);
        score += tier(stat::kMagicFind, 10, 20);
        score += tier(stat::kGoldFind, 40, 65);
        if (family == RareFamily::boots) {
            score += tier(stat::kFasterGetHitRate, 5, 10);
        } else {
            score += tier(stat::kFasterAttackRate, 10, 20);
            score += tier(stat::kStr, 5, 10);
            score += tier(stat::kLifeDrainMinDamage, 2, 3);
            score += tier(stat::kManaDrainMinDamage, 2, 3);
        }
    } else {
        score += circlet ? tier(stat::kFasterCastRate, 10, 20) : (roll(item, stat::kFasterCastRate) > 0 ? 1.f : 0.f);
        score += tier(stat::kStr, 10, 20);
        score += tier(stat::kDex, 7, 14);
        score += tier(stat::kMaxLife, 20, 40);
        score += tier(stat::kMaxMana, 31, 61);
        score += tier(stat::kMagicFind, 10, 20);
        if (circlet) score += points(item.sockets, 1, 2);
    }
    return std::min(score, 6.f);
}

}  // namespace

std::optional<TradeGrade> trade_grade(const stat::Item& item, std::string_view type, const LootFilter& filter) {
    if (!item.identified || item.quality != 6) return std::nullopt;
    if (item.code == "rin") return TradeGrade{ rare_ring_points(item), 6.f, 3.f };
    const auto family = family_of(item, type);
    if (!family) return std::nullopt;
    const float minimum = filter.stash[std::size_t(*family)];
    if (minimum < 0) return std::nullopt;
    return TradeGrade{ rare_points(item, *family, filter.poison), 6.f, minimum };
}

std::optional<TradeGrade> grade_of(const d2d::rules::Tables& tables, const stat::Item& item) {
    if (!item.identified || item.quality != 6) return std::nullopt;
    const auto base = tables.item_info.find(item.code);
    const std::string_view type = base == tables.item_info.end() ? std::string_view{} : std::string_view(base->second.type);
    return trade_grade(item, type, loot_filter());
}

bool protected_charm(const stat::Item& item, const LootFilter& filter) {
    if (!item.identified) return false;
    if (item.code == "cm3") return filter.skillers && roll(item, kSkillTab) > 0;
    return item.code == "cm1" && filter.small_charm_life > 0 && roll(item, stat::kMaxLife) >= filter.small_charm_life;
}

}  // namespace d2d::autopilot
