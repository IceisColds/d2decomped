// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace d2d::timing {
enum Category : std::size_t { pathfinding, targets, gear, monster_ai, missiles, loot, world_tick, snapshot, brain, party, level_load, other, excluded };
using Clock = std::chrono::steady_clock;

struct Meter {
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
    explicit Scope(Category next) { if (meter_) meter_->change(next); }
    ~Scope() { if (meter_) meter_->change(previous_); }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};

class Log {
public:
    std::ofstream output;
    int game = 0;
    explicit Log(const std::filesystem::path& folder) {
        std::filesystem::create_directories(folder);
        output.open(folder / "ticks.csv");
        if (!output) throw std::runtime_error("Cannot create tick log");
        output << "game,tick,area,level,monsters,total,pathfinding,targets,gear,monster_ai,missiles,loot,world_tick,snapshot,brain,party,level_load,other\n";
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
    std::size_t monsters_;
    Meter meter_;
public:
    bool leaving = false;
    Tick(Log& log, int tick, int area, int level, std::size_t monsters)
        : log_(log), tick_(tick), area_(area), level_(level), monsters_(monsters) {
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
        out << log_.game << ',' << tick_ << ',' << area_ << ',' << level_ << ',' << monsters_ << ',' << total;
        for (auto value : meter_.ns) out << ',' << value;
        out << '\n';
        if (leaving) ++log_.game;
    }
};
} // namespace d2d::timing
