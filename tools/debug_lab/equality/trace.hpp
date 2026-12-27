// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "state.hpp"

namespace d2d::test::equality {

class Trace {
    std::filesystem::path folder;
    std::ofstream output;
    int focus = -1;
    int gameNumber = 0;
    int count = 0;
public:
    Trace() {
        const auto* path = std::getenv("D2D_LAB_DIR");
        if (!path || !*path) throw std::runtime_error("Set D2D_LAB_DIR via lab.py or compare.py save");
        folder = path;
        if (const auto* selected = std::getenv("D2D_VERIFY_TICK"); selected && *selected) focus = std::stoi(selected);
        output.exceptions(std::ios::badbit | std::ios::failbit);
        output.open(folder / "state.part");
        output << "game,tick,map_seed,game_seed";
        for (const auto name : Frame::names) output << ',' << name;
        output << '\n';
    }
    void write(int tick, unsigned mapSeed, unsigned gameSeed, bool leaving, const auto& collect) {
        if (tick != count++) throw std::runtime_error("Nonconsecutive verification tick");
        std::ofstream detail;
        if (tick == focus) {
            detail.exceptions(std::ios::badbit | std::ios::failbit);
            detail.open(folder / ("detail-" + std::to_string(tick) + ".tsv"));
        }
        Frame frame(tick == focus ? &detail : nullptr);
        collect(frame);
        if (tick == focus) detail.close();
        output << gameNumber << ',' << tick << ',' << mapSeed << ',' << gameSeed << std::hex;
        for (const auto* group : frame.groups) output << ',' << group->value;
        output << std::dec << '\n';
        if (leaving) ++gameNumber;
    }
    void record(const game::World& world, int tick, const autopilot::Decision& decision,
                const std::vector<game::Order>& orders = {}) {
        const auto& data = *world.game_data;
        const bool leaving = decision.action != autopilot::ClientAction::none;
        write(tick, data.map_seed, data.game_seed.value_or(data.map_seed), leaving, [&](Frame& frame) {
            frame.capture(world);
            auto& commands = frame.commands;
            commands.fields("action", decision.action, orders.size());
            for (const auto& order : orders) {
                commands.unit(order.player);
                commands.fields("opcode", order.command.index());
                commands.list("wire", game::encode(order.command));
            }
            if (leaving)
                for (const auto& command : decision.commands) commands.list("exit_command", game::encode(command));
        });
    }
    // Every level under way is done before the tick that takes them in, or how busy the machine is would show.
    static void settle(const game::World& world) {
        if (const auto& builder = world.game_data->builder)
            for (const auto& [number, job] : builder->jobs) job.wait();
    }
    void finish() {
        output.close();
        std::filesystem::rename(folder / "state.part", folder / "state.csv");
    }
};
} // namespace d2d::test::equality
