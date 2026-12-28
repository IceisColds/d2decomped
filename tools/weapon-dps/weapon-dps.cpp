// SPDX-License-Identifier: GPL-3.0-or-later
// weapon-dps <sheet> [mpq dir] — what a hero deals a second with each of the weapons a sheet lists, by one skill,
// to one monster. Nothing is worked out on paper: the hero stands beside the monster in d2d's own fight and swings, so
// the weapon's base speed, attack speed, the skill, masteries, criticals, resistances and a miss count as they do in
// play. README.md has the sheet's lines and what the columns say.

#include <ai.hpp>
#include <character.hpp>
#include <character_store.hpp>
#include <d2s_items.hpp>
#include <fight.hpp>
#include <gamedata.hpp>
#include <gamedata_load.hpp>
#include <item_gen.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <rules.hpp>
#include <world.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using d2d::d2s::Item;
using d2d::game::GameData;
using d2d::game::kTickMs;
using d2d::game::World;

using Row = std::vector<std::string>;

struct Setup { std::string label; std::vector<Row> worn; Row stats; };
struct Sheet {
    Row hero, target{ "target", "zombie1", "2" };
    std::vector<std::pair<std::string, int>> skills;
    std::string use = "Attack";
    std::vector<Row> worn;
    std::vector<Setup> tries;
};

// Letters and digits alone, small: "Arreat's Face" and "arreatsface" are one name.
std::string plain(std::string_view text) {
    std::string out;
    for (const char letter : text)
        if (std::isalnum(static_cast<unsigned char>(letter))) out += char(std::tolower(static_cast<unsigned char>(letter)));
    return out;
}

Row cells_of(const std::string& text, char mark) {
    Row out;
    std::stringstream input(text);
    std::string cell;
    while (std::getline(input, cell, mark)) out.push_back(cell);
    return out;
}

int number(const Row& row, std::size_t cell, int lowest, int highest) {
    if (cell >= row.size()) throw std::runtime_error("too few cells in a line: " + row.front());
    return std::clamp(std::atoi(row[cell].c_str()), lowest, highest);
}

Sheet read_sheet(const char* path) {
    std::ifstream file(path);
    if (!file) throw std::runtime_error(std::string("can't read ") + path);
    Sheet sheet;
    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        auto row = cells_of(line, '|');
        if (row.size() < 2 || line.front() == '#') continue;
        if (row[0] == "hero") sheet.hero = std::move(row);
        else if (row[0] == "target") sheet.target = std::move(row);
        else if (row[0] == "use") sheet.use = row[1];
        else if (row[0] == "skill") sheet.skills.emplace_back(row[1], number(row, 2, 0, 99));
        else if (row[0] == "try") sheet.tries.push_back({ .label = row[1], .worn = {}, .stats = {} });
        else if (row[0] == "stats" && !sheet.tries.empty()) sheet.tries.back().stats = std::move(row);
        else if (row[0] == "unique" || row[0] == "word" || row[0] == "base") (sheet.tries.empty() ? sheet.worn : sheet.tries.back().worn).push_back(std::move(row));
        else throw std::runtime_error("what's this line: " + line);
    }
    if (sheet.hero.size() < 5) throw std::runtime_error("the sheet needs a line hero|class|level|strength|dexterity");
    if (sheet.tries.empty()) sheet.tries.push_back({ .label = "as worn", .worn = {}, .stats = {} });
    return sheet;
}

// The game's text for `key`, as plain has it; empty for none.
std::string shown(const GameData& data, const std::string& key) {
    std::string out;
    if (const auto text = d2d::game::lookup_string(data, key))
        for (const char16_t letter : *text)
            if (letter < 128) out += char(letter);
    return plain(out);
}

// An item's code by its code or its name.
std::string base_code(const GameData& data, const std::string& name) {
    if (data.rules.item_base.contains(name)) return name;
    std::vector<std::string> found;
    for (const auto& [code, info] : data.rules.item_info)
        if (shown(data, info.namestr) == plain(name)) found.push_back(code);
    if (found.empty()) throw std::runtime_error("no such base: " + name);
    return *std::ranges::min_element(found);
}

// The best of many rolls: the sum of what its lines give.
template <class Make> Item best_of(const Make& make) {
    constexpr int kRolls = 200;
    Item best;
    std::int64_t most = -1;
    for (int roll = 0; roll < kRolls; ++roll) {
        Item item = make();
        std::int64_t sum = 0;
        for (const auto& prop : item.props) sum += std::abs(prop.value);
        if (sum <= most) continue;
        most = sum;
        best = std::move(item);
    }
    return best;
}

