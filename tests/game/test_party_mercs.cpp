// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// The offline party's followers and their own mercenaries (d2d's own: mercenary_deal). With gold to spare over its
// potions, repairs and gear each hires one of Act 2's guards, no aura twice, and one short of gold none; a dead one is
// brought back on the same terms. A follower's mercenary fights, gains levels, comes along through a supply run and a
// change of level, and is in the save and the next game. A follower's guard gets the weapon its hero can't use, and
// the helm the leader's has no use for.
// `--time` prints what a tick costs with five of them in a fight and with none.

#include <ai.hpp>
#include <autopilot.hpp>
#include <character_store.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <gear.hpp>
#include <item_gen.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <merc.hpp>
#include <mercenaries.hpp>
#include <runewords.hpp>
#include <world.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace d2d::game;
namespace ids = d2d::rules::level_ids;
namespace fs = std::filesystem;

int main(int argc, char** argv) try {
    const char* root = std::getenv("D2_MPQ_DIR");
    if (!root || !fs::exists(fs::path(root) / "d2data.mpq")) return D2D_TEST_SKIPPED;
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    constexpr int seed = 4660, kNightmare = 1;
    auto data = load_game_data(root, patch ? fs::path(patch) : fs::path{}, seed);
    assert(data);
    for (const auto& row : data->rules.hirelings)
        if (argc > 1 && row.version >= 100)
            std::printf("act %d difficulty %d id %d level %d gold %d %s\n", row.act, row.difficulty, row.id, row.level, row.gold, row.skills[1].name.c_str());
    set_map_seed(*data, seed, kNightmare);
    d2d::rules::Rng rng(seed);
    const auto make = [&](int cls, const char* name, std::int64_t gold) {
        auto fresh = new_character(*data, cls, name, false, true, rng);
        Character character;
        character.name = name;
        character.character_class = cls;
        character.header = std::move(fresh.header);
        character.header.difficulty = { 0, 0x81, 0 };
        character.stats = fresh.stats;
        character.items = std::move(fresh.items);
        character.stats.values[d2d::d2s::kLevel] = 45;
        character.stats.values[d2d::d2s::kGoldBank] = gold;
        character.panel = panel_stats(*data, character.header, character.items, character.stats);
        character.fresh = true;
        character.expansion = true;
        return character;
    };
    World world(&*data, -1, -1);
    world.enter(make(d2d::d2s::kSorceress, "Leader", 400000));
    constexpr std::int64_t kLittle = 25000;                  // potions and repairs, and no mercenary
    for (const auto& [cls, name, gold] : { std::tuple{ int(d2d::d2s::kPaladin), "Galen", std::int64_t{ 400000 } }, std::tuple{ int(d2d::d2s::kBarbarian), "Rurik", std::int64_t{ 400000 } },
                                           std::tuple{ int(d2d::d2s::kNecromancer), "Nox", std::int64_t{ 400000 } }, std::tuple{ int(d2d::d2s::kAmazon), "Kira", kLittle } })
        world.join(make(cls, name, gold)).offline_follower = true;
    const auto* town = data->level(ids::kLutGholein);
    assert(town);
    world.arrive(town, town->start.first, town->start.second, "Lut Gholein");
    auto& lead = world.lead();
    auto& kira = *world.players.back();
    const auto gold_of = [](const World::Player& hero) { return hero.character.stats.get(d2d::d2s::kGold) + hero.character.stats.get(d2d::d2s::kGoldBank); };
    std::uint32_t now = 1000;
    // The town visit, till the party leaves or `enough`.
    const auto visit = [&](const std::function<bool()>& enough = {}) {
        std::array<d2d::autopilot::Brain, 5> brains;
        brains.front().set_enabled(true);
        for (int tick = 0; tick < 9000 && in_town(world.level) && !(enough && enough()); ++tick) {
            std::vector<Order> orders;
            for (auto& command : brains.front().tick_party(world).commands) orders.push_back({ lead.id, std::move(command) });
            for (std::size_t slot = 1; slot < brains.size(); ++slot) brains[slot].assist(world, *world.players[slot], orders);
            for (const auto& order : orders)
                if (std::holds_alternative<cmd::Hire>(order.command) || std::holds_alternative<cmd::ResurrectMerc>(order.command))
                    std::printf("  %s %s, %lld gold\n", world.player_by_id(order.player)->character.name.c_str(), std::holds_alternative<cmd::Hire>(order.command) ? "hires" : "revives",
                                static_cast<long long>(gold_of(*world.player_by_id(order.player))));
            world.tick(orders, now + kTickMs, now);
            now += kTickMs;
        }
        std::fflush(stdout);
        assert(enough ? enough() : !in_town(world.level));
    };
    const auto aura_of = [&](const World::Player& hero) -> std::string_view {
        for (const std::string_view aura : { "Holy Freeze", "Might", "Thorns" })
            if (hero.merc && d2d::autopilot::guard_with(world, int(hero.character.header.merc_type), hero.merc_st.level, aura)) return aura;
        return "none";
    };
    int next_id = 9000;
    const auto weapon = [&](World::Player& hero) {
        auto& item = hero.character.items.emplace_back();
        item.id = ++next_id;
        item.code = "vou";
        item.quality = 4;
        item.identified = true;
        item.durability = item.max_durability = 40;
        item.location = d2d::d2s::item_location::kStored;
        item.panel = d2d::d2s::item_panel::kInventory;
        world.act_as(hero);
        std::erase_if(hero.character.items, [&](const d2d::d2s::Item& other) { return other.id != next_id && other.location == d2d::d2s::item_location::kStored && !d2d::autopilot::is_potion(other.code); });
        world.act_as(lead);
        return next_id;
    };
    // None is hired bare-handed. With a weapon found for it, kept till then, still none while Insight can be made and
    // the leader's hasn't it.
    lead.autopiloted = true;
    constexpr int kGreiz = 198;
    visit([&] { return std::ranges::contains(world.level->npcs, kGreiz, &Npc::hc_idx); });      // there once someone's near
    assert(in_town(world.level) && std::ranges::none_of(world.players, [&](const auto& hero) { return hero.get() != &lead && hero->merc; }));
    for (std::size_t slot = 1; slot < world.players.size(); ++slot) {
        auto& hero = *world.players[slot];
        world.act_as(hero);
        assert(!d2d::autopilot::mercenary_deal(world));
        const int found = weapon(hero);
        const auto supplies = hero.character.items.size();
        for (int potion = 0; potion < 24; ++potion) {                       // they come first
            auto item = hero.character.items.front();
            item.id = ++next_id;
            item.code = potion % 2 ? "mp5" : "hp5";
            item.location = d2d::d2s::item_location::kStored;
            item.panel = d2d::d2s::item_panel::kInventory;
            hero.character.items.push_back(std::move(item));
        }
        world.act_as(hero);
        const auto held = [&] { return *std::ranges::find(hero.character.items, found, &d2d::d2s::Item::id); };
        assert(d2d::autopilot::fate_of(world, held()) == d2d::autopilot::ItemFate::keep);
        assert(d2d::autopilot::mercenary_deal(world).has_value() == (&hero != &kira));
        data->rules.ladder_runewords = true;
        assert(d2d::autopilot::insight_first(world) && !d2d::autopilot::mercenary_deal(world));
        assert(d2d::autopilot::fate_of(world, held()) == d2d::autopilot::ItemFate::sell);
        auto& insight = lead.character.merc_items.emplace_back();
        insight.code = "hal";
        insight.identified = insight.socketed = true;
        insight.sockets = 4;
        for (const char* rune : { "r08", "r03", "r07", "r12" }) {
            auto& filler = insight.socketed_items.emplace_back();
            filler.code = rune;
            filler.identified = true;
        }
        assert(d2d::rules::make_runeword(data->rules, insight, true));
        assert(d2d::autopilot::holds_insight(world, lead) && !d2d::autopilot::insight_first(world));
        assert(d2d::autopilot::mercenary_deal(world).has_value() == (&hero != &kira));
        lead.character.merc_items.clear();
        data->rules.ladder_runewords = false;
        hero.character.items.resize(supplies);
        world.act_as(lead);
    }
    visit();
    // A piece bought half worn goes to a smith before any hire: who bought one hires on the next visit.
    world.arrive(town, town->start.first, town->start.second, "Lut Gholein");
    visit();
    std::set<std::string_view> auras;
    for (const auto& player : world.players) {
        std::printf("%s: %s, %lld gold\n", player->character.name.c_str(), std::string(aura_of(*player)).c_str(), static_cast<long long>(gold_of(*player)));
        if (player.get() == &kira) continue;
        assert(player->merc && player->merc->alive());
        auras.insert(aura_of(*player));
    }
    std::fflush(stdout);
    assert(aura_of(lead) == "Holy Freeze" && auras.size() == 3 && !auras.contains("none"));      // the fourth guard's is one there already
    assert(!kira.merc && kira.character.header.merc_seed == 0 && gold_of(kira) > 0);
    std::puts("OK: a guard each, no aura left out, none for who's short of gold");

    // Out there, each beside its own hero, and shown.
    const Level* valley = data->level(ids::kLostCity);
    assert(valley);
    const auto [spot_x, spot_y] = valley->nearest_free(float(valley->ds1.width()) / 2, float(valley->ds1.height()) / 2);
    world.arrive(valley, spot_x, spot_y, "the test");
    world.act_as(lead);
    const auto shown = [&] { return std::ranges::count(world.view().party_pets, "hireable", &View::Pet::pettype); };
    const auto beside = [&](const World::Player& hero) {
        return hero.merc && std::hypot(float(hero.merc->unit.x) - float(hero.player.x), float(hero.merc->unit.y) - float(hero.player.y)) < 4.f;
    };
    const auto idle = [&](int ticks) {
        for (int tick = 0; tick < ticks; ++tick) {
            world.fight.monsters.clear();
            world.tick({}, now + kTickMs, now);
            now += kTickMs;
        }
    };
    assert(shown() == 3 && std::ranges::all_of(world.players, [&](const auto& hero) { return hero.get() == &kira || beside(*hero); }));

    const auto bag = [&](World::Player& hero, const char* code) -> d2d::d2s::Item& {
        std::erase_if(hero.character.items, [](const d2d::d2s::Item& item) { return item.location == d2d::d2s::item_location::kStored; });
        hero.held.reset();
        auto& item = hero.character.items.emplace_back();
        item.id = ++next_id;
        item.code = code;
        item.quality = 2;
        item.identified = true;
        item.durability = item.max_durability = 40;
        item.location = d2d::d2s::item_location::kStored;
        item.panel = d2d::d2s::item_panel::kInventory;
        return item;
    };
    const auto helm = [&](World::Player& hero, int stolen) {
        auto& item = bag(hero, "hlm");
        item.quality = 7;
        item.props.push_back({ .stat = d2d::d2s::kLifeDrainMinDamage, .value = stolen });
        return next_id;
    };
    const auto arm = [&](World::Player& hero) {
        world.act_as(hero);
        std::vector<Order> orders;
        for (auto& command : d2d::autopilot::arm_mercenary(world)) orders.push_back({ hero.id, std::move(command) });
        world.act_as(lead);
        world.fight.monsters.clear();
        world.tick(orders, now + kTickMs, now);
        now += kTickMs;
        return !orders.empty();
    };

    // Hired bare-handed, a guard deals next to nothing: what its hero finds and can't use goes to its hand, the
    // stronger one after, and never over a unique.
    auto& armed = *world.players[1];
    const auto in_hand = [&] {
        const auto& worn = armed.character.merc_items;
        const auto found = std::ranges::find(worn, int(d2d::d2s::body_location::kRightArm), &d2d::d2s::Item::slot);
        return found == worn.end() ? std::string{} : found->code;
    };
    assert(in_hand() == "vou");                             // what waited for it
    armed.character.merc_items.clear();
    bag(armed, "spr");
    assert(in_hand().empty() && arm(armed) && in_hand() == "spr");
    bag(armed, "vou");
    assert(arm(armed) && in_hand() == "vou");
    bag(armed, "spr");
    assert(!arm(armed) && in_hand() == "vou");
    armed.character.merc_items.front().quality = 7;
    bag(armed, "pax");
    assert(!arm(armed) && in_hand() == "vou");
    armed.character.merc_items.front().quality = 2;
    for (std::size_t slot = 2; slot < 4; ++slot) world.players[slot]->character.merc_items = armed.character.merc_items;

    // Each kills by itself, and what it kills is its own experience, up a level.
    for (std::size_t slot = 1; slot < 4; ++slot) {
        auto& hero = *world.players[slot];
        const auto* row = d2d::rules::hireling_row(data->rules, hero.character.header.expansion(), int(hero.character.header.merc_type), hero.merc_st.level);
        assert(row);
        const int level = hero.merc_st.level, next = level + 1;
        hero.character.stats.values[d2d::d2s::kLevel] = next + 5;
        hero.character.header.merc_exp = std::uint32_t(std::int64_t(next + 1) * row->exp_per_level * next * next - 1);
        world.fight.monsters.clear();
        for (const auto& other : world.players) {            // the others well out of its way
            if (!other->merc || other.get() == &hero) continue;
            other->merc->mode = "GH";
            other->merc->mode_until = now + 3600000;
        }
        const float from_x = float(hero.merc->unit.x), from_y = float(hero.merc->unit.y);
        std::pair<float, float> beside_it{ 0.f, 0.f };       // a cell off, on open ground
        for (const auto& [side_x, side_y] : { std::pair{ 1.f, 0.f }, std::pair{ -1.f, 0.f }, std::pair{ 0.f, 1.f }, std::pair{ 0.f, -1.f } }) {
            bool open = true;
            for (const float along : { 0.4f, 0.6f, 0.8f, 1.f, 1.2f }) open = open && !valley->blocked(from_x + side_x * along, from_y + side_y * along);
            if (open) beside_it = { from_x + side_x, from_y + side_y };
        }
        assert(beside_it.first > 0);
        auto beast = make_monster(*data, 0, beside_it.first, beside_it.second, rng, kNightmare, true, 1, valley->id);
        beast.hit_points = 1;
        world.fight.add_monster(std::move(beast), world.level);
        for (int tick = 0; tick < 1500 && hero.merc_st.level == level; ++tick) {
            world.tick({}, now + kTickMs, now);
            now += kTickMs;
        }
        std::printf("%s's mercenary: level %d, then %d, experience %u, was %lld\n", hero.character.name.c_str(), level, hero.merc_st.level, hero.character.header.merc_exp,
                    static_cast<long long>(std::int64_t(next + 1) * row->exp_per_level * next * next - 1));
        std::fflush(stdout);
        assert(hero.merc_st.level == next);
        for (const auto& other : world.players)
            if (other->merc) other->merc->mode_until = now;
        idle(5);
    }

    // To town alone and back: gone from the screen meanwhile, then beside its hero.
    auto& galen = *world.players[1];
    world.act_as(galen);
    assert(world.step_out(1000));
    world.act_as(lead);
    idle(5);
    assert(shown() == 2);
    idle(40);
    assert(galen.away_until == 0 && shown() == 3 && beside(galen));

    // Dead: the save says so. In town the rich have theirs back, one who can't spare the gold doesn't.
    auto& rurik = *world.players[2];
    for (auto* hero : { &galen, &rurik }) {
        hero->merc->hit_points = 0;
        hero->merc->mode = "DT";
        hero->merc->mode_until = now;
    }
    idle(2);
    assert(!galen.merc && galen.character.header.merc_dead && !rurik.merc && rurik.character.header.merc_dead);
    rurik.character.stats.values[d2d::d2s::kGoldBank] = kLittle;
    rurik.character.stats.values[d2d::d2s::kGold] = 0;
    world.arrive(town, town->start.first, town->start.second, "Lut Gholein");
    // One far under its hero's level isn't worth its price: it falls again at once.
    world.act_as(galen);
    assert(d2d::autopilot::mercenary_deal(world));
    const auto its_own = std::exchange(galen.character.header.merc_exp, 0u);
    assert(!d2d::autopilot::mercenary_deal(world));
    galen.character.header.merc_exp = its_own;
    const auto its_gear = std::exchange(galen.character.merc_items, {});
    assert(!d2d::autopilot::mercenary_deal(world));                        // nor one with nothing to fight with
    galen.character.merc_items = its_gear;
    for (int potion = 0; potion < 8; ++potion) world.give_item("hp5", now);   // short of them, he'd wait for the next visit
    world.act_as(lead);
    visit();
    assert(galen.merc && galen.merc->alive() && !galen.character.header.merc_dead);
    assert(!rurik.merc && rurik.character.header.merc_dead);
    std::puts("OK: they fight, level, come along, and are brought back by who can pay");

    // Life steal, a follower's find: the leader's mercenary first, then a follower's guard.
    lead.held.reset();
    for (const auto& player : world.players) std::erase_if(player->character.items, [](const d2d::d2s::Item& item) {     // Kira's weapon still waits, and what the visits bought would arm a guard too
        return item.code == "vou" || (item.location == d2d::d2s::item_location::kStored && !d2d::autopilot::is_potion(item.code)); });
    lead.character.merc_items.clear();
    galen.character.merc_items.clear();
    const int first = helm(galen, 6);
    world.arrive(town, town->start.first, town->start.second, "Lut Gholein");
    assert(!arm(galen) && arm(lead) && std::ranges::contains(lead.character.merc_items, first, &d2d::d2s::Item::id));
    const int second = helm(galen, 5);
    assert(!arm(lead) && arm(galen) && std::ranges::contains(galen.character.merc_items, second, &d2d::d2s::Item::id));

    // Saved to disk, and into the next difficulty.
    const auto dir = fs::path(std::getenv("D2D_USER_DIR") ? fs::path(std::getenv("D2D_USER_DIR")) : fs::temp_directory_path()) / ("d2d_party_mercs_" + std::to_string(seed));
    fs::remove_all(dir);
    fs::create_directories(dir);
    const CharacterStore store{ dir, &*data->item_tables };
    world.characters = &store;
    world.act_as(galen);
    const auto why = world.save();
    std::printf("saved: \"%s\"\n", why.c_str());
    assert(why.empty() && fs::file_size(store.path("Galen")) > 0);
    fs::remove_all(dir);
    std::vector<Character> saved;
    for (const auto& member : world.players) {
        world.act_as(*member);
        saved.push_back(d2d::autopilot::rejoining_member(world, member.get() == &lead ? 2 : kNightmare));
    }
    const auto type = galen.character.header.merc_type;
    const int level = galen.merc_st.level;
    set_map_seed(*data, seed, 2);
    world.enter(saved.front());
    for (std::size_t slot = 1; slot < saved.size(); ++slot) world.join(saved[slot]).offline_follower = true;
    const auto& again = *world.players[1];
    assert(again.character.header.active_difficulty() == 2 && again.merc && again.merc->alive());
    assert(again.character.header.merc_type == type && again.merc_st.level == level && again.character.merc_items.size() == 1);
    assert(!world.players[2]->merc && world.players[2]->character.header.merc_dead);
    std::puts("OK: armed, saved and on to the next difficulty");

    if (argc > 1 && std::string_view(argv[1]) == "--time") {
        for (const bool mercs : { true, false, true, false }) {
            set_map_seed(*data, seed, kNightmare);
            World field(&*data, -1, -1);
            for (std::size_t slot = 0; slot < saved.size(); ++slot) {
                auto character = saved[slot];
                character.header.difficulty = { 0, 0x81, 0 };
                character.header.merc_seed = mercs ? 77 : 0;
                character.header.merc_dead = false;
                character.header.merc_type = saved[1].header.merc_type;
                character.header.merc_exp = saved[1].header.merc_exp;
                if (slot == 0) field.enter(character);
                else field.join(character).offline_follower = true;
            }
            const auto* city = data->level(ids::kLostCity);
            assert(city);
            const auto [field_x, field_y] = city->nearest_free(float(city->ds1.width()) / 2, float(city->ds1.height()) / 2);
            field.arrive(city, field_x, field_y, "the test");
            field.fight.monsters.clear();
            constexpr int kMonsters = 30, kTicks = 1500;
            for (int index = 0; index < kMonsters; ++index) {
                const auto [beast_x, beast_y] = city->nearest_free(field_x + 4.f + float(index % 6), field_y - 3.f + float(index / 6));
                field.fight.add_monster(make_monster(*data, 0, beast_x, beast_y, rng, kNightmare, true, 1, city->id), field.level);
            }
            std::uint32_t clock = 1000;
            const auto start = std::chrono::steady_clock::now();
            for (int tick = 0; tick < kTicks; ++tick) {
                for (auto& monster : field.fight.monsters) monster.hit_points = 1000000;
                for (const auto& player : field.players) {
                    for (const int life : { d2d::d2s::kLife, d2d::d2s::kMaxLife }) player->character.stats.values[std::size_t(life)] = 1000000;   // both runs with all five on their feet
                    if (player->merc) player->merc->hit_points = 1000;
                }
                field.tick({}, clock + kTickMs, clock);
                clock += kTickMs;
            }
            const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - start;
            std::printf("mercenaries %d: %.3f ms a tick, %zu monsters\n", int(mercs), took.count() / kTicks, field.fight.monsters.size());
            std::fflush(stdout);
        }
    }
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_party_mercs: %s\n", error.what());
    return 1;
}
