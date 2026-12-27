// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <autopilot.hpp>
#include <level.hpp>
#include <level_order.hpp>
#include <protocol.hpp>
#include <world.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace d2d::test::equality {

// Based on test_world_determinism.cpp. Fold whole words with a rotation
// to keep the per-monster path cheap, including the high bits of doubles.
struct Hash {
    std::uint64_t value = 0xcbf29ce484222325ULL;
    std::ostream* detail = nullptr;
    std::string_view name;
    int owner = -1;

    void word(std::uint64_t bits) {
        value = std::rotl((value ^ bits) * 0x100000001b3ULL, 23);
    }
    void add(float number) { word(std::bit_cast<std::uint32_t>(number)); }
    void add(double number) { word(std::bit_cast<std::uint64_t>(number)); }
    void add(std::string_view text) {
        word(text.size());
        for (unsigned char byte : text) word(byte);
    }
    template<class Type> requires (std::is_integral_v<Type> || std::is_enum_v<Type>)
    void add(Type number) { word(static_cast<std::uint64_t>(number)); }

    template<class... Values>
    void fields(std::string_view label, const Values&... values) {
        (add(values), ...);
        if (detail) *detail << name << '\t' << owner << '\t' << label << '\t' << std::hex << value << std::dec << '\n';
    }
    void unit(int identity) {
        owner = identity;
        fields("id", identity);
    }
    void list(std::string_view label, const auto& values) {
        fields(label, values.size());
        for (const auto& entry : values) fields(label, entry);
    }
    void seed(std::string_view label, const rules::Rng& stream) {
        fields(label, stream.low, stream.high);
    }
    void maybe(std::string_view label, const auto& stream) {
        fields(label, bool(stream));
        if (stream) seed(label, *stream);
    }
};