// unique|name|slot[|eth], word|name|base|slot[|eth], base|base|slot[|eth][|stat:value...].
Item made_item(const GameData& data, const Row& row) {
    namespace rules = d2d::rules;
    constexpr int kItemLevel = 99;
    constexpr int kNormalQuality = 2, kUniqueQuality = 7;
    static rules::Rng rng(90210), unit(4711);
    const std::size_t slot_cell = row[0] == "word" ? 3 : 2;
    const bool ethereal = row.size() > slot_cell + 1 && row[slot_cell + 1] == "eth";
    const int flags = ethereal ? rules::kForceEthereal : rules::kNoEthereal;
    const auto plain_base = [&](const std::string& code) {
        return rules::generate_item(data.rules, code, kItemLevel, kNormalQuality, rng, &unit, nullptr, false, 2, 0, false, flags | rules::kNoSockets); };
    Item item;
    if (row[0] == "base") {
        item = plain_base(base_code(data, row[1]));
        for (std::size_t cell = slot_cell + 1; cell < row.size(); ++cell) {
            const auto colon = row[cell].find(':');
            if (colon == std::string::npos) continue;                          // eth
            const Row mod{ row[cell].substr(0, colon), row[cell].substr(colon + 1) };
            item.props.push_back({ .stat = number(mod, 0, 0, 358), .value = number(mod, 1, 0, 100000) });
        }
    }
    else if (row[0] == "unique") {
        const auto& uniques = data.rules.uniques;
        const auto found = std::ranges::find_if(uniques, [&](const auto& unique) {
            return !unique.code.empty() && (plain(unique.index) == plain(row[1]) || shown(data, unique.index) == plain(row[1])); });
        if (found == uniques.end()) throw std::runtime_error("no such unique: " + row[1]);
        const int which = int(found - uniques.begin());
        item = best_of([&] { return rules::generate_item(data.rules, found->code, kItemLevel, kUniqueQuality, rng, &unit, nullptr, false, 2, which + 1, false, flags); });
        if (item.unique_id != which) throw std::runtime_error("can't make that unique: " + row[1]);
    } else {
        const auto& words = data.rules.runewords;
        const auto word = std::ranges::find_if(words, [&](const auto& each) {
            return each.complete && shown(data, each.name) == plain(row[1]); });
        if (word == words.end()) throw std::runtime_error("no such runeword: " + row[1]);
        if (row.size() < 4) throw std::runtime_error("word|name|base|slot, please: " + row[1]);
        const auto code = base_code(data, row[2]);
        item = best_of([&] {
            auto made = plain_base(code);
            made.socketed = true;
            made.socketed_items.clear();
            for (const auto& rune : word->runes) {
                auto& filler = made.socketed_items.emplace_back();
                filler.code = rune;
                filler.identified = filler.simple = true;
                filler.uid = rng.next();
            }
            made.sockets = int(made.socketed_items.size());
            if (!rules::make_runeword(data.rules, made)) throw std::runtime_error(row[1] + " doesn't go in " + row[2]);
            return made;
        });
    }
    item.identified = true;
    item.location = d2d::d2s::item_location::kEquipped;
    item.slot = number(row, slot_cell, 1, 10);
    return item;
}

int class_of(const std::string& name) {
    constexpr std::array<std::string_view, 7> kNames{ "amazon", "sorceress", "necromancer", "paladin", "barbarian", "druid", "assassin" };
    const auto found = std::ranges::find(kNames, plain(name));
    if (found == kNames.end()) throw std::runtime_error("no such class: " + name);
    return int(found - kNames.begin());
}

struct Dealt { double damage = 0, landed = 0, blows = 0, seconds = 0, kills = 0; };       // blows: the damage of what landed
enum class Pass { damage, sure, kills };        // its own defense and life held full; no defense; its own life, till it dies

class Bench {
public:
    Bench(GameData& tables, const Sheet& given) : data(tables), sheet(given), difficulty(number(given.target, 2, 0, 2)), open(*tables.level(d2d::rules::level_ids::kBloodMoor)) {
        const auto found = data.monsters.by_id.find(sheet.target[1]);
        if (found == data.monsters.by_id.end()) throw std::runtime_error("no such monster (an Id of MonStats.txt): " + sheet.target[1]);
        type = found->second;
        data.monsters.types[std::size_t(type)].ai_name = "Idle";                    // it stands there
        std::ranges::fill(open.walk, std::uint16_t(0));
        const auto skill_found = data.skills.by_name.find(sheet.use);
        if (skill_found == data.skills.by_name.end()) throw std::runtime_error("no such skill: " + sheet.use);
        skill = skill_found->second;
    }

