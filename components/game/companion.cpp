// SPDX-License-Identifier: GPL-3.0-or-later
// World-side Paladin companion (companion.hpp).
//
// While he's hired, what he wears is the hero's character.merc_items, where
// the fight reads a hireling's gear, and companion.items holds his backpack;
// the save's own hireling waits in the .d2s with his gear (stock_merc_items).
#include "companion.hpp"

#include "ai/units.hpp"
#include "character.hpp"
#include "fight.hpp"
#include "gamedata.hpp"
#include "item_text.hpp"
#include "level.hpp"
#include "log.hpp"
#include "loot.hpp"
#include "npc.hpp"

#include <companion/companion.hpp>
#include <d2s.hpp>
#include <d2s_items.hpp>
#include <hire.hpp>
#include <monsters.hpp>
#include <montypes.hpp>
#include <wear.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <system_error>
#include <tuple>
#include <utility>

namespace d2d::game {

namespace {

bool worn(const d2d::d2s::Item& item) { return item.location == d2d::d2s::item_location::kEquipped; }

// merc_items and the backpack as the rules' one list while it lives, parted again at its end.
struct Gathered {
    Fight::Hero& hero;
    explicit Gathered(Fight::Hero& owner) : hero(owner) {
        auto& all = hero.companion.items;
        all.insert(all.end(), std::make_move_iterator(hero.character.merc_items.begin()), std::make_move_iterator(hero.character.merc_items.end()));
        hero.character.merc_items.clear();
    }
    Gathered(const Gathered&) = delete;
    Gathered& operator=(const Gathered&) = delete;
    ~Gathered() {
        auto& all = hero.companion.items;
        const auto gear = std::stable_partition(all.begin(), all.end(), [](const d2d::d2s::Item& item) { return !worn(item); });
        hero.character.merc_items.assign(std::make_move_iterator(gear), std::make_move_iterator(all.end()));
        all.erase(gear, all.end());
    }
};

bool here(const Fight::Hero& hero) { return hero.companion_unit && hero.merc && hero.merc->alive() && hero.merc->mode != "DT"; }

// His place in the hero: the save's hireling and his gear step aside.
void take_place(Fight::Hero& hero) {
    hero.stock_merc_items = std::exchange(hero.character.merc_items, {});
    const Gathered parted(hero);
}

bool take_item(World& world, Fight::Hero& hero, const Loot::GroundItem& lying) {
    const int level_needed = required_level(*world.game_data, lying.item, d2d::rules::kPaladinClass);
    const Gathered gathered(hero);
    return d2d::rules::companion_pickup(world.game_data->rules, hero.companion, lying.item, level_needed);
}

// Gold to the player as if they picked it up; gear to him. What a player put down is left there.
void pick_up_near(World& world, std::uint32_t now_ms) {
    constexpr std::uint32_t kLieMs = 1000;                      // the drop is seen first
    auto& hero = *world.actor;
    auto& loot = world.loot;
    if (!here(hero) || !world.level || d2d::rules::level_ids::is_town(world.level->id) || loot.ground_level != world.level) return;
    const auto& unit = hero.merc->unit;
    bool changed = false;
    for (std::size_t i = loot.ground.size(); i-- > 0;) {
        const auto& lying = loot.ground[i];
        if (lying.put_down || (lying.owner != 0 && lying.owner != hero.id) || now_ms < lying.now_ms + kLieMs) continue;
        if (std::hypot(lying.x - unit.x, lying.y - unit.y) > float(d2d::rules::kCompanionPickupReach)) continue;
        if (lying.item.code == "gld") {
            if (lying.dropped_by != hero.id) loot.take(i, now_ms);
            continue;
        }
        if (!take_item(world, hero, lying)) continue;
        d2d::log::info("the Paladin takes {}", lying.label);
        world.cues.cue("item_pickup", 0, unit.x, unit.y);
        loot.ground.erase(loot.ground.begin() + std::ptrdiff_t(i));
        changed = true;
    }
    if (changed) world.fight.companion_level_stats();
}

// Preserve earlier recoveries and reuse an identical backup on later loads.
bool keep_sidecar(const std::filesystem::path& path, const std::string& text) {
    for (int number = 0; number < 10; ++number) {
        auto backup = path;
        backup += ".bak";
        if (number) backup += "." + std::to_string(number);
        std::error_code error;
        if (std::filesystem::copy_file(path, backup, std::filesystem::copy_options::none, error)) return true;
        if (error != std::errc::file_exists) return false;
        if (!std::filesystem::is_regular_file(backup, error) || std::filesystem::equivalent(path, backup, error) || error) return false;
        std::ifstream existing(backup, std::ios::binary);
        if (existing && std::string(std::istreambuf_iterator<char>(existing), {}) == text) return true;
    }
    return false;
}

// A skill he uses on his own: Holy Shield goes up by itself while he holds a shield.
bool attack_skill(const d2d::rules::Skill* skill) { return !skill || (!skill->aura && !self_cast(*skill)); }

}  // namespace

// The hireling he stands in for: a melee follower's AI, speed and size.
Npc companion_look(const GameData& game_data) {
    const auto guard = std::ranges::find_if(game_data.mercs, [](const auto& entry) { return entry.second.npc.id == "act2hire"; });
    Npc look;
    if (guard != game_data.mercs.end()) look = guard->second.npc;
    else { look.id = "act2hire"; look.velocity = 6; look.size_x = look.size_y = 2; }
    look.name = "Paladin";
    look.player_class = d2d::rules::kPaladinClass;
    return look;
}

d2d::rules::Companion companion_whole(const Fight::Hero& hero) {
    auto whole = hero.companion;
    whole.items.insert(whole.items.end(), hero.character.merc_items.begin(), hero.character.merc_items.end());
    if (hero.companion_unit && hero.merc) {
        whole.life = std::max(hero.merc->hit_points, 0);
        whole.dead = !here(hero);
    }
    return whole;
}

void companion_load(World& world) {
    auto& hero = *world.actor;
    hero.companion = {};
    hero.companion_blocked = false;
    hero.companion_unit = false;
    hero.stock_merc_items.clear();
    const auto* store = world.store_of(hero);
    if (!world.paladin_companion || !store || !hero.character.expansion || hero.own_screen || hero.character.name.empty()) return;
    const auto path = d2d::rules::companion_path(store->dir, hero.character.name);
    std::error_code error;
    if (!std::filesystem::exists(path, error) && !error) return;
    hero.companion_blocked = true;
    if (!std::filesystem::is_regular_file(path, error)) {
        d2d::log::warn("companion: sidecar inaccessible, hiring disabled");
        return;
    }
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (size < 0 || !file.seekg(0)) {
        d2d::log::warn("companion: cannot open sidecar, hiring disabled");
        return;
    }
    std::string text(std::size_t(size), '\0');
    if (!file.read(text.data(), std::streamsize(text.size()))) {
        d2d::log::warn("companion: incomplete read, hiring disabled");
        return;
    }
    file.close();
    const auto* item_tables = world.game_data->item_tables ? &*world.game_data->item_tables : nullptr;
    auto loaded = d2d::rules::companion_read(text, item_tables);
    if (!loaded) {
        hero.companion_blocked = !keep_sidecar(path, text);
        if (hero.companion_blocked) d2d::log::warn("companion: failed to back up damaged sidecar, hiring disabled");
        else d2d::log::warn("companion: backed up damaged sidecar");
        return;
    }
    hero.companion_blocked = false;
    if (!loaded->unread.empty()) d2d::log::warn("companion: {} items in {} can't be read; they stay in the file", loaded->unread.size(), path.string());
    if (!loaded->hired) return;
    if (const auto* aura = world.game_data->skills.get(loaded->pinned_aura); aura && !aura->aura) loaded->pinned_aura = -1;
    if (!attack_skill(world.game_data->skills.get(loaded->pinned_skill)) || loaded->pinned_skill == d2d::rules::kHolyShield)
        loaded->pinned_skill = -1;
    hero.companion = *std::move(loaded);
    take_place(hero);
}

std::string companion_store(World& world) {
    const auto& hero = *world.actor;
    const auto* store = world.store_of(hero);
    if (!world.paladin_companion || !store || !hero.character.expansion || hero.own_screen || hero.character.name.empty() || !hero.companion.hired) return {};
    const auto path = d2d::rules::companion_path(store->dir, hero.character.name);
    return d2d::rules::companion_save_file(path, companion_whole(hero), world.game_data->item_tables ? &*world.game_data->item_tables : nullptr);
}

void companion_spawn(World& world, bool from_save) {
    auto& hero = *world.actor;
    hero.merc.reset();
    hero.companion_unit = false;
    if (!world.paladin_companion || !hero.companion.hired || hero.companion.dead || !world.level) return;
    // The View points at it: the same one for good, filled anew.
    if (!hero.companion_npc) hero.companion_npc = std::make_shared<Npc>();
    *hero.companion_npc = companion_look(*world.game_data);
    hero.merc = Monster{};
    hero.merc->npc = *hero.companion_npc;
    hero.merc->unit.shape = hero.merc->npc.shape;
    hero.merc->difficulty = hero.character.header.active_difficulty();
    std::tie(hero.merc->unit.x, hero.merc->unit.y) = world.level->nearest_free(hero.player.x + 1, hero.player.y + 1);
    hero.merc_npc = hero.companion_npc.get();
    hero.merc_listed = ++hero.list_serial;
    hero.companion_unit = true;
    hero.companion_skill_ready = 0;
    hero.companion_hits_left = 0;
    world.fight.merc_joins(from_save);
    if (from_save) hero.merc->hit_points = std::clamp(hero.companion.life, 1, hero.merc->hit_points);
}

void companion_turn(World& world, std::uint32_t now_ms) {
    world.each_player([&](World::Player&) { pick_up_near(world, now_ms); });
}

bool companion_for_hire(const World& world) {
    const auto& hero = *world.actor;
    return world.paladin_companion && hero.character.expansion && !hero.own_screen && !hero.companion_blocked && !hero.companion.hired;
}

bool companion_hire(World& world) {
    auto& hero = *world.actor;
    if (!companion_for_hire(world)) return false;
    const int level = int(hero.character.stats.get(d2d::d2s::kLevel));
    if (!d2d::rules::hire_companion(hero.companion, std::max(level, 1))) return false;
    take_place(hero);
    companion_spawn(world, false);
    d2d::log::info("hired the Paladin companion");
    return true;
}

d2d::rules::Trade companion_resurrect(World& world) {
    using d2d::rules::Trade;
    auto& hero = *world.actor;
    if (!hero.companion.hired || !hero.companion.dead) return Trade::refused;
    const int cost = d2d::rules::companion_resurrect_cost(hero.companion.level);
    auto& gold = hero.character.stats.values[d2d::d2s::kGold];
    auto& bank = hero.character.stats.values[d2d::d2s::kGoldBank];
    if (gold + bank < cost) return Trade::no_gold;
    const auto from_purse = std::min<std::int64_t>(gold, cost);
    gold -= from_purse;
    bank -= cost - from_purse;
    d2d::rules::resurrect_companion(hero.companion);
    companion_spawn(world, false);
    d2d::log::info("the Paladin companion is back");
    return Trade::hireling;
}

void companion_merc_item(World& world, int slot, std::uint32_t now_ms) {
    auto& hero = *world.actor;
    const auto& tables = world.game_data->rules;
    if (!here(hero) || world.fight.dead()) return;
    if (hero.held && world.fight.feed_merc_item(*hero.held, now_ms)) { hero.held.reset(); return; }
    if (hero.held) {
        const auto sound = item_sound(*world.game_data, *hero.held, false);
        const int level_needed = required_level(*world.game_data, *hero.held, d2d::rules::kPaladinClass);
        const Gathered gathered(hero);
        if (!d2d::rules::companion_wear(tables, hero.companion, hero.held, slot, level_needed)) return;
        world.cues.cue(sound, now_ms, hero.player.x, hero.player.y);
    } else {
        const Gathered gathered(hero);
        hero.held = d2d::rules::companion_take_slot(tables, hero.companion, slot);
        if (!hero.held) return;
    }
    world.fight.companion_level_stats();
}

bool companion_command(World& world, const Command& command, std::uint32_t now_ms) {
    auto& hero = *world.actor;
    const auto& tables = world.game_data->rules;
    if (const auto* learn = std::get_if<cmd::CompanionSkill>(&command)) {
        if (!here(hero) || world.fight.dead()) return true;
        auto& companion = hero.companion;
        if (!d2d::rules::companion_learn(tables, companion, learn->skill)) return true;
        const int id = d2d::rules::companion_skill_id(learn->skill);
        const auto* skill = world.game_data->skills.get(id);
        const bool aura = skill && skill->aura;
        // His first aura and his first attack are used at once.
        if (companion.skills[std::size_t(learn->skill)] == 1 && (aura ? companion.pinned_aura : companion.pinned_skill) < 0 && (aura || attack_skill(skill)))
            d2d::rules::companion_pin(companion, id, aura);
        if (hero.companion_unit) world.fight.companion_level_stats();
        return true;
    }
    if (const auto* pin = std::get_if<cmd::CompanionPin>(&command)) {
        if (!here(hero) || world.fight.dead()) return true;
        const auto* skill = world.game_data->skills.get(pin->skill);
        const bool aura = skill && skill->aura;
        if (aura || attack_skill(skill)) d2d::rules::companion_pin(hero.companion, pin->skill, aura);
        if (hero.companion_unit) world.fight.companion_level_stats();
        return true;
    }
    if (const auto* bag = std::get_if<cmd::CompanionBag>(&command)) {
        if (!here(hero) || world.fight.dead()) return true;
        if (!hero.held) {
            hero.held = d2d::rules::companion_take_cell(tables, hero.companion, bag->column, bag->row);
            return true;
        }
        const auto sound = item_sound(*world.game_data, *hero.held, false);
        if (d2d::rules::companion_stow(tables, hero.companion, hero.held, bag->column, bag->row))
            world.cues.cue(sound, now_ms, hero.player.x, hero.player.y);
        return true;
    }
    return false;
}

}  // namespace d2d::game
