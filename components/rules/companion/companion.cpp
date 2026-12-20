// SPDX-License-Identifier: GPL-3.0-or-later
// Bodies of companion.hpp.
#include "companion/companion.hpp"

#include <points.hpp>
#include <wear.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <utility>

namespace d2d::rules {

namespace {

constexpr int kPaladinStartLife = 55, kPaladinLifePerLevel = 12;
constexpr int kPaladinStartMana = 20, kPaladinManaPerLevel = 4;
constexpr int kPaladinStartStr = 25, kPaladinStartDex = 20;

int type_body_slot(const Tables& tables, std::string_view type) {
    auto walk = [&](auto&& self, std::string_view code) -> int {
        const auto found = tables.types.find(std::string(code));
        if (found == tables.types.end()) return 0;
        if (found->second.body[0] > 0) return found->second.body[0];
        if (found->second.body[1] > 0) return found->second.body[1];
        for (const auto& parent : found->second.equiv)
            if (!parent.empty()) if (const int slot = self(self, parent); slot > 0) return slot;
        return 0;
    };
    return walk(walk, type);
}

bool bag_fits(const Tables& tables, const Companion& companion, const d2d::d2s::Item& item, int& column, int& row) {
    std::vector<const d2d::d2s::Item*> placed;
    for (const auto& held : companion.items)
        if (held.location == d2d::d2s::item_location::kStored && held.panel == d2d::d2s::item_panel::kInventory)
            placed.push_back(&held);
    const auto [width, height] = item_size(tables, item.code);
    std::tie(column, row) = free_spot(tables, placed, kCompanionBagCols, kCompanionBagRows, width, height, true);
    return column >= 0;
}

void put_bag(Companion& companion, d2d::d2s::Item item, int column, int row) {
    item.location = d2d::d2s::item_location::kStored;
    item.panel = d2d::d2s::item_panel::kInventory;
    item.slot = 0;
    item.column = column;
    item.row = row;
    companion.items.push_back(std::move(item));
}

void wear_item(Companion& companion, d2d::d2s::Item item, int slot) {
    item.location = d2d::d2s::item_location::kEquipped;
    item.slot = slot;
    item.column = 0;
    item.row = 0;
    item.panel = 0;
    companion.items.push_back(std::move(item));
}

std::string trim(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    return std::string(text);
}

}  // namespace

std::uint32_t companion_exp_for_level(int level) {
    const int clamped = std::clamp(level, 1, 99);
    return std::uint32_t(50 * clamped * clamped);
}

int companion_level_of(std::uint32_t exp) {
    int level = 1;
    while (level < 99 && exp >= companion_exp_for_level(level + 1)) ++level;
    return level;
}

CompanionStats companion_stats(const Companion& companion) {
    CompanionStats stats;
    stats.level = std::max(companion.level, 1);
    const int gained = stats.level - 1;
    stats.life = kPaladinStartLife + kPaladinLifePerLevel * gained;
    stats.mana = kPaladinStartMana + kPaladinManaPerLevel * gained;
    stats.str = kPaladinStartStr + gained;
    stats.dex = kPaladinStartDex + gained;
    stats.dmg_min = 2 + gained / 2;
    stats.dmg_max = 6 + gained;
    stats.defense = 10 + gained * 2;
    stats.attack_rating = 20 + gained * 5;
    return stats;
}

Companion make_companion(int player_level) {
    Companion companion;
    companion.hired = true;
    companion.dead = false;
    companion.level = std::clamp(player_level, 1, 99);
    companion.exp = companion_exp_for_level(companion.level);
    const auto stats = companion_stats(companion);
    companion.max_life = companion.life = stats.life;
    companion.max_mana = companion.mana = stats.mana;
    companion.str = stats.str;
    companion.dex = stats.dex;
    companion.skill_points = std::max(companion.level - 1, 0);
    return companion;
}

bool hire_companion(Companion& companion, int player_level) {
    if (companion.hired && !companion.dead) return false;
    if (companion.hired && companion.dead) return resurrect_companion(companion);
    companion = make_companion(player_level);
    return true;
}

int companion_resurrect_cost(int level) {
    return std::min(std::max(level, 1) * std::max(level, 1) / 2 * 15, 50000);
}

bool resurrect_companion(Companion& companion) {
    if (!companion.hired || !companion.dead) return false;
    companion.dead = false;
    const auto stats = companion_stats(companion);
    companion.max_life = stats.life;
    companion.life = stats.life;
    companion.max_mana = stats.mana;
    companion.mana = stats.mana;
    return true;
}

int companion_wear_slot(const Tables& tables, const d2d::d2s::Item& item, const Companion& companion) {
    if (!item.identified) return 0;
    const auto stats = companion_stats(companion);
    const Wearer wearer{ kPaladinClass, companion.str > 0 ? companion.str : stats.str, companion.dex > 0 ? companion.dex : stats.dex, companion.level };
    const auto* info = info_of(tables, item);
    int slot = 0;
    if (info) slot = type_body_slot(tables, info->type);
    if (slot == 0 && info) {
        if (info->kind == 2) slot = d2d::d2s::body_location::kRightArm;
        else if (info->kind == 1) slot = d2d::d2s::body_location::kTorso;
    }
    if (slot == d2d::d2s::body_location::kRightRing || slot == d2d::d2s::body_location::kLeftRing) {
        const bool right = std::ranges::any_of(companion.items, [](const auto& worn) {
            return worn.location == d2d::d2s::item_location::kEquipped && worn.slot == d2d::d2s::body_location::kRightRing;
        });
        slot = right ? d2d::d2s::body_location::kLeftRing : d2d::d2s::body_location::kRightRing;
    }
    if (slot < d2d::d2s::body_location::kFirst || slot > d2d::d2s::body_location::kLast) return 0;
    if (info && !can_wear(tables, item, slot, wearer)) return 0;
    return slot;
}

std::optional<d2d::d2s::Item> companion_give(Companion& companion, d2d::d2s::Item item, const Tables& tables, int slot) {
    if (!companion.hired || companion.dead) return item;
    if (slot >= d2d::d2s::body_location::kFirst && slot <= d2d::d2s::body_location::kLast) {
        if (companion_wear_slot(tables, item, companion) != slot && companion_wear_slot(tables, item, companion) != 0) {
            const int wearable = companion_wear_slot(tables, item, companion);
            if (wearable != slot && !(slot == d2d::d2s::body_location::kLeftArm && wearable == d2d::d2s::body_location::kRightArm))
                return item;
        } else if (companion_wear_slot(tables, item, companion) == 0) {
            return item;
        }
        std::optional<d2d::d2s::Item> swapped;
        if (const auto found = std::ranges::find_if(companion.items, [&](const auto& worn) {
                return worn.location == d2d::d2s::item_location::kEquipped && worn.slot == slot;
            }); found != companion.items.end()) {
            swapped = std::move(*found);
            companion.items.erase(found);
            swapped->location = d2d::d2s::item_location::kCursor;
            swapped->slot = 0;
        }
        wear_item(companion, std::move(item), slot);
        return swapped;
    }
    int column = 0, row = 0;
    if (!bag_fits(tables, companion, item, column, row)) return item;
    put_bag(companion, std::move(item), column, row);
    return std::nullopt;
}

std::optional<d2d::d2s::Item> companion_take_slot(Companion& companion, int slot) {
    const auto found = std::ranges::find_if(companion.items, [&](const auto& worn) {
        return worn.location == d2d::d2s::item_location::kEquipped && worn.slot == slot;
    });
    if (found == companion.items.end()) return std::nullopt;
    auto item = std::move(*found);
    companion.items.erase(found);
    item.location = d2d::d2s::item_location::kCursor;
    item.slot = 0;
    return item;
}

std::optional<d2d::d2s::Item> companion_take_cell(Companion& companion, int column, int row) {
    const auto found = std::ranges::find_if(companion.items, [&](const auto& held) {
        return held.location == d2d::d2s::item_location::kStored && held.panel == d2d::d2s::item_panel::kInventory
            && held.column == column && held.row == row;
    });
    if (found == companion.items.end()) return std::nullopt;
    auto item = std::move(*found);
    companion.items.erase(found);
    item.location = d2d::d2s::item_location::kCursor;
    return item;
}

bool companion_pickup(Companion& companion, d2d::d2s::Item item, const Tables& tables) {
    if (!companion.hired || companion.dead) return false;
    item.identified = true;
    const int slot = companion_wear_slot(tables, item, companion);
    if (slot > 0) {
        const bool occupied = std::ranges::any_of(companion.items, [&](const auto& worn) {
            return worn.location == d2d::d2s::item_location::kEquipped && worn.slot == slot;
        });
        if (!occupied) {
            wear_item(companion, std::move(item), slot);
            return true;
        }
    }
    int column = 0, row = 0;
    if (!bag_fits(tables, companion, item, column, row)) return false;
    put_bag(companion, std::move(item), column, row);
    return true;
}

int companion_skill_id(const Tables& tables, int skill_index) {
    if (skill_index < 0 || skill_index >= kCompanionSkillCount) return -1;
    if (std::size_t(kPaladinClass) < tables.class_skills.size() && std::size_t(skill_index) < tables.class_skills[kPaladinClass].size()) {
        const auto& row = tables.class_skills[kPaladinClass][std::size_t(skill_index)];
        if (!row.name.empty()) {
            // Skills.txt id is not on ClassSkill; fall through to the stock ids unless a test filled names only.
        }
    }
    return kPaladinSkillIds[std::size_t(skill_index)];
}

int companion_skill_level(const Companion& companion, int skill_index) {
    if (skill_index < 0 || skill_index >= kCompanionSkillCount) return 0;
    return companion.skills[std::size_t(skill_index)];
}

bool companion_can_learn(const Tables& tables, const Companion& companion, int skill_index) {
    if (companion.skill_points <= 0 || skill_index < 0 || skill_index >= kCompanionSkillCount) return false;
    if (std::size_t(kPaladinClass) < tables.class_skills.size() && !tables.class_skills[kPaladinClass].empty())
        return can_learn(tables, kPaladinClass, skill_index, companion.skills, companion.level,
                         { companion.str, 0, companion.dex, 0 });
    const int points = companion.skills[std::size_t(skill_index)];
    return points < 20 && companion.level >= 1 + points;
}

bool companion_learn(const Tables& tables, Companion& companion, int skill_index) {
    if (!companion_can_learn(tables, companion, skill_index)) return false;
    ++companion.skills[std::size_t(skill_index)];
    --companion.skill_points;
    const int id = companion_skill_id(tables, skill_index);
    if (companion.pinned_skill < 0) companion.pinned_skill = id;
    return true;
}

bool companion_pin(const Tables& tables, Companion& companion, int skill_id, bool aura) {
    int index = -1;
    for (int skill_index = 0; skill_index < kCompanionSkillCount; ++skill_index)
        if (companion_skill_id(tables, skill_index) == skill_id) { index = skill_index; break; }
    if (index < 0 || companion.skills[std::size_t(index)] == 0) return false;
    if (aura) companion.pinned_aura = skill_id;
    else companion.pinned_skill = skill_id;
    return true;
}

void companion_gain_exp(Companion& companion, std::uint32_t amount) {
    if (!companion.hired || companion.dead || amount == 0) return;
    companion.exp += amount;
    const int next = companion_level_of(companion.exp);
    if (next <= companion.level) return;
    companion.skill_points += next - companion.level;
    companion.level = next;
    const auto stats = companion_stats(companion);
    companion.max_life = stats.life;
    companion.life = stats.life;
    companion.max_mana = stats.mana;
    companion.mana = stats.mana;
    companion.str = stats.str;
    companion.dex = stats.dex;
}

std::filesystem::path companion_path(const std::filesystem::path& save_dir, std::string_view character_name) {
    return save_dir / (std::string(character_name) + ".companion");
}

std::string companion_write(const Companion& companion) {
    std::ostringstream out;
    out << "D2DCOMPANION 1\n";
    out << "hired " << (companion.hired ? 1 : 0) << "\n";
    out << "dead " << (companion.dead ? 1 : 0) << "\n";
    out << "name " << companion.name << "\n";
    out << "level " << companion.level << "\n";
    out << "exp " << companion.exp << "\n";
    out << "life " << companion.life << " " << companion.max_life << "\n";
    out << "mana " << companion.mana << " " << companion.max_mana << "\n";
    out << "str " << companion.str << "\n";
    out << "dex " << companion.dex << "\n";
    out << "skillpts " << companion.skill_points << "\n";
    out << "aura " << companion.pinned_aura << "\n";
    out << "skill " << companion.pinned_skill << "\n";
    out << "skills";
    for (const auto level : companion.skills) out << " " << int(level);
    out << "\n";
    for (const auto& item : companion.items) {
        out << "item " << item.location << " " << item.slot << " " << item.column << " " << item.row << " " << item.panel
            << " " << item.code << " " << (item.identified ? 1 : 0) << " " << item.quality << " " << item.ilvl
            << " " << item.durability << " " << item.max_durability << "\n";
        for (const auto& prop : item.props)
            out << "prop " << prop.stat << " " << prop.param << " " << prop.value << "\n";
    }
    return out.str();
}

std::optional<Companion> companion_read(std::string_view text) {
    Companion companion;
    std::istringstream input{ std::string(text) };
    std::string line;
    if (!std::getline(input, line) || trim(line) != "D2DCOMPANION 1") return std::nullopt;
    d2d::d2s::Item* last = nullptr;
    while (std::getline(input, line)) {
        std::istringstream row(line);
        std::string key;
        if (!(row >> key)) continue;
        if (key == "hired") { int value = 0; row >> value; companion.hired = value != 0; }
        else if (key == "dead") { int value = 0; row >> value; companion.dead = value != 0; }
        else if (key == "name") { std::getline(row, companion.name); companion.name = trim(companion.name); }
        else if (key == "level") row >> companion.level;
        else if (key == "exp") row >> companion.exp;
        else if (key == "life") row >> companion.life >> companion.max_life;
        else if (key == "mana") row >> companion.mana >> companion.max_mana;
        else if (key == "str") row >> companion.str;
        else if (key == "dex") row >> companion.dex;
        else if (key == "skillpts") row >> companion.skill_points;
        else if (key == "aura") row >> companion.pinned_aura;
        else if (key == "skill") row >> companion.pinned_skill;
        else if (key == "skills") {
            for (auto& level : companion.skills) { int value = 0; row >> value; level = std::uint8_t(std::clamp(value, 0, 20)); }
        } else if (key == "item") {
            d2d::d2s::Item item;
            int identified = 1;
            row >> item.location >> item.slot >> item.column >> item.row >> item.panel >> item.code >> identified >> item.quality >> item.ilvl
                >> item.durability >> item.max_durability;
            item.identified = identified != 0;
            companion.items.push_back(std::move(item));
            last = &companion.items.back();
        } else if (key == "prop" && last) {
            d2d::d2s::ItemProp prop;
            row >> prop.stat >> prop.param >> prop.value;
            last->props.push_back(prop);
        }
    }
    if (companion.level < 1) companion.level = companion_level_of(companion.exp);
    return companion;
}

bool companion_save_file(const std::filesystem::path& path, const Companion& companion) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) return false;
    const auto text = companion_write(companion);
    file.write(text.data(), std::streamsize(text.size()));
    return bool(file);
}

std::optional<Companion> companion_load_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::nullopt;
    const std::string text{ std::istreambuf_iterator<char>(file), {} };
    return companion_read(text);
}

MercOffer companion_offer(int player_level) {
    Companion fresh = make_companion(player_level);
    const auto stats = companion_stats(fresh);
    MercOffer offer;
    offer.id = kPaladinOfferId;
    offer.level = stats.level;
    offer.life = stats.life;
    offer.str = stats.str;
    offer.dex = stats.dex;
    offer.cost = 0;
    offer.def = stats.defense;
    offer.dmg_min = stats.dmg_min;
    offer.dmg_max = stats.dmg_max;
    offer.exp = fresh.exp;
    offer.seed = 1;
    offer.name = kPaladinHireName;
    return offer;
}

}  // namespace d2d::rules
