// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot.hpp"

#include <level_ids.hpp>

#include <array>
#include <string_view>

namespace d2d::autopilot {

namespace {

struct FarmSpot {
    std::string_view key;
    std::string_view name;
    int level_id = 0;
};

inline constexpr std::array kFarms{
    FarmSpot{ "countess", "Countess", d2d::rules::level_ids::kTowerCellarLevel5 },
    FarmSpot{ "andariel", "Andariel", d2d::rules::level_ids::kCatacombsLevel4 },
    FarmSpot{ "tunnels", "Ancient Tunnels", d2d::rules::level_ids::kAncientTunnels },
    FarmSpot{ "kurast", "Lower Kurast", d2d::rules::level_ids::kLowerKurast },
    FarmSpot{ "mephisto", "Mephisto", d2d::rules::level_ids::kDuranceOfHateLevel3 },
    FarmSpot{ "chaos", "Chaos Sanctuary", d2d::rules::level_ids::kChaosSanctuary },
    FarmSpot{ "eldritch", "Eldritch / Shenk", d2d::rules::level_ids::kFrigidHighlands },
    FarmSpot{ "pindle", "Pindleskin", d2d::rules::level_ids::kNihlathaksTemple },
    FarmSpot{ "baal", "Baal", d2d::rules::level_ids::kThroneOfDestruction },
    FarmSpot{ "cows", "Secret Cow Level", d2d::rules::level_ids::kMooMooFarm },
};

const FarmSpot* spot_of(std::string_view key) {
    for (const auto& spot : kFarms)
        if (spot.key == key) return &spot;
    return &kFarms.front();
}

}  // namespace

std::string_view farm_name(std::string_view key) { return spot_of(key)->name; }
int farm_level(std::string_view key) { return spot_of(key)->level_id; }

std::string_view next_farm_target(std::string_view key) {
    for (std::size_t index = 0; index < kFarms.size(); ++index) {
        if (kFarms[index].key != key) continue;
        return kFarms[(index + 1) % kFarms.size()].key;
    }
    return kFarms.front().key;
}

std::vector<std::string_view> farm_targets() {
    std::vector<std::string_view> keys;
    keys.reserve(kFarms.size());
    for (const auto& spot : kFarms) keys.push_back(spot.key);
    return keys;
}

}  // namespace d2d::autopilot
