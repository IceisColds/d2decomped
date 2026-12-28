// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "lay_metrics.hpp"
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>

namespace d2d::timing {
enum Category : std::size_t { pathfinding, targets, gear, monster_ai, missiles, loot, world_tick, snapshot, brain, party, level_load,
    restamp, crowd, crowd_track, collision, auras, states, death_rings, foes, monster_loop, combat, missile_step, rooms, room_sweep, objects, pets, messages, players, fighters, npcs, quests, other, excluded };
using Clock = std::chrono::steady_clock;

struct Meter {
    LayMetrics all_lays, sweep_lays;
    std::array<std::int64_t, excluded> ns{};
    Category current = other;
    Clock::time_point last = Clock::now();

    void change(Category next) {
        const auto now = Clock::now();
        if (current != excluded)
            ns[current] += std::chrono::duration_cast<std::chrono::nanoseconds>(now - last).count();
        last = now;
        current = next;
    }
};

inline thread_local Meter* active = nullptr;

class Scope {
    Meter* meter_ = active;
    Category previous_ = meter_ ? meter_->current : excluded;
public:
    explicit Scope(Category next) {
        // Helpers such as rooms_up may also run during setup or another
        // measured operation. Split only time owned by the world timers.
        if (next >= restamp && next <= quests && previous_ != world_tick
            && (previous_ < restamp || previous_ > quests))
            meter_ = nullptr;
        if (meter_) meter_->change(next);
    }
    void phase(Category next) { if (meter_) meter_->change(next); }
    ~Scope() { if (meter_) meter_->change(previous_); }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};

inline void record_lay(LayMetric metric, std::int64_t amount = 1) {
    if (!active || active->current == excluded) return;
    active->all_lays.values[std::size_t(metric)] += amount;
    if (active->current == room_sweep) active->sweep_lays.values[std::size_t(metric)] += amount;
}

// Inclusive diagnostics leave the existing exclusive category running.
struct LayTimer {
    LayMetric metric;
    Clock::time_point start = Clock::now();
    ~LayTimer() {
        record_lay(metric, std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count());
    }
};

template<class Map>
class LayCheck {
    const Map& level_;
    std::optional<LayImage<Map>> before_;
public:
    explicit LayCheck(const Map& level) : level_(level) {
        if (!active || active->current == excluded) return;
        LayTimer cost{LayMetric::probe_ns};
        Scope pause(excluded);
        before_.emplace(level);
    }
    ~LayCheck() {
        if (!before_) return;
        LayTimer cost{LayMetric::probe_ns};
        bool same;
        {
            Scope pause(excluded);
            same = before_->same(level_);
            before_.reset();
        }
        record_lay(LayMetric::completed);
        if (same) record_lay(LayMetric::identical);
    }
};

class Log {
public:
    std::ofstream output;
    int game = 0;
    explicit Log(const std::filesystem::path& folder) {
        std::filesystem::create_directories(folder);
        output.open(folder / "ticks.csv");
        if (!output) throw std::runtime_error("Cannot create tick log");
        output << "game,tick,area,level,monsters,living,dead,total,pathfinding,targets,gear,monster_ai,missiles,loot,world_tick,snapshot,brain,party,level_load,restamp,crowd,crowd_track,collision,auras,states,death_rings,foes,monster_loop,combat,missile_step,rooms,room_sweep,objects,pets,messages,players,fighters,npcs,quests,other";
        LayMetrics::header(output, "");
        LayMetrics::header(output, "sweep_");
        output << '\n';
    }
    Log() : Log(folder()) {}
    static std::filesystem::path folder() {
        const char* path = std::getenv("D2D_LAB_DIR");
        if (!path || !*path) throw std::runtime_error("Run the profiling target through lab.py");
        return path;
    }
    void finish() {
        output.flush();
        if (!output) throw std::runtime_error("Tick log write failed");
    }
};

class Tick {
    Log& log_;
    int tick_, area_, level_;
    std::size_t monsters_, living_;
    Meter meter_;
public:
    bool leaving = false;
    Tick(Log& log, int tick, int area, int level, std::size_t monsters, std::size_t living)
        : log_(log), tick_(tick), area_(area), level_(level), monsters_(monsters), living_(living) {
        if (active) throw std::logic_error("Nested tick timer");
        active = &meter_;
    }
    Tick(const Tick&) = delete;
    Tick& operator=(const Tick&) = delete;
    ~Tick() {
        meter_.change(excluded);
        active = nullptr;
        std::int64_t total = 0;
        for (auto value : meter_.ns) total += value;
        auto& out = log_.output;
        out << log_.game << ',' << tick_ << ',' << area_ << ',' << level_ << ',' << monsters_
            << ',' << living_ << ',' << (monsters_ - living_) << ',' << total;
        for (auto value : meter_.ns) out << ',' << value;
        meter_.all_lays.write(out);
        meter_.sweep_lays.write(out);
        out << '\n';
        if (leaving) ++log_.game;
    }
};
} // namespace d2d::timing
