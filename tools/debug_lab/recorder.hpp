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
    for (unsigned char c : value) {
        if (c < 32) out += std::format("\\u{:04x}", c);
        else {
            if (c == '"' || c == '\\') out += '\\';
            out += char(c);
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
    void observe(const World& w, int tick, const autopilot::Decision& decision, const std::vector<game::Order>& orders = {}) {
        if (!events_.is_open()) return;
        const auto& status = decision.status;
        const int area = w.level->id;
        const bool changed = entering_ || area != area_;
        const bool milestone = changed || objective_ != status.objective;
        if (milestone) since_ = tick;
        const bool leaving = decision.action != autopilot::ClientAction::none;
        const bool sample = milestone || leaving || tick % 25 == 0;
        Array flags, heroes, commands, pets, missiles, cage, gear, enemies;
        bool incident = false;
        const auto flag = [&](std::string_view name) { flags.add(quote(name)); incident = true; };
        if (!entering_ && w.rescue.dead > lost_) flag("prisoner_loss");
        if (!entering_ && w.rescue.freed > freed_) flag("prisoner_freed");
        if (status.deaths > deaths_) flag("death");
        if (tick - since_ == 25 * 180) flag("objective_stall");
        const int seals = int(std::ranges::count(w.terror.seals, true));
        if (!entering_ && seals > seals_) flag("seal_opened");
        if (changed) doors_.clear();
        if (entering_) disabled_.clear();
        const bool highlands = area == rules::level_ids::kFrigidHighlands;
        for (const auto& p : w.players) {
            const auto& ch = p->character;
            heroes.add(std::format(R"({{"id":{},"name":{},"class":{},"x":{:.2f},"y":{:.2f},"area":{},"hp":{},"max_hp":{},"mana":{},"level":{},"ghost":{}}})",
                p->id, quote(ch.name), ch.header.cls, p->player.x, p->player.y, p->on_level ? p->on_level->id : area,
                ch.stats.fixed(d2s::kLife), ch.stats.fixed(d2s::kMaxLife), ch.stats.fixed(d2s::kMana), ch.stats.get(d2s::kLevel), bool(p->ghost)));
            if (sample || tick == focus_) {
                std::vector<int> inactive;
                for (const auto& item : ch.items) {
                    if (item.location != d2s::item_location::kEquipped || item.slot > d2s::body_location::kLast) continue;
                    const bool active = game::gear_active(item);
                    if (!active) inactive.push_back(item.id);
                    gear.add(std::format(R"([{}, {}, {}, {}, {}])", p->id, item.slot, item.id, quote(item.code), active));
                }
                const auto old = disabled_.find(p->id);
                if (old != disabled_.end() && std::ranges::any_of(inactive, [&](int id) { return !std::ranges::contains(old->second, id); }))
                    flag("gear_inactive");
                disabled_[p->id] = std::move(inactive);
            }
            for (const auto& pet : p->pets) {
                if (!pet.monster.alive()) continue;
                pets.add(std::format(R"([{}, {}, {}, {}, {}, {:.2f}, {:.2f}])", p->id, pet.monster.id, pet.skill, pet.target,
                                     pet.shots, pet.monster.unit.x, pet.monster.unit.y));
            }
        }
        if (sample || tick == focus_ || incident) {
            int nearby = 0;
            for (const auto& m : w.fight.monsters) {
                if (!m.alive() || m.align != 0 || std::hypot(m.unit.x - w.lead().player.x, m.unit.y - w.lead().player.y) > 24.f) continue;
                if (++nearby > 48) break;
                enemies.add(std::format(R"([{}, {}, {:.2f}, {:.2f}, {}])", m.id, m.type, m.unit.x, m.unit.y, m.hit_points));
            }
        }
        if (highlands) {
            for (const auto& m : w.fight.monsters) {
                if (std::size_t(m.type) >= w.game_data->monsters.types.size()) continue;
                const int base = w.game_data->monsters.types[std::size_t(m.type)].base;
                const bool door = base == rules::RescueQuest::kDoor;
                if (!door && base != rules::RescueQuest::kPrisoner) continue;
                if (door) {
                    if (doors_[m.id] > 0 && !m.alive()) flag("door_broken");
                    doors_[m.id] = m.alive() ? 1 : 0;
                }
                cage.add(std::format(R"([{}, {}, {:.2f}, {:.2f}, {}])", quote(door ? "door" : "prisoner"), m.id, m.unit.x, m.unit.y, m.hit_points));
            }
            int count = 0;
            for (const auto& shot : w.fight.missiles) {
                if (!shot.friendly || shot.visual_only) continue;
                if (++count > 64) break;
                missiles.add(std::format(R"([{}, {}, {}, {:.2f}, {:.2f}])", shot.caster, shot.pet, shot.last_hit, shot.x, shot.y));
            }
        }
        const auto& leader = w.lead();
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
            const auto& c = order.command;
            std::string fields = std::format(R"("op":{})", c.index());
            if (auto* move = std::get_if<cmd::Move>(&c)) fields = std::format(R"("op":"move","x":{:.2f},"y":{:.2f})", move->x, move->y);
            if (auto* use = std::get_if<cmd::UseSkill>(&c)) {
                const auto target = std::ranges::find_if(w.fight.monsters, [&](const auto& m) { return use->unit_type == 1 && m.id == use->unit; });
                if (order.player == leader.id && status.phase == autopilot::Phase::combat && target != w.fight.monsters.end() && target->alive()) {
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
                    use->skill, use->unit, target == w.fight.monsters.end() ? -1 : target->hit_points, use->x, use->y);
            }
            if (auto* use = std::get_if<cmd::Interact>(&c)) {
                const int fn = std::size_t(use->npc) < w.level->npcs.size() ? w.level->npcs[std::size_t(use->npc)].operate_fn : -1;
                fields = std::format(R"("op":"interact","npc":{},"fn":{})", use->npc, fn);
            }
            if (auto* sell = std::get_if<cmd::Sell>(&c)) {
                fields = std::format(R"("op":"sell","item":{})", sell->item);
                for (const auto& p : w.players) if (p->id == order.player)
                    for (const auto& item : p->character.items)
                        if (item.id == sell->item && w.by_hand.has(item)) flag("protected_sale_order");
            }
            commands.add(std::format(R"({{"player":{},{}}})", order.player, fields));
        }
        const auto line = std::format(
            R"({{"tick":{},"game":{},"area":{},"difficulty":{},"objective":{},"phase":{},"action":{},"deaths":{},"exits":{},"rescue":[{},{},{}],"seals":{},"bosses":{},"flags":{},"heroes":{},"commands":{},"gear":{},"pets":{},"cage":{},"missiles":{},"enemies":{}}})",
            tick, restarts_, area, w.lead().character.header.active_difficulty(), quote(status.objective),
            quote(autopilot::phase_label(status.phase)), int(decision.action), status.deaths, status.chickens,
            w.rescue.state, w.rescue.freed, w.rescue.dead, seals, w.terror.bosses_dead, flags.end(),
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
        freed_ = w.rescue.freed;
        lost_ = w.rescue.dead;
        deaths_ = status.deaths;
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
