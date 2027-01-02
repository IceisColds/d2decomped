// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// Legacy offline contract. Compare the trace lines with the baseline from the same
// platform and data set. Each digest covers every command since game start.
#include <autopilot.hpp>
#include <character.hpp>
#include <character_store.hpp>
#include <d2s.hpp>
#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <level.hpp>
#include <protocol.hpp>
#include <state_hash.hpp>
#include <world.hpp>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {
using namespace d2d::game;
namespace save = d2d::d2s;
constexpr int kClasses[] = { save::kSorceress, save::kPaladin, save::kBarbarian, save::kNecromancer, save::kAmazon };
constexpr const char* kNames[] = { "Lyra", "Galen", "Rurik", "Nox", "Kira" };

struct Trace {
    std::uint64_t digest = 14695981039346656037ULL;
    void byte(std::uint8_t value) { digest = (digest ^ value) * 1099511628211ULL; }
    void word(std::uint64_t value) {
        for (int shift = 0; shift < 64; shift += 8) byte(std::uint8_t(value >> shift));
    }
    void record(const Order& order) {
        word(std::uint64_t(order.player));
        const auto bytes = encode(order.command);
        if (bytes.empty()) throw std::runtime_error("missing command encoding");
        word(bytes.size());
        for (const auto value : bytes) byte(value);
    }
};

void replay(const char* root, const std::filesystem::path& patch, int seed) {
    auto data = load_game_data(root, patch, seed);
    if (!data) throw std::runtime_error("game data unavailable");
    set_map_seed(*data, seed, 0);
    d2d::rules::Rng random(seed);
    World world(&*data, -1, -1);
    std::array<d2d::autopilot::Brain, std::size(kClasses)> brains;
    for (std::size_t slot = 0; slot < brains.size(); ++slot) {
        auto fresh = new_character(*data, kClasses[slot], kNames[slot], false, true, random);
        Character hero;
        hero.character_class = kClasses[slot];
        hero.name = kNames[slot];
        hero.header = std::move(fresh.header);
        hero.items = std::move(fresh.items);
        hero.stats = fresh.stats;
        hero.fresh = hero.expansion = true;
        hero.panel = panel_stats(*data, hero.header, hero.items, hero.stats);
        if (slot == 0) world.enter(std::move(hero));
        else world.join(hero).offline_follower = true;
    }
    brains.front().set_enabled(true);
    constexpr std::uint32_t start = 60 * kTickMs;
    Trace trace;
    int leader_orders = 0, follower_orders = 0, casts = 0;
    for (int tick = 0; tick < 6000; ++tick) {
        const bool paused = tick >= 1500 && tick < 1550;
        if (tick == 1500 || tick == 1550) brains.front().set_paused(paused);
        std::vector<Order> orders;
        trace.word(std::uint64_t(tick));
        if (paused) world.lead().autopiloted = false;
        else {
            auto decision = brains.front().tick_party(world);
            if (decision.action != d2d::autopilot::ClientAction::none) throw std::runtime_error("unexpected session action");
            for (auto& command : decision.commands) orders.push_back({ world.lead().id, std::move(command) });
        }
        leader_orders += int(orders.size());
        for (std::size_t slot = 1; slot < brains.size(); ++slot) {
            const auto offset = orders.size();
            auto& member = *world.players.at(slot);
            brains[slot].assist(world, member, orders);
            if (world.actor != &world.lead()) throw std::runtime_error("actor leaked");
            for (auto index = offset; index < orders.size(); ++index) {
                if (orders[index].player != member.id) throw std::runtime_error("wrong assistant recipient");
                ++follower_orders;
            }
        }
        trace.word(orders.size());
        for (const auto& order : orders) {
            trace.record(order);
            if (std::holds_alternative<cmd::UseSkill>(order.command)) ++casts;
        }
        const auto now = start + std::uint32_t(tick) * kTickMs;
        world.tick(orders, now + kTickMs, now);
        if ((tick + 1) % 500 == 0) {
            const auto state = hash_state(world, *data, start, tick + 1);
            std::printf("TRACE %d %d %d %d %d %d %016llx %016llx\n", seed, tick + 1, world.level->id, leader_orders, follower_orders, casts,
                        static_cast<unsigned long long>(trace.digest), static_cast<unsigned long long>(state.fnv));
        }
    }
    if (!leader_orders || !follower_orders || !casts) throw std::runtime_error("inactive replay");
}
}  // namespace

int main() try {
    const auto* root = std::getenv("D2_MPQ_DIR");
    if (!root || !std::filesystem::exists(std::filesystem::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const auto* patch = std::getenv("D2_PATCH_INSTALLER");
    for (const int seed : { 4660, 12345 }) replay(root, patch ? std::filesystem::path(patch) : std::filesystem::path{}, seed);
} catch (const std::exception& error) {
    std::fprintf(stderr, "follower replay: %s\n", error.what());
    return 1;
}
