// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// A five-hero offline party starts in Harrogath on Normal with Acts 1-4
// done, and has to finish the Ancients, Baal, and the move to Nightmare.
// By default only the quest-order probes run; `test_offline_act5 <hours>`
// (1-24, eight took a night) plays the party through.

#include "../case_input.hpp"

#include <autopilot.hpp>
#include <character.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <inventory.hpp>
#include <item_gen.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <log.hpp>
#include <quests.hpp>
#include <quests_act5.hpp>
#include <wear.hpp>
#include <world.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace d2d::game;

namespace {

constexpr int kSeed = 4660;
constexpr int kStartLevel = 38;
constexpr int kStallTicks = 3000;          // two minutes with the same objective

void mark_acts_done(Character& character) {
    auto& bits = character.header.quests[0];
    for (int quest = 1; quest <= 0x1b; ++quest) {
        d2d::rules::quest::set(bits, quest, 0);
        d2d::rules::quest::set(bits, quest, 13);
    }
}

void light_act_waypoints(const GameData& data, Character& character) {
    for (int act = 0; act < 4; ++act)
        for (const auto& entry : data.waypoint_levels[std::size_t(act)])
            if (const int index = waypoint_index(data, entry.level); index >= 0 && index < 40)
                character.header.waypoints[0][std::size_t(index >> 3)] |= std::uint8_t(1 << (index & 7));
}

bool known_code(const GameData& data, std::string_view code) {
    return data.rules.item_base.find(std::string(code)) != data.rules.item_base.end();
}

d2d::d2s::Item make_piece(const GameData& data, std::string_view code, d2d::rules::Rng& rng) {
    auto item = d2d::rules::generate_item(data.rules, std::string(code), kStartLevel, 6, rng, nullptr, nullptr, false, 0, 0, false,
                                          d2d::rules::kNoEthereal);
    item.identified = true;
    if (item.max_durability > 0) item.durability = item.max_durability;
    return item;
}

void wear_piece(const GameData& data, Character& character, d2d::d2s::Item item, int slot) {
    item.location = d2d::d2s::item_location::kEquipped;
    item.slot = slot;
    item.column = 0;
    item.row = 0;
    character.items.push_back(std::move(item));
    character.panel = panel_stats(data, character.header, character.items, character.stats);
}

bool try_wear(const GameData& data, Character& character, std::span<const std::string_view> codes, int slot, d2d::rules::Rng& rng) {
    const auto worn_by = wearer(data, character.character_class, character.items, character.stats);
    for (const auto code : codes) {
        if (!known_code(data, code)) continue;
        auto item = make_piece(data, code, rng);
        if (!d2d::rules::can_wear(data.rules, item, slot, worn_by, required_level(data, item, character.character_class))) continue;
        std::erase_if(character.items, [slot](const d2d::d2s::Item& worn) {
            return worn.location == d2d::d2s::item_location::kEquipped && worn.slot == slot;
        });
        wear_piece(data, character, std::move(item), slot);
        return true;
    }
    return false;
}

void stash_piece(const GameData& data, Character& character, std::span<const std::string_view> codes, d2d::rules::Rng& rng) {
    for (const auto code : codes) {
        if (!known_code(data, code)) continue;
        auto item = make_piece(data, code, rng);
        item.location = d2d::d2s::item_location::kStored;
        item.panel = d2d::d2s::item_panel::kInventory;
        item.column = 0;
        item.row = 0;
        character.items.push_back(std::move(item));
        return;
    }
}

void dress_hero(const GameData& data, Character& character, d2d::rules::Rng& rng) {
    static constexpr std::array<std::string_view, 8> kHelms{ "xhl", "hlm", "fhl", "ghm", "bhm", "msk", "cap", "skp" };
    static constexpr std::array<std::string_view, 11> kArmors{ "xui", "xlt", "xng", "xrs", "xcl", "xhn", "brs", "chn", "scl", "lea", "qlt" };
    static constexpr std::array<std::string_view, 6> kGloves{ "xtg", "vgl", "mgl", "tgl", "hgl", "lgl" };
    static constexpr std::array<std::string_view, 6> kBoots{ "xtb", "vbt", "mbt", "tbt", "hbt", "lbt" };
    static constexpr std::array<std::string_view, 4> kBelts{ "ztb", "tbl", "hbl", "lbl" };
    static constexpr std::array<std::string_view, 6> kAmazon{ "amc", "8lx", "lbw", "cbw", "hbw", "sbw" };
    static constexpr std::array<std::string_view, 6> kSorceress{ "ob1", "ob2", "ob3", "cst", "lst", "sst" };
    static constexpr std::array<std::string_view, 5> kNecromancer{ "9wn", "ywn", "bwn", "wnd", "tomb" };
    static constexpr std::array<std::string_view, 6> kPaladin{ "9ls", "9ss", "lsd", "bsd", "scm", "ssd" };
    static constexpr std::array<std::string_view, 10> kBarbarian{ "9bt", "9ga", "btx", "gix", "2hs", "bsd", "bax", "lax", "axe", "hax" };
    static constexpr std::array<std::string_view, 5> kPaladinShield{ "paf", "pa4", "pa3", "kit", "buc" };
    static constexpr std::array<std::string_view, 5> kCasterShield{ "xuc", "kit", "bsh", "spk", "buc" };
    try_wear(data, character, kHelms, d2d::d2s::body_location::kHead, rng);
    try_wear(data, character, kArmors, d2d::d2s::body_location::kTorso, rng);
    try_wear(data, character, kGloves, d2d::d2s::body_location::kGloves, rng);
    try_wear(data, character, kBoots, d2d::d2s::body_location::kFeet, rng);
    if (const auto belt = std::ranges::find_if(character.items, [](const d2d::d2s::Item& item) {
            return item.location == d2d::d2s::item_location::kEquipped && item.slot == d2d::d2s::body_location::kBelt;
        }); belt == character.items.end())
        try_wear(data, character, kBelts, d2d::d2s::body_location::kBelt, rng);
    std::span<const std::string_view> weapons = kBarbarian;
    if (character.character_class == d2d::d2s::kAmazon) weapons = kAmazon;
    else if (character.character_class == d2d::d2s::kSorceress) weapons = kSorceress;
    else if (character.character_class == d2d::d2s::kNecromancer) weapons = kNecromancer;
    else if (character.character_class == d2d::d2s::kPaladin) weapons = kPaladin;
    if (!try_wear(data, character, weapons, d2d::d2s::body_location::kRightArm, rng))
        stash_piece(data, character, weapons, rng);
    stash_piece(data, character, kArmors, rng);
    if (character.character_class == d2d::d2s::kPaladin)
        try_wear(data, character, kPaladinShield, d2d::d2s::body_location::kLeftArm, rng);
    else if (character.character_class == d2d::d2s::kSorceress || character.character_class == d2d::d2s::kNecromancer)
        try_wear(data, character, kCasterShield, d2d::d2s::body_location::kLeftArm, rng);
    else if (character.character_class == d2d::d2s::kAmazon)
        stash_piece(data, character, std::array<std::string_view, 1>{ "aqv" }, rng);
    character.panel = panel_stats(data, character.header, character.items, character.stats);
}

Character make_hero(const GameData& data, int character_class, const char* name, d2d::rules::Rng& rng) {
    auto fresh = new_character(data, character_class, name, false, true, rng);
    Character character;
    character.name = name;
    character.character_class = character_class;
    character.header = std::move(fresh.header);
    character.stats = fresh.stats;
    character.items = std::move(fresh.items);
    d2d::rules::gain_exp(character.stats, data.exp_next[std::size_t(kStartLevel - 1)], data.exp_next,
                         data.class_gains[std::size_t(character_class)], data.max_level);
    character.header.level = std::uint8_t(kStartLevel);
    character.stats.values[d2d::d2s::kGold] = 20000;
    character.stats.values[d2d::d2s::kGoldBank] = std::int64_t(kStartLevel) * kStartLevel * 100;
    for (int index = 0; index < 3; ++index)
        character.header.difficulty[std::size_t(index)] = std::uint8_t(index == 0 ? 0x80 | 4 : 0);
    mark_acts_done(character);
    light_act_waypoints(data, character);
    dress_hero(data, character, rng);
    character.fresh = false;
    character.expansion = true;
    return character;
}

void place_followers(World& world) {
    for (const auto& player : world.players)
        player->offline_follower = player.get() != &world.lead();
    for (std::size_t slot = 1; slot < world.players.size(); ++slot) {
        auto& member = *world.players[slot];
        std::tie(member.player.x, member.player.y) = world.level->nearest_free(world.lead().player.x + float(slot), world.lead().player.y);
        member.target_x = member.player.x;
        member.target_y = member.player.y;
    }
}

int ghosts_now(const World& world) {
    int ghosts = 0;
    for (const auto& player : world.players) ghosts += int(player->ghost);
    return ghosts;
}

void note(std::FILE* progress, const char* line) {
    std::fputs(line, stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
    if (progress) {
        std::fputs(line, progress);
        std::fputc('\n', progress);
        std::fflush(progress);
    }
}

}  // namespace

int main(int argc, char** argv) try {
    namespace fs = std::filesystem;
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) {
        std::printf("SKIP: no d2data.mpq (D2_MPQ_DIR)\n");
        return D2D_TEST_SKIPPED;
    }
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, kSeed);
    assert(data);
    if (!data->patched) {
        std::printf("SKIP: these checks are 1.14d's (set D2_PATCH_INSTALLER)\n");
        return D2D_TEST_SKIPPED;
    }

    d2d::log::set_level(d2d::log::Level::warning);
    {
        const int door_row = int(data->mon_bin[std::size_t(d2d::rules::RescueQuest::kDoor)]);
        const int prisoner_row = int(data->mon_bin[std::size_t(d2d::rules::RescueQuest::kPrisoner)]);
        const auto& door = data->monsters.types[std::size_t(door_row)];
        const auto& prisoner = data->monsters.types[std::size_t(prisoner_row)];
        std::printf("prisondoor row %d align %d killable %d; prisoner row %d align %d killable %d\n",
                    door_row, door.align, int(door.killable), prisoner_row, prisoner.align, int(prisoner.killable));
        std::fflush(stdout);
        d2d::rules::Rng probe_rng(kSeed);
        World probe(&*data, -1, -1);
        probe.enter(make_hero(*data, 1, "Lyra", probe_rng));
        if (probe.level->id != d2d::rules::level_ids::kHarrogath) {
            const Level* town = data->level(d2d::rules::level_ids::kHarrogath);
            assert(town);
            probe.arrive(town, town->start.first, town->start.second, "Harrogath");
        }
        auto& bits = probe.lead().character.header.quests[0];
        d2d::rules::quest::set(bits, d2d::rules::SiegeQuest::kQuest, 5);
        probe.siege.state = 5;
        probe.act5_chain();
        const auto step = d2d::autopilot::next_errand(probe, [](const d2d::autopilot::Errand&) { return false; });
        std::printf("after siege: %.*s quest %d kind %d\n", int(step.label.size()), step.label.data(), step.quest, int(step.kind));
        std::fflush(stdout);
        assert(step.quest == d2d::rules::RescueQuest::kQuest);
        d2d::rules::quest::set(bits, d2d::rules::RescueQuest::kQuest, 0);
        d2d::rules::quest::set(bits, d2d::rules::PrisonQuest::kQuest, 0);
        d2d::rules::quest::set(bits, d2d::rules::BetrayalQuest::kQuest, 0);
        d2d::rules::quest::set(bits, d2d::rules::RiteQuest::kQuest, 0);
        probe.act5_join();
        const auto after_rite = d2d::autopilot::next_errand(probe, [](const d2d::autopilot::Errand&) { return false; });
        std::printf("after rite: %.*s quest %d kind %d prison %d\n", int(after_rite.label.size()), after_rite.label.data(),
                    after_rite.quest, int(after_rite.kind), probe.prison.state);
        std::fflush(stdout);
        assert(after_rite.quest == d2d::rules::EveQuest::kQuest);
        assert(after_rite.label != "Frozen Anya");
    }
    if (argc < 2) return 0;
    const int hours = int(d2d::test::arg_in(argv[1], 1, 24));
    const int limit = hours * 60 * 60 * 25;
    std::FILE* progress = nullptr;
    if (const char* user = std::getenv("D2D_USER_DIR"); user && *user) {
        const auto path = fs::path(user) / "act5-progress.txt";
        progress = std::fopen(path.string().c_str(), "w");
    }
    d2d::rules::Rng rng(kSeed);
    set_map_seed(*data, kSeed, 0);
    World world(&*data, -1, -1);
    world.enter(make_hero(*data, 1, "Lyra", rng));
    world.join(make_hero(*data, 3, "Galen", rng));
    world.join(make_hero(*data, 4, "Rurik", rng));
    world.join(make_hero(*data, 2, "Nox", rng));
    world.join(make_hero(*data, 0, "Kira", rng));
    world.act_as(world.lead());
    assert(world.players.size() == 5);
    if (world.level->id != d2d::rules::level_ids::kHarrogath) {
        const Level* town = data->level(d2d::rules::level_ids::kHarrogath);
        assert(town);
        world.arrive(town, town->start.first, town->start.second, "Harrogath");
    }
    place_followers(world);
    for (const auto& player : world.players) {
        assert(player->character.stats.get(d2d::d2s::kLevel) == kStartLevel);
        assert(player->character.stats.get(d2d::d2s::kStatPts) > 0);
        assert(player->character.stats.get(d2d::d2s::kSkillPts) > 0);
        assert(player->character.header.active_difficulty() == 0);
        std::printf("  %s class %d statpts %lld skillpts %lld items %zu\n", player->character.name.c_str(),
                    player->character.character_class,
                    static_cast<long long>(player->character.stats.get(d2d::d2s::kStatPts)),
                    static_cast<long long>(player->character.stats.get(d2d::d2s::kSkillPts)),
                    player->character.items.size());
        for (const auto& item : player->character.items)
            if (item.location == d2d::d2s::item_location::kEquipped)
                std::printf("    worn slot %d %s q%d\n", item.slot, item.code.c_str(), item.quality);
    }

    std::array<d2d::autopilot::Brain, 5> brains;
    brains.front().set_enabled(true);
    std::uint32_t now = 60 * kTickMs;
    int restarts = 0;
    int last_area = world.level->id;
    std::string last_objective;
    int objective_since = 0;
    bool saw_ancients = false, saw_baal = false, saw_next = false, stalling = false;
    int deaths = 0, last_ghosts = 0;
    std::printf("start area %d level %d\n", world.level->id, kStartLevel);
    std::fflush(stdout);

    for (int tick = 0; tick < limit; ++tick, now += kTickMs) {
        auto decision = brains.front().tick_party(world);
        const std::string& objective = decision.status.objective;
        if (objective.find("Ancient") != std::string::npos) saw_ancients = true;
        if (objective.find("Baal") != std::string::npos || objective.find("Throne") != std::string::npos) saw_baal = true;
        if (tick == 0 || last_area != world.level->id || last_objective != objective || tick % 1500 == 0) {
            const auto& bits = world.lead().character.header.quests[0];
            char line[448];
            std::snprintf(line, sizeof line,
                          "Tick %d level %d area %d diff %d ghosts %d wp113 %d ice %d rescue %d/%d/%d prison %d/%d/%d betrayal %d rite %d/%d/%d/%d objective %s",
                          tick, int(world.lead().character.stats.get(d2d::d2s::kLevel)), world.level->id,
                          world.lead().character.header.active_difficulty(), ghosts_now(world),
                          int(world.lead().character.header.waypoint(0, d2d::game::waypoint_index(*data, 113))),
                          int(std::ranges::contains(world.lead().character.items, std::string("ice"), &d2d::d2s::Item::code)),
                          world.rescue.state, world.rescue.freed, world.rescue.dead, world.prison.state,
                          int(d2d::rules::quest::bit(bits, d2d::rules::PrisonQuest::kQuest, 0)),
                          int(d2d::rules::quest::bit(bits, d2d::rules::PrisonQuest::kQuest, 1)),
                          world.betrayal.state, world.rite.state,
                          int(d2d::rules::quest::bit(bits, d2d::rules::RiteQuest::kQuest, 0)),
                          int(d2d::rules::quest::bit(bits, d2d::rules::RiteQuest::kQuest, 2)),
                          int(d2d::rules::quest::bit(bits, d2d::rules::RiteQuest::kQuest, 3)),
                          objective.c_str());
            note(progress, line);
        }
        if (last_area == world.level->id && last_objective == objective) {
            if (tick - objective_since == kStallTicks) {
                stalling = true;
                char line[192];
                std::snprintf(line, sizeof line, "Stall: area %d objective %s for %d ticks, restarts %d",
                              world.level->id, objective.c_str(), kStallTicks, restarts);
                note(progress, line);
            }
        } else {
            if (stalling) {
                char line[192];
                std::snprintf(line, sizeof line, "Stall ended: area %d objective %s lasted %d ticks, restarts %d",
                              last_area, last_objective.c_str(), tick - objective_since, restarts);
                note(progress, line);
            }
            stalling = false;
            last_area = world.level->id;
            last_objective = objective;
            objective_since = tick;
        }
        const int ghosts = ghosts_now(world);
        if (ghosts > last_ghosts) deaths += ghosts - last_ghosts;
        last_ghosts = ghosts;

        if (decision.action != d2d::autopilot::ClientAction::none) {
            const bool next = decision.action == d2d::autopilot::ClientAction::next_difficulty;
            {
                char line[192];
                std::snprintf(line, sizeof line, "Restart at tick %d area %d objective %s action %s", tick, world.level->id,
                              objective.c_str(), next ? "next_difficulty" : "save_and_restart");
                note(progress, line);
            }
            const int playing = world.lead().character.header.active_difficulty();
            int difficulty = playing;
            if (next) ++difficulty;
            else if (decision.action == d2d::autopilot::ClientAction::previous_difficulty) --difficulty;
            else assert(decision.action == d2d::autopilot::ClientAction::save_and_restart);
            // Followers save in the game they leave; World::join moves them to the leader's difficulty.
            std::vector<Character> saved;
            saved.reserve(world.players.size());
            for (const auto& member : world.players) {
                world.act_as(*member);
                saved.push_back(d2d::autopilot::rejoining_member(world, member.get() == &world.lead() ? difficulty : playing));
            }
            world.act_as(world.lead());
            set_map_seed(*data, kSeed, difficulty);
            world.enter(saved.front());
            brains.front().new_game();
            for (std::size_t slot = 1; slot < saved.size(); ++slot) {
                world.join(saved[slot]).offline_follower = true;
                brains[slot] = d2d::autopilot::Brain{};
            }
            ++restarts;
            last_area = world.level->id;
            last_objective.clear();
            objective_since = tick;
            stalling = false;
            last_ghosts = ghosts_now(world);
            if (next) {
                saw_next = true;
                {
                    char line[192];
                    std::snprintf(line, sizeof line, "next_difficulty: area %d difficulty %d players %zu", world.level->id,
                                  world.lead().character.header.active_difficulty(), world.players.size());
                    note(progress, line);
                }
                for (const auto& player : world.players) {
                    char line[192];
                    std::snprintf(line, sizeof line, "  %s area %d diff %d act %d waypoint0 %d", player->character.name.c_str(),
                                  player->on_level ? player->on_level->id : world.level->id,
                                  player->character.header.active_difficulty(),
                                  player->character.header.active_act(),
                                  int(player->character.header.waypoint(1, 0)));
                    note(progress, line);
                }
                break;
            }
            continue;
        }

        std::vector<Order> orders;
        for (auto& command : decision.commands) orders.push_back({ world.lead().id, std::move(command) });
        for (std::size_t slot = 1; slot < brains.size(); ++slot) {
            brains[slot].assist(world, *world.players[slot], orders);
            assert(world.actor == &world.lead());
        }
        world.tick(orders, now + kTickMs, now);
    }

    int nightmare = 0;
    for (const auto& player : world.players)
        if (player->character.header.active_difficulty() == 1) ++nightmare;
    {
        char line[256];
        std::snprintf(line, sizeof line,
                      "done: area %d difficulty %d restarts %d ancients %d baal %d next %d nightmare %d/%zu deaths %d last %s",
                      world.level->id, world.lead().character.header.active_difficulty(), restarts,
                      int(saw_ancients), int(saw_baal), int(saw_next), nightmare, world.players.size(), deaths,
                      last_objective.c_str());
        note(progress, line);
    }
    if (stalling) {
        char line[192];
        std::snprintf(line, sizeof line, "Stall still open: area %d objective %s, restarts %d", last_area, last_objective.c_str(),
                      restarts);
        note(progress, line);
    }
    if (progress) std::fclose(progress);
    if (!saw_next) {
        std::fprintf(stderr, "next_difficulty never fired; last objective %s\n", last_objective.c_str());
        return 1;
    }
    if (nightmare != 5 || world.players.size() != 5) {
        std::fprintf(stderr, "Nightmare arrival incomplete: area %d nightmare heroes %d\n", world.level->id, nightmare);
        return 1;
    }
    if (world.level->id != d2d::rules::level_ids::kRogueEncampment)
        std::printf("Nightmare town is area %d, not the Rogue Encampment; leave the arrival to Astra\n", world.level->id);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_offline_act5: %s\n", error.what());
    return 1;
}
