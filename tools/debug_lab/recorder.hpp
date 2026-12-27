// SPDX-License-Identifier: GPL-3.0-or-later
// Test-only observations at the boundary between autopilot orders and World::tick.
#pragma once

#include <autopilot.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <world.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace d2d::test::lab {

inline std::string quote(std::string_view value) {
    std::string out = "\"";
    for (unsigned char letter : value) {
        if (letter < 32) out += std::format("\\u{:04x}", letter);
        else {
            if (letter == '"' || letter == '\\') out += '\\';
            out += char(letter);
        }
    }
    return out + '"';
}

struct Array {
    std::string data = "[";
    void add(const std::string& entry) {
        if (data.size() > 1) data += ',';
        data += entry;
    }
    std::string end() const { return data + ']'; }
};

class Recorder {
    std::ofstream events_, detail_;
    std::deque<std::pair<int, std::string>> buffer_;
    std::map<int, int> doors_;
    std::map<int, std::vector<int>> disabled_;
    std::string objective_;
    int area_ = -1, freed_ = 0, lost_ = 0, deaths_ = 0, seals_ = -1, restarts_ = 0;
    int flights_ = 0;
    int written_ = -1, until_ = -1, since_ = 0, focus_ = -1;
    bool entering_ = true;
    int target_ = -1, hp_ = -1, attacking_ = 0, attempts_ = 0, walking_ = 0;
    float x_ = 0, y_ = 0;
    bool stalled_ = false, fighting_ = false;

    void flush_detail() {
        for (const auto& [tick, line] : buffer_)
            if (tick > written_) { detail_ << line << '\n'; written_ = tick; }
        detail_.flush();
    }

public:
    Recorder(std::string_view scenario, unsigned seed) {
        const auto* path = std::getenv("D2D_LAB_DIR");
        if (!path || !*path) return;
        const std::filesystem::path dir(path);
        std::filesystem::create_directories(dir);
        events_.open(dir / "events.jsonl");
        detail_.open(dir / "detail.jsonl");
        if (!events_ || !detail_) throw std::runtime_error("Cannot write Debug Lab output");
        if (const auto* value = std::getenv("D2D_LAB_FOCUS")) focus_ = std::stoi(value);
        events_ << std::format(R"({{"scenario":{},"seed":{},"tick_ms":{},"schema":1}})", quote(scenario), seed, game::kTickMs) << std::endl;
    }

