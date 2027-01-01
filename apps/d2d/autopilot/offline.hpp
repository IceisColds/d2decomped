// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "autopilot/bonds.hpp"
#include "autopilot/camp_gear.hpp"
#include "autopilot/camp_journal.hpp"
#include "autopilot/living_towns.hpp"
#include "autopilot/memories.hpp"
#include "autopilot/town_stories.hpp"
#include "render/canvas.hpp"

#include <autopilot.hpp>
#include <character_store.hpp>
#include <independent_party.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace d2d::client {

struct Scene;
struct Unit;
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
        { "Galen", 3, true }, { "Rurik", 4, true }, { "Nox", 2, false }, { "Kira", 0, false },
        { "Rowan", 5, true }, { "Vex", 6, true }, { "Ember", 1, false },
    }};
    // fixed: the --offline-party game (Lyra leads, saves in its own folder). Else any local softcore
    // expansion hero may lead: `available` lets the Party button open the roster, `enabled` once a hero joined.
    bool fixed = false, available = false, enabled = false, open = false;
    d2d::autopilot::IndependentParty independent;
    living::Bonds bonds;
    living::Stories stories;
    living::Memories memories;
    std::string message;
    // A new game: the leader's roster (read once per leader), its heroes joined. Off for other games.
    void enter(ClientSession& session);
    void leave();
    void tick(d2d::game::World& world, std::vector<d2d::game::Order>& orders);
    void pose(const ClientSession& session, std::vector<Unit>& units);
    void draw(const Canvas& framebuffer, const ClientSession& session, int mouse_x, int mouse_y) const;
    bool inspect(const ClientSession& session, int hovered);
    void reset_camp() { selected_ = -1; history_.shown = personal_.shown = false; }
    void click(ClientSession& session, int mouse_x, int mouse_y);
    static d2d::game::Character load(const Scene& scene, const std::filesystem::path& directory, const std::string& name,
                                     int cls, d2d::rules::Rng& rng);
private:
    living::Town town_{ .enabled = true };
    void rest(const d2d::game::World& world, bool orders);
    void select(const ClientSession& session, int index);
    void equipment(ClientSession& session, int x, int y);
    camp::Fitting fitting_;
    camp::History history_;
    camp::Journal personal_;
    int selected_ = -1;
    std::string leader_;                      // whose roster `slots` holds
    d2d::game::CharacterStore store_;         // where the heroes are saved
    void join(ClientSession& session, Slot& slot);
    void store(const ClientSession& session);
};

}  // namespace d2d::client
