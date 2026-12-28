// SPDX-License-Identifier: GPL-3.0-or-later
// The farming runs: where each goes and what ends it.
#include "autopilot.hpp"

#include <level.hpp>
#include <level_ids.hpp>
#include <monster_ids.hpp>
#include <object_ids.hpp>
#include <quests_act4.hpp>
#include <quests_act5.hpp>

#include <algorithm>
#include <array>
#include <string_view>

namespace d2d::autopilot {

namespace {

namespace ids = d2d::rules::level_ids;
namespace who = d2d::rules::monster_ids;

struct FarmSpot {
    std::string_view key;
    std::string_view name;
    int level_id = 0;
};

inline constexpr FarmSpot kFarms[] = {
    { "countess", "Countess", ids::kTowerCellarLevel5 },
    { "andariel", "Andariel", ids::kCatacombsLevel4 },
    { "tunnels", "Ancient Tunnels", ids::kAncientTunnels },
    { "kurast", "Lower Kurast", ids::kLowerKurast },
    { "mephisto", "Mephisto", ids::kDuranceOfHateLevel3 },
    { "chaos", "Chaos Sanctuary", ids::kChaosSanctuary },
    { "eldritch", "Eldritch / Shenk", ids::kFrigidHighlands },
    { "pindle", "Pindleskin", ids::kNihlathaksTemple },
    { "baal", "Baal", ids::kThroneOfDestruction },
    { "chaosbaal", "Chaos and Baal", ids::kThroneOfDestruction },
    { "cows", "Secret Cow Level", ids::kMooMooFarm },
};

const FarmSpot& spot_of(std::string_view key) {
    const auto found = std::ranges::find(kFarms, key, &FarmSpot::key);
    return found == std::ranges::end(kFarms) ? kFarms[0] : *found;
}

// kSuperUnique + the SuperUniques row of that Superunique name.
int super_unique(const d2d::game::World& world, std::string_view name) {
    const auto& rows = world.game_data->superuniques;
    for (std::size_t row = 0; row < rows.size(); ++row)
        if (rows[row].name == name) return kSuperUnique + int(row);
    return -1;
}

}  // namespace

std::string_view farm_name(std::string_view key) { return spot_of(key).name; }
int farm_level(std::string_view key) { return spot_of(key).level_id; }

// Parties of five at levels 81 to 85 in Hell, 16 pairs of games of 100 minutes: Baal and the Countess left them the same
// experience, 3.6 million a minute with the deaths taken off (13 an hour at Baal, 1.5 at her). His loot sold for 40% more,
// in 13 pairs. Four games each of Chaos, and of Chaos and Baal, left 3.1 and 3.2. A hero alone wasn't tried.
std::string_view farm_after_story(const Status& status, std::size_t heroes) {
    return status.farm_picked || heroes < 2 ? std::string_view(status.farm_target) : "baal";
}

std::string_view next_farm_target(std::string_view key) {
    for (std::size_t index = 0; index < std::size(kFarms); ++index)
        if (kFarms[index].key == key) return kFarms[(index + 1) % std::size(kFarms)].key;
    return kFarms[0].key;
}

std::vector<std::string_view> farm_targets() {
    std::vector<std::string_view> keys;
    keys.reserve(std::size(kFarms));
    for (const auto& spot : kFarms) keys.push_back(spot.key);
    return keys;
}

Errand farm_errand(const d2d::game::World& world, std::string_view key, const std::set<int>& slain, const std::set<int>& cleared) {
    using Kind = Errand::Kind;
    const auto& spot = spot_of(key);
    const auto boss = [&](int monster, int level) {
        return monster < 0 || slain.contains(monster) ? Errand{} : Errand{ .kind = Kind::kill, .label = spot.name, .level = level, .monster = monster };
    };
    const auto clear = [&](int level) {
        return cleared.contains(level) ? Errand{} : Errand{ .kind = Kind::clear, .label = spot.name, .level = level };
    };
    if (spot.key == "countess") return boss(super_unique(world, "The Countess"), spot.level_id);
    if (spot.key == "andariel") return boss(who::kAndariel, spot.level_id);
    if (spot.key == "mephisto") return boss(who::kMephisto, spot.level_id);
    if (spot.key == "chaos") return slain.contains(d2d::rules::TerrorQuest::kDiablo) ? Errand{} : diablo_errand(world);
    if (spot.key == "chaosbaal") {
        if (!slain.contains(d2d::rules::TerrorQuest::kDiablo)) return diablo_errand(world);
        return slain.contains(d2d::rules::EveQuest::kBaal) ? Errand{} : baal_errand(world);
    }
    if (spot.key == "baal") return slain.contains(d2d::rules::EveQuest::kBaal) ? Errand{} : baal_errand(world);
    if (spot.key == "pindle") {
        const auto pindle = boss(super_unique(world, "Pindleskin"), spot.level_id);
        const int here = world.level ? world.level->id : 0;
        // The waypoint suppresses reopening after the quest, not a portal
        // already due when Anya's conversation closes (BetrayalQuest::talk_closed).
        const bool shortcut = world.betrayal.portal_due || world.betrayal.portal_again || !waypoint_lit(world, ids::kHallsOfPain);
        if (pindle.kind == Kind::kill && !world.portal[d2d::game::World::kTemplePortal].level
            && (here < spot.level_id || here > ids::kHallsOfVaught) && shortcut)
            return { .kind = Kind::talk, .label = spot.name, .level = ids::kHarrogath, .npc = d2d::rules::PrisonQuest::kAnya };
        return pindle;
    }
    if (spot.key == "eldritch") {
        const auto eldritch = boss(super_unique(world, "Eldritch the Rectifier"), ids::kFrigidHighlands);
        return eldritch.kind != Kind::none ? eldritch : boss(kSuperUnique + d2d::rules::SiegeQuest::kShenk, ids::kBloodyFoothills);
    }
    if (spot.key == "cows") {
        if (world.portal[10].level || (world.level && world.level->id == spot.level_id)) return clear(spot.level_id);
        if (cleared.contains(spot.level_id)) return {};
        if (!carries(world, "box"))
            return { .kind = Kind::operate, .label = "Horadric Cube", .level = ids::kHallsOfTheDeadLevel3, .object = 354, .operate = d2d::rules::operate_fn::kCubeChest, .code = "box" };
        if (carries(world, "leg")) return { .kind = Kind::cube, .label = spot.name, .level = ids::kRogueEncampment, .code = "cow" };
        if (std::ranges::any_of(world.loot.ground, [](const auto& lying) { return lying.item.code == "leg"; }))
            return { .kind = Kind::pick, .label = "Wirt's Leg", .level = ids::kTristram, .code = "leg" };
        // The stones' portal stands again once someone has come by them.
        if (!world.portal[2].level && world.level && world.level->id != ids::kTristram)
            return { .kind = Kind::operate, .label = "Wirt's Leg", .level = ids::kStonyField, .object = d2d::rules::object_ids::kStoneAlpha };
        return { .kind = Kind::operate, .label = "Wirt's Leg", .level = ids::kTristram, .object = 268, .operate = d2d::rules::operate_fn::kWirtBody, .code = "leg" };
    }
    return clear(spot.level_id);
}

}  // namespace d2d::autopilot
