// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: rules
// Paladin companion rules: hire, gear, backpack, pickup, skills, experience, sidecar text.
// Made-up item rows; no game data.

#include <companion/companion.hpp>
#include <d2s_items.hpp>
#include <rules.hpp>
#include <wear.hpp>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <optional>
#include <string>

using namespace d2d::rules;
namespace body = d2d::d2s::body_location;

namespace {

Tables made_up_tables() {
    Tables tables;
    tables.item_info["cap"] = { .width = 2, .height = 2, .type = "helm", .kind = 1 };
    tables.item_info["ssd"] = { .width = 1, .height = 3, .type = "swor", .kind = 2 };
    tables.item_info["buc"] = { .width = 2, .height = 2, .type = "shie", .kind = 1 };
    tables.item_info["hp1"] = { .width = 1, .height = 1, .type = "hpot", .kind = 0 };
    tables.item_info["rin"] = { .width = 1, .height = 1, .type = "ring", .kind = 0 };
    tables.item_info["leg"] = { .width = 1, .height = 3, .type = "ques", .kind = 2 };
    tables.item_info["box"] = { .width = 2, .height = 2, .type = "misc", .kind = 0 };
    tables.types["helm"] = { .body = { body::kHead, body::kHead } };
    tables.types["swor"] = { .equiv = { "weap", "" }, .body = { body::kRightArm, body::kLeftArm } };
    tables.types["shie"] = { .body = { body::kRightArm, body::kLeftArm } };
    tables.types["ring"] = { .body = { body::kRightRing, body::kLeftRing } };
    tables.types["hpot"] = {};
    tables.types["ques"] = { .body = { body::kRightArm, body::kLeftArm } };
    tables.types["misc"] = {};
    auto& skills = tables.class_skills[kPaladinClass];
    skills.resize(std::size_t(kCompanionSkillCount));
    for (auto& skill : skills) skill = { .name = "made up", .page = 1, .req_level = 1, .max_level = 20, .in_game = true };
    skills[5].req_level = 12;
    return tables;
}

d2d::d2s::Item made(const char* code, int quality = 2) {
    d2d::d2s::Item item;
    item.code = code;
    item.identified = true;
    item.quality = quality;
    return item;
}

bool wears(const Companion& companion, int slot, const std::string& code) {
    return std::ranges::any_of(companion.items, [&](const auto& item) {
        return item.location == d2d::d2s::item_location::kEquipped && item.slot == slot && item.code == code;
    });
}

void hire_and_death() {
    Companion companion;
    assert(hire_companion(companion, 10) && companion.level == 10 && companion.skill_points == 9);
    companion.dead = true;
    companion.life = 0;
    assert(!hire_companion(companion, 10) && companion.dead);      // a hire is no free revive
    assert(resurrect_companion(companion) && !companion.dead && companion.life == companion_stats(10).life);
    assert(!resurrect_companion(companion));
    assert(companion_resurrect_cost(10) > 0 && companion_resurrect_cost(90) <= 50000);
}

void gear_and_backpack(const Tables& tables) {
    auto companion = make_companion(20);
    std::optional<d2d::d2s::Item> held = made("cap");
    assert(!companion_wear(tables, companion, held, body::kTorso, 0) && held);      // not its place: still in hand
    assert(!companion_wear(tables, companion, held, 0, 21) && held);                // above his level
    assert(companion_wear(tables, companion, held, 0, 0) && !held && wears(companion, body::kHead, "cap"));
    held = made("cap", 4);
    assert(companion_wear(tables, companion, held, body::kHead, 0) && held && held->quality == 2);   // the old one comes back

    // The player was too weak for it: no mark of his to wear.
    std::optional<d2d::d2s::Item> marked = made("ssd");
    marked->flags = 0x4000;
    const bool wrong_slot = companion_wear(tables, companion, marked, body::kHead, 0);
    assert(!wrong_slot && marked && marked->flags == 0x4000);
    const bool outside = companion_stow(tables, companion, marked, 10, 0);
    assert(!outside && marked && marked->flags == 0x4000);
    assert(companion_can_wear(tables, companion, *marked, body::kRightArm, 0));
    assert(companion_wear(tables, companion, marked, 0, 0) && wears(companion, body::kRightArm, "ssd"));
    assert(std::ranges::none_of(companion.items, [](const auto& item) { return (item.flags & 0x4000) != 0; }));

    // The bag: inside its bounds, one item swaps, any of an item's cells takes it.
    assert(!companion_stow(tables, companion, held, 9, 3) && held);
    assert(!companion_stow(tables, companion, held, 40, 0) && held);
    assert(companion_stow(tables, companion, held, 2, 1) && !held);
    assert(!companion_take_cell(tables, companion, 4, 1));
    held = companion_take_cell(tables, companion, 3, 2);                            // its far corner
    assert(held && held->code == "cap");
    for (const char* code : { "leg", "box" }) {
        std::optional<d2d::d2s::Item> refused = made(code);
        assert(!companion_stow(tables, companion, refused, 0, 0) && refused);
    }
    std::optional<d2d::d2s::Item> quest = made("leg");
    const bool equipped = companion_wear(tables, companion, quest, body::kRightArm, 0);
    assert(!equipped && quest && wears(companion, body::kRightArm, "ssd"));
    auto none = Companion{};
    assert(!companion_stow(tables, none, held, 0, 0) && held);                      // not hired: nothing is lost
    const auto taken = companion_take_slot(tables, companion, body::kHead);
    assert(taken && taken->quality == 4 && !wears(companion, body::kHead, "cap"));
}

void pickup(const Tables& tables) {
    auto companion = make_companion(20);
    assert(companion_pickup(tables, companion, made("ssd"), 0) && wears(companion, body::kRightArm, "ssd"));
    assert(companion_pickup(tables, companion, made("buc"), 0) && wears(companion, body::kLeftArm, "buc"));
    assert(!companion_pickup(tables, companion, made("ssd"), 0));                   // plain, and he has one
    assert(!companion_pickup(tables, companion, made("hp1"), 0));                   // the player's potions
    assert(!companion_pickup(tables, companion, made("leg"), 0));                   // and quest items
    int bagged = 0;
    while (companion_pickup(tables, companion, made("cap", 4), 99)) ++bagged;       // can't wear it: carried till the bag is full
    assert(bagged == 10);
    companion.dead = true;
    assert(!companion_pickup(tables, companion, made("cap"), 0));
}

void skills(const Tables& tables) {
    auto companion = make_companion(3);
    assert(companion_skill_id(0) == 96 && companion_skill_id(29) == 125 && companion_skill_id(30) == -1);
    assert(companion_skill_index(kHolyShield) == 21 && companion_skill_index(95) == -1);
    assert(!companion_pin(companion, 96, false));                                   // not learned
    assert(!companion_learn(tables, companion, 5));                                 // level 12
    assert(!companion_learn(tables, companion, -1) && !companion_learn(tables, companion, 30));
    assert(companion_learn(tables, companion, 0) && companion_learn(tables, companion, 2) && companion.skill_points == 0);
    assert(!companion_learn(tables, companion, 0));
    assert(companion_pin(companion, 96, false) && companion_pin(companion, 98, true));
    assert(companion.pinned_skill == 96 && companion.pinned_aura == 98);
    assert(companion_pin(companion, 98, true) && companion.pinned_aura == -1);      // again: off

    assert(companion_gain_exp(companion, 0x7fffffff, 5) == 2 && companion.level == 5 && companion.skill_points == 2);   // not past the player
    assert(companion.exp < companion_exp_for_level(6));
    assert(companion_gain_exp(companion, 1, 5) == 0);
}

void sidecar(const Tables& tables) {
    auto companion = make_companion(12);
    assert(companion_learn(tables, companion, 2) && companion_pin(companion, 98, true));
    assert(companion_pickup(tables, companion, made("cap"), 0));
    companion.life = 17;
    const auto text = companion_write(companion, nullptr);
    const auto back = companion_read(text, nullptr);
    assert(back && back->hired && !back->dead && back->level == 12 && back->exp == companion.exp && back->life == 17);
    assert(back->skill_points == companion.skill_points && back->skills == companion.skills && back->pinned_aura == 98 && back->pinned_skill == -1);
    assert(wears(*back, body::kHead, "cap") && companion_write(*back, nullptr) == text);

    assert(!companion_read("not one", nullptr) && !companion_read("", nullptr));
    assert(!companion_read("D2DCOMPANION 2\n", nullptr));
    assert(!companion_read("D2DCOMPANION 2\nhired 1\nlevel invalid\n", nullptr));
    assert(!companion_read("D2DCOMPANION 2\nhired 1\nlevel 4\nskills 1 2\n", nullptr));
    const auto legacy = companion_read("D2DCOMPANION 1\nhired 1\nlevel 4\nlife 14 91\nitem broken\nprop 0 0 5\n", nullptr);
    assert(legacy && legacy->life == 14 && legacy->unread.size() == 2);
    assert(companion_write(*legacy, nullptr).contains("item broken\nprop 0 0 5\n"));
    const auto wild = companion_read("D2DCOMPANION 1\nhired 1\nlevel 5000\nskill_points -4\npinned_aura 9999\npinned_skill 96\n", nullptr);
    assert(wild && wild->level == 99 && wild->skill_points == 0 && wild->pinned_aura == -1 && wild->pinned_skill == -1);
    // An item line that can't be read stays in the file.
    const auto kept = companion_read("D2DCOMPANION 2\nhired 1\nlevel 2\nitemhex 10zz\n", nullptr);
    assert(kept && kept->unread.size() == 1 && kept->items.empty() && companion_write(*kept, nullptr).contains("itemhex 10zz"));
}

}  // namespace

int main() try {
    const auto tables = made_up_tables();
    hire_and_death();
    gear_and_backpack(tables);
    pickup(tables);
    skills(tables);
    sidecar(tables);
    std::printf("OK: Paladin companion hire, gear, backpack, pickup, skills, experience and sidecar text\n");
    return 0;
} catch (const std::exception& error) {
    std::printf("test_companion_rules: %s\n", error.what());
    return 1;
}