    Dealt run(const Setup& setup, Pass pass) {
        World world(&data, -1, -1);
        world.enter(hero(setup, pass));
        world.level = &open;
        world.fight.enter(&open);
        world.fight.game_difficulty = difficulty;
        std::uint32_t now = 3000 * kTickMs;
        world.tick({}, now, now - kTickMs);
        auto& lead = world.lead();
        for (const auto& item : lead.character.items)
            if (item.location == d2d::d2s::item_location::kEquipped && !d2d::game::gear_active(item))
                throw std::runtime_error(setup.label + ": the hero can't use " + item.code + " (strength, dexterity or level)");
        constexpr float kPlace = 40.f, kBeside = 0.6f;
        lead.player.x = lead.target_x = kPlace;
        lead.player.y = lead.target_y = kPlace;
        d2d::rules::Rng rng(1234);
        int target_id = -1;
        const auto put = [&] {
            world.fight.monsters.clear();
            auto foe = d2d::game::make_monster(data, type, kPlace + kBeside, kPlace, rng, difficulty);
            if (pass != Pass::kills) foe.stats.hit_points = foe.hit_points = kFull;
            if (pass == Pass::sure) foe.stats.armor_class = 0;
            target_id = world.fight.monsters[std::size_t(world.fight.add_monster(std::move(foe)))].id;
        };
        put();
        constexpr int kWarmUp = 10 * 25, kMeasured = 240 * 25;                       // ticks, 25 a second: Frenzy is at its fastest first
        std::vector<int> losses;
        Dealt dealt;
        for (int tick = -kWarmUp; tick < kMeasured; ++tick, now += kTickMs) {
            auto& stats = lead.character.stats.values;
            stats[d2d::d2s::kLife] = stats[d2d::d2s::kMaxLife] = 5000 << 8;
            stats[d2d::d2s::kMana] = 500 << 8;
            for (auto& item : lead.character.items) item.durability = item.max_durability;
            std::erase_if(world.fight.monsters, [&](const auto& monster) { return monster.id != target_id || !monster.alive(); });   // the room's own stay out of it
            if (world.fight.monsters.empty()) put();
            auto& foe = world.fight.monsters.front();
            foe.unit.x = kPlace + kBeside;
            foe.unit.y = kPlace;
            const int before = foe.life_fine();
            const std::array orders{ d2d::game::Order{ lead.id, d2d::game::cmd::UseSkill{ .skill = skill, .x = foe.unit.x, .y = foe.unit.y, .unit = foe.id, .left = true, .stand = true } } };
            world.tick(orders, now + kTickMs, now);
            const auto struck = std::ranges::find(world.fight.monsters, target_id, &d2d::game::Monster::id);
            if (struck == world.fight.monsters.end()) continue;
            auto& after = *struck;
            const int lost = before - after.life_fine();
            if (tick >= 0) {
                dealt.damage += double(lost) / 256.0;
                losses.push_back(lost);
                dealt.kills += after.alive() ? 0 : 1;
            }
            if (pass != Pass::kills) after.set_life_fine(kFull * 256);
        }
        dealt.seconds = double(kMeasured) / 25.0;
        // Poison and an open wound take a little every tick, and most ticks have no blow in them: what costs it well over
        // the middle one was a blow.
        auto sorted = losses;
        std::ranges::nth_element(sorted, sorted.begin() + std::ptrdiff_t(sorted.size() / 2));
        const int drain = sorted[sorted.size() / 2];
        for (const int lost : losses)
            if (lost >= drain * 2 + 256 * 4) {
                dealt.landed += 1;
                dealt.blows += double(lost - drain) / 256.0;
            }
        return dealt;
    }

    void target_line() {
        d2d::rules::Rng rng(1234);
        const auto foe = d2d::game::make_monster(data, type, 0, 0, rng, difficulty);
        const auto& res = data.monsters.types[std::size_t(type)].diff[std::size_t(difficulty)].res;
        std::printf("Against %s in %s: level %d, %d life, %d defense, %d%% proof against blows\n", sheet.target[1].c_str(),
                    std::array{ "Normal", "Nightmare", "Hell" }[std::size_t(difficulty)], foe.stats.level, foe.stats.hit_points, foe.stats.armor_class, res[0]);
    }

private:
    static constexpr int kFull = 4'000'000;

