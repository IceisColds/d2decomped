// SPDX-License-Identifier: GPL-3.0-or-later
// Bodies of companion.hpp.
#include "companion/companion.hpp"

#include <d2s_write.hpp>
#include <item_price.hpp>
#include <points.hpp>
#include <save_file.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <exception>
#include <span>
#include <sstream>
#include <utility>

namespace d2d::rules {

namespace {

namespace body = d2d::d2s::body_location;
namespace place = d2d::d2s::item_location;
constexpr int kMaxLevel = 99;

bool stored(const d2d::d2s::Item& item) { return item.location == place::kStored && item.panel == d2d::d2s::item_panel::kInventory; }

// What he fights in: no bow, crossbow or quiver, as he only swings and casts.
bool suits(const Tables& tables, const d2d::d2s::Item& item) {
    const auto* info = info_of(tables, item);
    const auto type = info ? tables.types.find(info->type) : tables.types.end();
    return type != tables.types.end() && type->second.quiver.empty() && type->second.shoots.empty();
}

// Quest items stay for the player; a plain item is only worth wearing.
bool worth_carrying(const Tables& tables, const d2d::d2s::Item& item) {
    constexpr int kMagicQuality = 4;
    const auto* info = info_of(tables, item);
    if (!info) return false;
    return item.quality >= kMagicQuality || item.runeword || type_is(tables, info->type, "gem") || type_is(tables, info->type, "rune")
        || type_is(tables, info->type, "jewl");
}

bool quest_item(const Tables& tables, const d2d::d2s::Item& item) {
    const auto base = tables.item_base.find(item.code);
    const auto* info = info_of(tables, item);
    return (base != tables.item_base.end() && base->second.quest != 0) || (info && info->type == "ques");
}

// The mark of a worn item its wearer falls short of (settle_requirements): the player's, nothing to him.
void unmark(d2d::d2s::Item& item) {
    constexpr std::uint32_t kShortOfRequirements = 0x4000;
    item.flags &= ~kShortOfRequirements;
}

std::pair<int, int> bag_spot(const Tables& tables, const std::vector<d2d::d2s::Item>& items, const d2d::d2s::Item& item) {
    std::vector<const d2d::d2s::Item*> placed;
    for (const auto& held : items)
        if (stored(held) && &held != &item) placed.push_back(&held);
    const auto [width, height] = item_size(tables, item.code);
    return free_spot(tables, placed, kCompanionBagCols, kCompanionBagRows, width, height, true);
}

d2d::d2s::Item into_hand(d2d::d2s::Item item) {
    item.location = place::kStored;
    item.panel = d2d::d2s::item_panel::kInventory;
    item.slot = 0;
    return item;
}

std::string hex(std::span<const std::byte> bytes) {
    constexpr std::string_view kDigits = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (const auto byte : bytes) {
        const auto value = std::to_integer<unsigned>(byte);
        out += kDigits[value >> 4];
        out += kDigits[value & 15];
    }
    return out;
}

// Empty when `text` isn't whole hex bytes.
std::vector<std::byte> unhex(std::string_view text) {
    const auto digit = [](char letter) {
        if (letter >= '0' && letter <= '9') return letter - '0';
        if (letter >= 'A' && letter <= 'F') return letter - 'A' + 10;
        return letter >= 'a' && letter <= 'f' ? letter - 'a' + 10 : -1;
    };
    std::vector<std::byte> out;
    if (text.size() % 2 != 0) return out;
    for (std::size_t at = 0; at < text.size(); at += 2) {
        const int high = digit(text[at]), low = digit(text[at + 1]);
        if (high < 0 || low < 0) return {};
        out.push_back(std::byte(high << 4 | low));
    }
    return out;
}

// The item a sidecar's hex holds; nothing when it can't be read.
std::optional<d2d::d2s::Item> item_of(std::string_view text, const d2d::d2s::ItemTables* item_tables) {
    const auto bytes = unhex(text);
    if (!item_tables || bytes.empty()) return std::nullopt;
    try {
        d2d::d2s::detail::Bits bits{ bytes };
        return d2d::d2s::detail::item(bits, *item_tables);
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

// The first sidecar format (and one without item tables): an item's plain fields.
std::optional<d2d::d2s::Item> plain_item(std::istringstream& row) {
    d2d::d2s::Item item;
    int identified = 1;
    if (!(row >> item.location >> item.slot >> item.column >> item.row >> item.panel >> item.code >> identified >> item.quality >> item.ilvl
          >> item.durability >> item.max_durability)) return std::nullopt;
    item.identified = identified != 0;
    return item;
}

void write_item_lines(std::ostringstream& out, const d2d::d2s::Item& item, const d2d::d2s::ItemTables* item_tables) {
    if (item_tables) {
        d2d::d2s::detail::BitWriter writer;
        d2d::d2s::detail::write_item(writer, item, *item_tables);
        out << "itemhex " << hex(writer.out) << "\n";
        return;
    }
    out << "item " << item.location << " " << item.slot << " " << item.column << " " << item.row << " " << item.panel
        << " " << item.code << " " << (item.identified ? 1 : 0) << " " << item.quality << " " << item.ilvl
        << " " << item.durability << " " << item.max_durability << "\n";
    for (const auto& prop : item.props) out << "prop " << prop.stat << " " << prop.param << " " << prop.value << "\n";
}

std::string trim(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    return std::string(text);
}

// A file edited or damaged: every number back in its range.
void settle(Companion& companion) {
    companion.level = std::clamp(companion.level, 1, kMaxLevel);
    companion.exp = std::clamp(companion.exp, companion_exp_for_level(companion.level), companion_exp_for_level(companion.level + 1) - 1);
    companion.skill_points = std::clamp(companion.skill_points, 0, kMaxLevel);
    companion.life = std::max(companion.life, 0);
    if (companion.name.empty()) companion.name = "Paladin";
    for (int* pin : { &companion.pinned_aura, &companion.pinned_skill }) {
        const int index = companion_skill_index(*pin);
        if (index < 0 || companion.skills[std::size_t(index)] == 0) *pin = -1;
    }
    for (auto& item : companion.items) {
        const bool worn = item.location == place::kEquipped && item.slot >= body::kFirst && item.slot <= body::kLast;
        if (!worn) { item.location = place::kStored; item.panel = d2d::d2s::item_panel::kInventory; item.slot = 0; }
    }
}

}  // namespace

// A hireling's shape of curve (FUN_00572840: rate x (level + 1) x level^2), at Hireling.txt's 100 for act 1.
std::uint32_t companion_exp_for_level(int level) {
    const auto clamped = std::uint32_t(std::clamp(level, 1, kMaxLevel + 1));
    return 100 * (clamped + 1) * clamped * clamped;
}

int companion_level_of(std::uint32_t exp) {
    int level = 1;
    while (level < kMaxLevel && exp >= companion_exp_for_level(level + 1)) ++level;
    return level;
}

CompanionStats companion_stats(int level) {
    CompanionStats stats;
    stats.level = std::clamp(level, 1, kMaxLevel);
    const int gained = stats.level - 1;
    stats.life = 55 + 12 * gained;
    stats.str = 25 + 2 * gained;
    stats.dex = 20 + gained * 5 / 4;
    stats.dmg_min = 2 + gained / 2;
    stats.dmg_max = 6 + gained;
    stats.defense = 10 + 8 * gained;
    stats.attack_rating = 20 + 12 * gained;
    stats.resist = gained * 5 / 4;
    return stats;
}

Companion make_companion(int player_level) {
    Companion companion;
    companion.hired = true;
    companion.level = std::clamp(player_level, 1, kMaxLevel);
    companion.exp = companion_exp_for_level(companion.level);
    companion.life = companion_stats(companion.level).life;
    companion.skill_points = companion.level - 1;
    return companion;
}

bool hire_companion(Companion& companion, int player_level) {
    if (companion.hired) return false;
    companion = make_companion(player_level);
    return true;
}

int companion_resurrect_cost(int level) {
    const int paid = std::clamp(level, 1, kMaxLevel);
    return std::min(paid * paid / 2 * 15, 50000);
}

bool resurrect_companion(Companion& companion) {
    if (!companion.hired || !companion.dead) return false;
    companion.dead = false;
    companion.life = companion_stats(companion.level).life;
    return true;
}

Wearer companion_wearer(const Companion& companion) {
    const auto stats = companion_stats(companion.level);
    Wearer wearer{ kPaladinClass, stats.str, stats.dex, stats.level };
    const auto add = [&](const d2d::d2s::Item& item) {
        for (const auto& prop : item.props) {
            if (prop.stat == d2d::d2s::kStr) wearer.str += prop.value;
            if (prop.stat == d2d::d2s::kDex) wearer.dex += prop.value;
        }
    };
    for (const auto& item : companion.items)
        if (item.location == place::kEquipped) add(item);
    return wearer;
}

bool companion_can_wear(const Tables& tables, const Companion& companion, const d2d::d2s::Item& item, int slot, int required_level) {
    auto trial = companion;
    std::optional<d2d::d2s::Item> held = item;
    return companion_wear(tables, trial, held, slot, required_level);
}

bool companion_wear(const Tables& tables, Companion& companion, std::optional<d2d::d2s::Item>& held, int slot, int required_level) {
    if (!companion.hired || companion.dead || !held || quest_item(tables, *held) || !suits(tables, *held)) return false;
    const auto flags = held->flags;
    unmark(*held);
    const auto wearer = companion_wearer(companion);
    if (slot == 0) {                                    // anywhere on him: a free place, else its own
        slot = auto_equip_slot(tables, companion.items, *held, wearer, required_level);
        if (slot < body::kFirst) {
            const auto* info = info_of(tables, *held);
            const auto type = info ? tables.types.find(info->type) : tables.types.end();
            slot = type != tables.types.end() ? type->second.body[0] : 0;
        }
    }
    if (slot < body::kFirst || slot > body::kLast ||
        !equip(tables, companion.items, held, slot, wearer, required_level, kCompanionBagCols, kCompanionBagRows)) {
        held->flags = flags;
        return false;
    }
    if (held) held = into_hand(*std::move(held));
    return true;
}

bool companion_stow(const Tables& tables, Companion& companion, std::optional<d2d::d2s::Item>& held, int column, int row) {
    if (!companion.hired || companion.dead || !held || quest_item(tables, *held) || held->code == "box") return false;   // the Cube holds its own items
    const auto flags = held->flags;
    unmark(*held);
    if (column < 0) std::tie(column, row) = bag_spot(tables, companion.items, *held);
    if (column < kCompanionBagCols && row < kCompanionBagRows &&
        put_in_grid(tables, companion.items, held, d2d::d2s::item_panel::kInventory, kCompanionBagCols, kCompanionBagRows, column, row)) return true;
    held->flags = flags;
    return false;
}

std::optional<d2d::d2s::Item> companion_take_slot(const Tables& tables, Companion& companion, int slot) {
    const auto found = std::ranges::find_if(companion.items, [&](const auto& worn) { return worn.location == place::kEquipped && worn.slot == slot; });
    if (found == companion.items.end()) return std::nullopt;
    wield_leaves(tables, companion.items, *found);
    auto item = into_hand(std::move(*found));
    companion.items.erase(found);
    return item;
}

std::optional<d2d::d2s::Item> companion_take_cell(const Tables& tables, Companion& companion, int column, int row) {
    const auto found = std::ranges::find_if(companion.items, [&](const auto& held) {
        const auto [width, height] = item_size(tables, held.code);
        return stored(held) && column >= held.column && column < held.column + width && row >= held.row && row < held.row + height;
    });
    if (found == companion.items.end()) return std::nullopt;
    auto item = into_hand(std::move(*found));
    companion.items.erase(found);
    return item;
}

bool companion_pickup(const Tables& tables, Companion& companion, const d2d::d2s::Item& item, int required_level) {
    if (!companion.hired || companion.dead || quest_item(tables, item)) return false;
    if (suits(tables, item)) {
        const auto wearer = companion_wearer(companion);
        if (const int slot = auto_equip_slot(tables, companion.items, item, wearer, required_level); slot >= body::kFirst && slot <= body::kLast) {
            std::optional<d2d::d2s::Item> taken = item;
            if (equip(tables, companion.items, taken, slot, wearer, required_level, kCompanionBagCols, kCompanionBagRows)) return true;
        }
    }
    if (!worth_carrying(tables, item)) return false;
    std::optional<d2d::d2s::Item> taken = item;
    return companion_stow(tables, companion, taken, -1, 0);
}

int companion_skill_id(int skill_index) {
    return skill_index >= 0 && skill_index < kCompanionSkillCount ? kPaladinFirstSkill + skill_index : -1;
}

int companion_skill_index(int skill_id) {
    if (skill_id < kPaladinFirstSkill) return -1;
    const int index = skill_id - kPaladinFirstSkill;
    return index >= 0 && index < kCompanionSkillCount ? index : -1;
}

bool companion_can_learn(const Tables& tables, const Companion& companion, int skill_index) {
    if (!companion.hired || companion.dead || companion.skill_points <= 0 || companion_skill_id(skill_index) < 0) return false;
    const auto stats = companion_stats(companion.level);
    return can_learn(tables, kPaladinClass, skill_index, companion.skills, companion.level, { stats.str, 0, stats.dex, 0 });
}

bool companion_learn(const Tables& tables, Companion& companion, int skill_index) {
    if (!companion_can_learn(tables, companion, skill_index)) return false;
    ++companion.skills[std::size_t(skill_index)];
    --companion.skill_points;
    return true;
}

bool companion_pin(Companion& companion, int skill_id, bool aura) {
    const int index = companion_skill_index(skill_id);
    if (!companion.hired || companion.dead || skill_id == kHolyShield || index < 0 || companion.skills[std::size_t(index)] == 0) return false;
    int& pin = aura ? companion.pinned_aura : companion.pinned_skill;
    pin = pin == skill_id ? -1 : skill_id;
    return true;
}

int companion_gain_exp(Companion& companion, std::uint32_t amount, int level_cap) {
    if (!companion.hired || companion.dead) return 0;
    const int cap = std::clamp(level_cap, companion.level, kMaxLevel);
    companion.exp = std::min(companion.exp + std::min(amount, 0x7fffffffu), companion_exp_for_level(cap + 1) - 1);
    const int gained = std::max(companion_level_of(companion.exp) - companion.level, 0);
    companion.level += gained;
    companion.skill_points += gained;
    return gained;
}

std::filesystem::path companion_path(const std::filesystem::path& save_dir, std::string_view character_name) {
    return save_dir / (std::string(character_name) + ".companion");
}

std::string companion_write(const Companion& companion, const d2d::d2s::ItemTables* item_tables) {
    std::ostringstream out;
    out << "D2DCOMPANION 2\n";
    out << "hired " << (companion.hired ? 1 : 0) << "\n";
    out << "dead " << (companion.dead ? 1 : 0) << "\n";
    out << "name " << companion.name << "\n";
    out << "level " << companion.level << "\n";
    out << "exp " << companion.exp << "\n";
    out << "life " << companion.life << "\n";
    out << "skillpts " << companion.skill_points << "\n";
    out << "aura " << companion.pinned_aura << "\n";
    out << "skill " << companion.pinned_skill << "\n";
    out << "skills";
    for (const auto level : companion.skills) out << " " << int(level);
    out << "\n";
    for (const auto& item : companion.items) write_item_lines(out, item, item_tables);
    for (const auto& line : companion.unread) out << line << "\n";
    return out.str();
}

std::optional<Companion> companion_read(std::string_view text, const d2d::d2s::ItemTables* item_tables) {
    Companion companion;
    std::istringstream input{ std::string(text) };
    std::string line;
    if (!std::getline(input, line)) return std::nullopt;
    if (const auto version = trim(line); version != "D2DCOMPANION 1" && version != "D2DCOMPANION 2") return std::nullopt;
    bool saw_hired = false, saw_level = false;
    bool item_open = false;                             // a "prop" line belongs to the item just read
    while (std::getline(input, line)) {
        std::istringstream row(line);
        std::string key;
        if (!(row >> key)) continue;
        if (key != "prop") item_open = false;
        if (key == "hired") {
            int value = 0;
            if (saw_hired || !(row >> value) || (value != 0 && value != 1)) return std::nullopt;
            saw_hired = true;
            companion.hired = value != 0;
        }
        else if (key == "dead") { int value = 0; row >> value; companion.dead = value != 0; }
        else if (key == "name") { std::getline(row, companion.name); companion.name = trim(companion.name); }
        else if (key == "level") { row >> companion.level; saw_level = true; }
        else if (key == "exp") row >> companion.exp;
        else if (key == "life") row >> companion.life;
        else if (key == "skillpts" || key == "skill_points") row >> companion.skill_points;
        else if (key == "aura" || key == "pinned_aura") row >> companion.pinned_aura;
        else if (key == "skill" || key == "pinned_skill") row >> companion.pinned_skill;
        else if (key == "skills") {
            for (auto& level : companion.skills) { int value = 0; row >> value; level = std::uint8_t(std::clamp(value, 0, 20)); }
        } else if (key == "itemhex") {
            std::string data;
            row >> data;
            if (auto item = item_of(data, item_tables)) companion.items.push_back(*std::move(item));
            else companion.unread.push_back(trim(line));
        } else if (key == "item") {
            if (auto item = plain_item(row)) { companion.items.push_back(*std::move(item)); item_open = true; }
            else companion.unread.push_back(trim(line));
            continue;  // A damaged legacy item and its properties stay together.
        } else if (key == "prop") {
            if (!item_open) {
                companion.unread.push_back(trim(line));
                continue;
            }
            d2d::d2s::ItemProp prop;
            if (row >> prop.stat >> prop.param >> prop.value) companion.items.back().props.push_back(prop);
        }
        if (row.fail() && key != "itemhex") return std::nullopt;
    }
    if (!saw_hired || (companion.hired && !saw_level)) return std::nullopt;
    settle(companion);
    return companion;
}

std::string companion_save_file(const std::filesystem::path& path, const Companion& companion, const d2d::d2s::ItemTables* item_tables) {
    try {
        const auto text = companion_write(companion, item_tables);
        const auto back = companion_read(text, item_tables);
        if (!back || back->items.size() != companion.items.size()) return "the written companion didn't read back";
        return d2d::d2s::write_file_atomic(path, std::as_bytes(std::span(text)));
    } catch (const std::exception& error) {
        return error.what();
    }
}

// Free: he's meant to be there from Act 1 on.
MercOffer companion_offer(int player_level) {
    const auto fresh = make_companion(player_level);
    const auto stats = companion_stats(fresh.level);
    MercOffer offer;
    offer.id = kPaladinOfferId;
    offer.level = stats.level;
    offer.life = stats.life;
    offer.str = stats.str;
    offer.dex = stats.dex;
    offer.def = stats.defense;
    offer.dmg_min = stats.dmg_min;
    offer.dmg_max = stats.dmg_max;
    offer.exp = fresh.exp;
    offer.seed = 1;
    offer.name = kPaladinHireName;
    return offer;
}

}  // namespace d2d::rules
