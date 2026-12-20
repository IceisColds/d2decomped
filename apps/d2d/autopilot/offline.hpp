// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <autopilot.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace d2d::client {

struct Scene;
struct ClientSession;

struct OfflineParty {
    struct Slot {
        const char* name;
        int cls;
        bool active;
        d2d::autopilot::Build build = d2d::autopilot::Build::automatic;
        int player = -1;
        std::unique_ptr<d2d::autopilot::Brain> brain;
    };
    std::array<Slot, 7> slots{{
        { "Galen", 3, true }, { "Rurik", 4, true }, { "Nox", 2, true }, { "Kira", 0, true },
        { "Rowan", 5, false }, { "Vex", 6, false }, { "Ember", 1, false },
    }};
    bool enabled = false, open = false;
    std::string message;
    void enter(ClientSession& session);
    void tick(d2d::game::World& world, std::vector<d2d::game::Order>& orders);
    void draw(std::vector<std::uint8_t>& framebuffer, const ClientSession& session) const;
    void click(ClientSession& session, int mouse_x, int mouse_y);
    static d2d::game::Character load(const Scene& scene, const std::filesystem::path& directory, const std::string& name,
                                     int cls, d2d::rules::Rng& rng);
private:
    void join(ClientSession& session, Slot& slot);
    void store(const ClientSession& session);
};

}  // namespace d2d::client