struct Frame {
    // The levels there are: another act's or difficulty's maps free the ones before.
    std::vector<const game::Level*> installed;
    int area(const game::Level* level) const { return std::ranges::contains(installed, level) ? level->id : -1; }
    Hash players{}, monsters{}, pets{}, missiles{}, ground{}, rooms{}, random{}, commands{}, loading{};
    std::array<Hash*, 9> groups{&players, &monsters, &pets, &missiles, &ground, &rooms, &random, &commands, &loading};
    static constexpr std::array<std::string_view, 9> names{
        "players", "monsters", "pets_mercs", "missiles", "ground", "rooms", "rng", "commands", "loading"};
    explicit Frame(std::ostream* detail = nullptr) {
        for (std::size_t index = 0; index < groups.size(); ++index) {
            groups[index]->name = names[index];
            groups[index]->detail = detail;
        }
    }
    // `here`: the level the unit is on. Its room_level can be a freed level's address, and a new level can get that
    // address: the game only compares it with the level at hand, so that's what is recorded.
    void movement(Hash& group, const game::UnitState& state, int identity, const game::Level* here) {
        group.unit(identity);
        group.fields("x.raw", state.x.raw);
        group.fields("y.raw", state.y.raw);
        group.fields("movement", state.dir, state.walking, state.goal_x, state.goal_y, state.rate_pct, state.next);
        group.fields("path", state.path.size());
        for (const auto& point : state.path) group.fields("waypoint", point.first, point.second);
        rooms.unit(identity);
        rooms.fields("room", state.room_level == here, state.room_seen);
        rooms.fields("room_stamp", state.room_stamp);
        rooms.fields("made_stamp", state.made_stamp);
        random.unit(identity);
        random.fields("client_seeded", state.client_seeded);
        random.seed("client_seed", state.client_seed);
    }
    void monster(Hash& group, const game::Monster& entry, const game::Level* here = nullptr) {
        movement(group, entry.unit, entry.id, here);
        group.fields("type", entry.type);
        group.fields("hit_points", entry.hit_points);
        group.fields("life_frac", entry.life_frac);
        group.fields("mode", entry.mode);
        group.fields("mode_until", entry.mode_until);
        group.fields("think", entry.next_act, entry.thought_ms);
        group.fields("target", entry.searched, entry.chase, entry.struck_by, entry.aware, entry.force_sight);
        group.fields("route", entry.step, entry.budget, entry.end_x, entry.end_y, entry.path.size());
        for (const auto& point : entry.path) group.fields("route_point", point.first, point.second);
        group.fields("alignment", entry.align, entry.leader, entry.set_kind);
        group.fields("gone", entry.gone);
        group.fields("corpse_used", entry.corpse_used);
        group.fields("shatter", entry.shatter);
        group.fields("death", entry.death_seq, entry.corpse_hide_at, entry.undrawn, entry.reanimate_row, entry.reanimate_for);
        group.fields("targetability", entry.killable, entry.buried, entry.aloft, entry.riding, entry.rising);
        group.fields("effects", entry.poison_until, entry.chill_until, entry.stunned_until, entry.curse.skill);
        group.fields("curse", entry.curse.level, entry.curse.until, entry.curse.swaps);
        group.fields("states", entry.states.size());
        for (const auto& effect : entry.states) group.fields("effect", effect.skill, effect.level, effect.until, effect.swaps);
        random.seed("monster", entry.seed);
    }
    void item(Hash& group, const d2s::Item& entry) {
        group.fields("item", entry.id, entry.uid, entry.code, entry.flags, entry.quality, entry.ilvl);
        group.fields("slot", entry.location, entry.slot, entry.column, entry.row, entry.panel, entry.wielded, entry.charm_short);
        group.fields("condition", entry.quantity, entry.durability, entry.max_durability, entry.defense, entry.sockets);
        group.fields("flags", entry.identified, entry.ethereal, entry.runeword, entry.socketed, entry.personalized, entry.simple);
        group.fields("identity", entry.owner, entry.unique_id, entry.set_id, entry.qsub, entry.picture, entry.prefix,
                     entry.suffix, entry.rare1, entry.rare2, entry.runeword_id, entry.class_affix, entry.tome);
        group.fields("extended", entry.version, entry.rw_extra, entry.charm_prefix, entry.main_props,
                     entry.ear_class, entry.ear_level, entry.quest_difficulty, entry.ethereal_mods, entry.fresh, entry.set_list_freed);
        group.list("realm", entry.realm);
        group.list("affixes", entry.affixes);
        group.fields("set", entry.set_on, entry.set_lists, entry.set_stamp, entry.lists_worn, entry.replenish_in);
        group.list("set_sizes", entry.set_list_sizes);
        for (const auto* props : {&entry.props, &entry.set_props}) {
            group.fields("properties", props->size());
            for (const auto& prop : *props) group.fields("property", prop.stat, prop.param, prop.value);
        }
        random.fields("item_seed", entry.seed_kept, entry.seed_low, entry.seed_high);
        group.fields("sockets", entry.socketed_items.size());
        for (const auto& socket : entry.socketed_items) item(group, socket);
    }
    void shots(const auto& batch) {
        missiles.fields("count", batch.size());
        for (const auto& shot : batch) {
            missiles.unit(shot.info ? shot.info->id : -1);
            missiles.fields("x", shot.x);
            missiles.fields("y", shot.y);
            missiles.fields("velocity", shot.velocity_x, shot.velocity_y, shot.dir);
            missiles.fields("time", shot.born, shot.dies);
            missiles.fields("source", shot.owner, shot.owner_align, shot.caster, shot.striker, shot.pet, shot.friendly, shot.by_merc);
            missiles.fields("damage", shot.skill, shot.level, shot.min, shot.max, shot.attack_rating, shot.data, shot.burst);
            missiles.fields("target", shot.target, shot.target_id, shot.target_x, shot.target_y, shot.guide, shot.hunted);
            missiles.fields("impact", shot.pierce, shot.last_hit, shot.last_hit_ms, shot.flight_over, shot.hops);
            missiles.fields("route", shot.route.size());
            for (const auto& point : shot.route) missiles.fields("point", point.first, point.second);
            missiles.fields("struck", bool(shot.struck));
            if (shot.struck) missiles.list("hits", *shot.struck);
            random.unit(shot.owner);
            random.maybe("missile", shot.seed);
            random.maybe("owner", shot.owner_unit_seed);
            random.seed("missile_client", shot.client_seed);
            random.fields("way_seed", shot.way_seed);
        }
    }
    void floor(const auto& items) {
        ground.fields("count", items.size());
        for (const auto& drop : items) {
            ground.unit(drop.id);
            ground.fields("gold", drop.gold);
            ground.fields("position", drop.x, drop.y, drop.room);
            ground.fields("expiry", drop.now_ms, drop.expires, drop.timed, drop.asleep);
            ground.fields("owner", drop.owner, drop.dropped_by, drop.put_down);
            item(ground, drop.item);
        }
    }
    void capture(const game::World& world) {
        installed.push_back(&world.game_data->town);
        for (const auto& [number, level] : world.game_data->levels)
            if (level) installed.push_back(level.get());
        const auto& fight = world.fight;
        const auto& spawn = fight.spawning;
        random.seed("world", world.rng);
        random.seed("game", spawn.game);
        random.seed("objects", spawn.objects);
        random.seed("proxy", spawn.proxy);
        random.seed("quests", spawn.quests);
        random.seed("sound", fight.sound_rng);
        for (const auto& trap : world.traps) random.maybe("trap", trap.unit_seed);
        for (const auto& chest : world.treasure) random.seed("treasure", chest.seed);
        players.fields("area", area(world.level), world.players.size());
        for (const auto& hero : world.players) {
            movement(players, hero->player, hero->id, hero->on_level);
            random.seed("player", hero->seed);
            const auto& character = hero->character;
            players.fields("character", character.name, character.header.cls, character.header.active_difficulty(), area(hero->on_level));
            players.fields("action", hero->pmode, hero->pmode_until, hero->attack_mon, hero->target_x, hero->target_y, hero->ghost);
            players.fields("hands", character.header.left_skill, character.header.right_skill, hero->aura);
            players.fields("life", character.stats.get(d2s::kLife));
            players.fields("mana", character.stats.get(d2s::kMana));
            players.list("stats", character.stats.values);
            players.list("skills", character.stats.skills);
            players.list("combat_stats", hero->psum);
            players.fields("combat", hero->player_combat.defense, hero->player_combat.attack_rating, hero->player_combat.block);
            players.list("resists", hero->player_combat.res);
            players.fields("states", hero->self_states.size());
            for (const auto& state : hero->self_states) players.fields("buff", state.skill, state.level, state.until);
            players.fields("inventory", character.items.size());
            for (const auto& held : character.items) item(players, held);
            pets.unit(hero->id);
            pets.fields("mercenary", bool(hero->merc), hero->merc_target, hero->merc_skill, hero->merc_aura);
            if (hero->merc) monster(pets, *hero->merc, hero->on_level);
            pets.fields("gear", character.merc_items.size());
            for (const auto& held : character.merc_items) item(pets, held);
            pets.fields("pets", hero->pets.size());
            for (const auto& pet : hero->pets) {
                monster(pets, pet.monster, pet.where);
                pets.fields("summon", area(pet.where), pet.skill, pet.level, pet.until, pet.unlisted);
                pets.fields("target", pet.target, pet.target_hero);
                pets.fields("cast", pet.cast, pet.shot_skill, pet.shots, pet.aura, pet.aura_next);
            }
        }
        monsters.fields("level", area(fight.mon_level), fight.monsters.size(), spawn.next_monster_id);
        for (const auto& entry : fight.monsters) monster(monsters, entry, fight.mon_level);
        for (const auto* stored : game::in_level_order(fight.kept)) {
            monsters.fields("stored", area(stored->first), stored->second.size());
            for (const auto& entry : stored->second) monster(monsters, entry, stored->first);
        }
        shots(fight.missiles);
        shots(fight.pending);
        for (const auto* store : {&fight.kept_missiles, &fight.kept_pending}) {
            missiles.fields("levels", store->size());
            for (const auto* stored : game::in_level_order(*store)) {
                missiles.fields("stored", area(stored->first));
                shots(stored->second);
            }
        }
        ground.fields("level", area(world.loot.ground_level), world.loot.next_id);
        floor(world.loot.ground);
        for (const auto* stored : game::in_level_order(world.loot.kept)) {
            ground.fields("stored", area(stored->first));
            floor(stored->second);
        }
        rooms.fields("counter", fight.room_stamps, spawn.room_sweep_frame, spawn.deaths_rung, spawn.next_object_id);
        const auto location = [&](const auto& point) { rooms.fields("location", area(point.first), point.second); };
        rooms.fields("order", spawn.room_order.size());
        for (const auto& point : spawn.room_order) location(point);
        for (const auto& ring : spawn.client_rings) {
            rooms.fields("ring", ring.made, ring.countdown, bool(ring.cursor), ring.list.size());
            if (ring.cursor) location(*ring.cursor);
            for (const auto& point : ring.list) location(point);
        }
        for (const auto* stored : game::in_level_order(spawn.levels)) {
            const auto& state = stored->second;
            rooms.unit(area(stored->first));
            rooms.list("order", state.order);
            rooms.list("client_order", state.client_order);
            rooms.list("rooms_up", state.rooms_up);
            rooms.list("live", state.live);
            rooms.list("idle", state.idle_sweeps);
            rooms.list("spawn_slots", state.spawn_slots);
            rooms.fields("dying", state.dying.size());
            for (const auto& ring : state.dying) {
                rooms.fields("cursor", ring.next);
                rooms.list("ids", ring.ids);
            }
            random.unit(area(stored->first));
            random.fields("room_counts", state.room_seeds.size(), state.early_seeds.size());
            for (const auto& stream : state.room_seeds) random.seed("room", stream);
            for (const auto& stream : state.early_seeds) random.maybe("early", stream);
            if (stored->first) {
                const auto& level = *stored->first;
                random.fields("client_rooms", level.client_rooms.size());
                for (const auto& stream : level.client_rooms) random.seed("client_room", stream);
                random.fields("objects", level.npcs.size());
                for (const auto& object : level.npcs) {
                    random.seed("object", object.seed);
                    random.seed("object_client", object.client_seed);
                }
            }
        }
        for (const auto& npc : world.npc_states) random.seed("npc", npc.client_seed);
        for (const auto* stored : game::in_level_order(world.other_npcs))
            for (const auto& npc : stored->second) random.seed("stored_npc", npc.client_seed);
        // Diagnostic only. Never call GameData::level, which can wait for a job.
        const auto links = [&](const game::Level& level) {
            loading.unit(level.id);
            loading.fields("nearby", level.nearby.size());
            for (const auto& link : level.nearby) loading.fields("link", area(link.level));
        };
        links(world.game_data->town);
        for (const auto& [number, level] : world.game_data->levels) {
            loading.fields("installed", number, bool(level));
            if (level) links(*level);
        }
    }
};
} // namespace d2d::test::equality