    d2d::game::Character hero(const Setup& setup, Pass pass) {
        const int hero_class = class_of(sheet.hero[1]);
        d2d::rules::Rng rng(4660);
        auto fresh = d2d::game::new_character(data, hero_class, "Tester", false, true, rng);
        d2d::game::Character character;
        character.name = "Tester";
        character.character_class = hero_class;
        character.header = std::move(fresh.header);
        character.stats = fresh.stats;
        character.fresh = false;                                                    // a new one has its things made again as the game starts
        character.expansion = true;
        auto& stats = character.stats.values;
        stats[d2d::d2s::kLevel] = number(sheet.hero, 2, 1, 99);
        stats[d2d::d2s::kStr] = number(sheet.hero, 3, 1, 1000);
        stats[d2d::d2s::kDex] = number(sheet.hero, 4, 1, 1000);
        if (!setup.stats.empty()) {
            stats[d2d::d2s::kStr] = number(setup.stats, 1, 1, 1000);
            stats[d2d::d2s::kDex] = number(setup.stats, 2, 1, 1000);
        }
        const auto& ids = data.skills.class_ids[std::size_t(hero_class)];
        for (const auto& [name, points] : sheet.skills) {
            const auto found = data.skills.by_name.find(name);
            const auto place = found == data.skills.by_name.end() ? ids.end() : std::ranges::find(ids, found->second);
            if (place == ids.end()) throw std::runtime_error("no such skill of that class: " + name);
            character.stats.skills[std::size_t(place - ids.begin())] = std::uint8_t(points);
        }
        for (const auto& row : sheet.worn) wear(character.items, row);
        for (const auto& row : setup.worn) wear(character.items, row);
        // Crushing blow takes a part of the life that's left, so it says something only of a monster with its own.
        if (pass != Pass::kills)
            for (auto& item : character.items) std::erase_if(item.props, [](const auto& prop) { return prop.stat == d2d::d2s::kCrushingBlow; });
        character.panel = d2d::game::panel_stats(data, character.header, character.items, character.stats);
        return character;
    }

    void wear(std::vector<Item>& items, const Row& row) {
        auto item = made_item(data, row);
        std::erase_if(items, [&](const Item& worn) { return worn.slot == item.slot; });
        items.push_back(std::move(item));
    }

    GameData& data;
    const Sheet& sheet;
    int difficulty, type = -1, skill = -1;
    d2d::game::Level open;
};

}  // namespace

int main(int argc, char** argv) try {
    if (argc < 2) {
        std::fputs("weapon-dps <sheet> [mpq dir]: tools/weapon-dps/README.md\n", stderr);
        return 2;
    }
    const char* root = argc > 2 ? argv[2] : std::getenv("D2_MPQ_DIR");
    if (!root) throw std::runtime_error("where's Diablo II? Name its folder, or set D2_MPQ_DIR");
    const char* patch = std::getenv("D2_PATCH_INSTALLER");
    const auto sheet = read_sheet(argv[1]);
    auto data = d2d::game::load_game_data(root, patch ? fs::path(patch) : fs::path{}, 4660);
    if (!data) throw std::runtime_error("can't read the game data");
    data->rules.ladder_runewords = true;
    d2d::game::set_map_seed(*data, 4660, 0);
    Bench bench(*data, sheet);
    bench.target_line();
    std::printf("%s, level %s, by %s\n\n%-44s %10s %8s %8s %8s %10s\n", sheet.hero[1].c_str(), sheet.hero[2].c_str(), sheet.use.c_str(), "weapons", "damage/s", "hits/s", "a hit", "land %", "seconds");
    for (const auto& setup : sheet.tries) {
        constexpr double kSureLands = 0.95;                                         // the most any blow can
        const auto dealt = bench.run(setup, Pass::damage), sure = bench.run(setup, Pass::sure), kills = bench.run(setup, Pass::kills);
        const double swings = sure.landed / kSureLands;
        std::printf("%-44s %10.0f %8.2f %8.0f %8.0f %10.2f\n", setup.label.c_str(), dealt.damage / dealt.seconds, dealt.landed / dealt.seconds,
                    dealt.landed > 0 ? dealt.blows / dealt.landed : 0, swings > 0 ? std::min(100 * dealt.landed / swings, 100.0) : 0, kills.kills > 0 ? kills.seconds / kills.kills : 0);
        std::fflush(stdout);
    }
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "weapon-dps: %s\n", error.what());
    return 1;
}