    template<class World>
    void observe(const World& world, int tick, const autopilot::Decision& decision, const std::vector<game::Order>& orders = {}) {
        if (!events_.is_open()) return;
        const auto& status = decision.status;
        const int area = world.level->id;
        const bool changed = entering_ || area != area_;
        const bool milestone = changed || objective_ != status.objective;
        if (milestone) since_ = tick;
        const bool leaving = decision.action != autopilot::ClientAction::none;
        const bool sample = milestone || leaving || tick % 25 == 0;
        Array flags, heroes, commands, pets, missiles, cage, gear, enemies;
        bool incident = false;
        const auto flag = [&](std::string_view name) { flags.add(quote(name)); incident = true; };
        if (!entering_ && world.rescue.dead > lost_) flag("prisoner_loss");
        if (!entering_ && world.rescue.freed > freed_) flag("prisoner_freed");
        if (status.deaths > deaths_) flag("death");
        if (status.chickens > flights_) flag("flight");
        if (leaving && status.objective.starts_with("Stuck")) flag("stuck_restart");
        if (tick - since_ == 25 * 180) flag("objective_stall");
        const int seals = int(std::ranges::count(world.terror.seals, true));
        if (!entering_ && seals > seals_) flag("seal_opened");
        if (changed) doors_.clear();
        if (entering_) disabled_.clear();
        const bool highlands = area == rules::level_ids::kFrigidHighlands;
        for (const auto& member : world.players) {
            const auto& hero = member->character;
            heroes.add(std::format(R"({{"id":{},"name":{},"class":{},"x":{:.2f},"y":{:.2f},"area":{},"hp":{},"max_hp":{},"mana":{},"level":{},"ghost":{}}})",
                member->id, quote(hero.name), hero.header.cls, member->player.x, member->player.y, member->on_level ? member->on_level->id : area,
                hero.stats.fixed(d2s::kLife), hero.stats.fixed(d2s::kMaxLife), hero.stats.fixed(d2s::kMana), hero.stats.get(d2s::kLevel), bool(member->ghost)));
            if (sample || tick == focus_) {
                std::vector<int> inactive;
                for (const auto& item : hero.items) {
                    if (item.location != d2s::item_location::kEquipped || item.slot > d2s::body_location::kLast) continue;
                    const bool active = game::gear_active(item);
                    if (!active) inactive.push_back(item.id);
                    gear.add(std::format(R"([{}, {}, {}, {}, {}])", member->id, item.slot, item.id, quote(item.code), active));
                }
                const auto old = disabled_.find(member->id);
                if (old != disabled_.end() && std::ranges::any_of(inactive, [&](int id) { return !std::ranges::contains(old->second, id); }))
                    flag("gear_inactive");
                disabled_[member->id] = std::move(inactive);
            }
            for (const auto& pet : member->pets) {
                if (!pet.monster.alive()) continue;
                pets.add(std::format(R"([{}, {}, {}, {}, {}, {:.2f}, {:.2f}])", member->id, pet.monster.id, pet.skill, pet.target,
                                     pet.shots, pet.monster.unit.x, pet.monster.unit.y));
            }
        }
        if (sample || tick == focus_ || incident) {
            int nearby = 0;
            for (const auto& monster : world.fight.monsters) {
                if (!monster.alive() || monster.align != 0 || std::hypot(monster.unit.x - world.lead().player.x, monster.unit.y - world.lead().player.y) > 24.f) continue;
                if (++nearby > 48) break;
                enemies.add(std::format(R"([{}, {}, {:.2f}, {:.2f}, {}])", monster.id, monster.type, monster.unit.x, monster.unit.y, monster.hit_points));
            }
        }
        if (highlands) {
            for (const auto& monster : world.fight.monsters) {
                if (std::size_t(monster.type) >= world.game_data->monsters.types.size()) continue;
                const int base = world.game_data->monsters.types[std::size_t(monster.type)].base;
                const bool door = base == rules::RescueQuest::kDoor;
                if (!door && base != rules::RescueQuest::kPrisoner) continue;
                if (door) {
                    if (doors_[monster.id] > 0 && !monster.alive()) flag("door_broken");
                    doors_[monster.id] = monster.alive() ? 1 : 0;
                }
                cage.add(std::format(R"([{}, {}, {:.2f}, {:.2f}, {}])", quote(door ? "door" : "prisoner"), monster.id, monster.unit.x, monster.unit.y, monster.hit_points));
            }
            int count = 0;
            for (const auto& shot : world.fight.missiles) {
                if (!shot.friendly || shot.visual_only) continue;
                if (++count > 64) break;
                missiles.add(std::format(R"([{}, {}, {}, {:.2f}, {:.2f}])", shot.caster, shot.pet, shot.last_hit, shot.x, shot.y));
            }
        }
        const auto& leader = world.lead();
        if (changed || status.phase != autopilot::Phase::combat) {
            target_ = -1;
            attempts_ = 0;
            fighting_ = false;
        }
        if (changed || status.phase != autopilot::Phase::travel ||
            std::hypot(leader.player.x - x_, leader.player.y - y_) > 2.f) {
            x_ = leader.player.x;
            y_ = leader.player.y;
            walking_ = tick;
            stalled_ = false;
        } else if (!stalled_ && tick - walking_ >= 25 * 30) {
            flag("travel_stall");
            stalled_ = true;
        }
        for (const auto& order : orders) {
            namespace cmd = game::cmd;
            const auto& command = order.command;
            std::string fields = std::format(R"("op":{})", command.index());
            if (auto* move = std::get_if<cmd::Move>(&command)) fields = std::format(R"("op":"move","x":{:.2f},"y":{:.2f})", move->x, move->y);
            if (auto* use = std::get_if<cmd::UseSkill>(&command)) {
                const auto target = std::ranges::find_if(world.fight.monsters, [&](const auto& monster) { return use->unit_type == 1 && monster.id == use->unit; });
                if (order.player == leader.id && status.phase == autopilot::Phase::combat && target != world.fight.monsters.end() && target->alive()) {
                    if (target_ != target->id || hp_ != target->hit_points) {
                        target_ = target->id;
                        hp_ = target->hit_points;
                        attempts_ = 0;
                        attacking_ = tick;
                        fighting_ = false;
                    }
                    if (++attempts_ >= 10 && !fighting_ && tick - attacking_ >= 25 * 20) {
                        flag("combat_stall");
                        fighting_ = true;
                    }
                }
                fields = std::format(R"("op":"skill","skill":{},"target":{},"hp":{},"x":{:.2f},"y":{:.2f})",
                    use->skill, use->unit, target == world.fight.monsters.end() ? -1 : target->hit_points, use->x, use->y);
            }
            if (auto* use = std::get_if<cmd::Interact>(&command)) {
                const int fn = std::size_t(use->npc) < world.level->npcs.size() ? world.level->npcs[std::size_t(use->npc)].operate_fn : -1;
                fields = std::format(R"("op":"interact","npc":{},"fn":{})", use->npc, fn);
            }
            if (auto* sell = std::get_if<cmd::Sell>(&command)) {
                fields = std::format(R"("op":"sell","item":{})", sell->item);
                for (const auto& member : world.players) if (member->id == order.player)
                    for (const auto& item : member->character.items)
                        if (item.id == sell->item && world.by_hand.has(item)) flag("protected_sale_order");
            }
            commands.add(std::format(R"({{"player":{},{}}})", order.player, fields));
        }
        const auto line = std::format(
            R"({{"tick":{},"game":{},"area":{},"difficulty":{},"objective":{},"phase":{},"action":{},"deaths":{},"exits":{},"rescue":[{},{},{}],"seals":{},"bosses":{},"flags":{},"heroes":{},"commands":{},"gear":{},"pets":{},"cage":{},"missiles":{},"enemies":{}}})",
            tick, restarts_, area, world.lead().character.header.active_difficulty(), quote(status.objective),
            quote(autopilot::phase_label(status.phase)), int(decision.action), status.deaths, status.chickens,
            world.rescue.state, world.rescue.freed, world.rescue.dead, seals, world.terror.bosses_dead, flags.end(),
            heroes.end(), commands.end(), gear.end(), pets.end(), cage.end(), missiles.end(), enemies.end());
        buffer_.emplace_back(tick, line);
        if (buffer_.size() > 1500) buffer_.pop_front();
        if (sample || incident || tick == focus_) {
            events_ << line << '\n';
            if (incident || milestone || tick % 250 == 0) events_.flush();
        }
        if (incident || tick == focus_) {
            flush_detail();
            until_ = tick + 250;
        } else if (tick <= until_) {
            detail_ << line << '\n';
            written_ = tick;
        }
        if (!events_ || !detail_) throw std::runtime_error("Debug Lab write failed");
        area_ = area;
        objective_ = status.objective;
        freed_ = world.rescue.freed;
        lost_ = world.rescue.dead;
        deaths_ = status.deaths;
        flights_ = status.chickens;
        seals_ = seals;
        entering_ = leaving;
        if (leaving) ++restarts_;
    }

    void finish() {
        if (!events_.is_open()) return;
        flush_detail();
        if (!buffer_.empty()) events_ << std::format(R"({{"end_tick":{}}})", buffer_.back().first) << '\n';
        events_.flush();
        if (!events_ || !detail_) throw std::runtime_error("Debug Lab flush failed");
    }
};
}  // namespace d2d::test::lab
