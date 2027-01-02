// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/offline.hpp"

#include "autopilot/camp.hpp"
#include "autopilot/hud.hpp"
#include "common.hpp"
#include "items/items.hpp"
#include "load.hpp"
#include "panels/wide_hud.hpp"
#include "render/world_view.hpp"
#include "scene.hpp"
#include "screen.hpp"
#include "session.hpp"
#include "ui.hpp"

#include <character_store.hpp>
#include <d2s_items.hpp>
#include <font.hpp>
#include <inventory.hpp>
#include <item_text.hpp>
#include <level.hpp>
#include <level_ids.hpp>
#include <log.hpp>
#include <palette.hpp>
#include <save_file.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <fstream>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace d2d::client {

namespace {
using d2d::autopilot::Build;
constexpr int kTop = 142, kRow = 44;
// Who starts beside Lyra, by slot: Galen, Rurik, Rowan and Vex, the five with the fewest deaths (docs/autopilot.md).
constexpr std::array kStarters{ true, true, false, false, true, true, false };
constexpr std::string_view kClasses[] = { "Amazon", "Sorceress", "Necromancer", "Paladin", "Barbarian", "Druid", "Assassin" };

Build next_build(Build value) {
    if (value == Build::automatic) return Build::leveling;
    return value == Build::leveling ? Build::endgame : Build::automatic;
}

}  // namespace

d2d::game::Character OfflineParty::load(const Scene& scene, const std::filesystem::path& directory, const std::string& name,
                                         int cls, d2d::rules::Rng& rng) {
    const auto path = directory / (name + ".d2s");
    if (!std::filesystem::exists(path)) return made_character(scene, cls, name, false, true, rng);
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto length = input.tellg();
    if (length <= 0 || length > 16 * 1024 * 1024 || !input.seekg(0)) throw std::runtime_error("Cannot open " + name);
    std::vector<char> bytes(static_cast<std::size_t>(length));
    if (!input.read(bytes.data(), std::streamsize(bytes.size()))) throw std::runtime_error("Cannot read " + name);
    auto character = character_of_bytes(scene, std::as_bytes(std::span(bytes)));
    if (!character || character->name != name || character->character_class != cls || character->header.hardcore() || !character->expansion)
        throw std::runtime_error("Invalid offline party save for " + name);
    return *std::move(character);
}

// A hero joins: their save from the party's folder (a new character when there's none), saved back there.
void OfflineParty::join(ClientSession& session, Slot& slot) {
    auto& world = session.world;
    if (!world.characters || world.players.size() >= 8 || slot.player >= 0) return;
    if (!session.coop.empty()) { message = "Couch co-op players are in the game"; return; }
    if (std::ranges::any_of(world.players, [&](const auto& player) { return player->character.name == slot.name; })) {
        message = std::string(slot.name) + " is already in the game";
        return;
    }
    if (store_.dir == world.characters->dir && world.save_waits(slot.name)) {   // their file is the old one: what they moved would be theirs twice
        message = std::string(slot.name) + "'s save isn't written yet";
        return;
    }
    try {
        std::error_code made;
        std::filesystem::create_directories(store_.dir, made);
        if (made) throw std::runtime_error("Cannot make the party folder");
        auto character = load(*session.scene, store_.dir, slot.name, slot.cls, session.rng);
        slot.brain = std::make_unique<d2d::autopilot::Brain>();
        slot.brain->set_build(slot.build);
        auto& joined = world.join(character, false, &store_);
        for (auto& item : joined.character.items)
            if (camp::worn_slot(item) && world.by_hand.locked.contains(item.uid)) item.camp_locked = true;
        joined.offline_follower = true;   // the leader may outlast a new hero's stamina: they keep up
        slot.player = joined.id;
        slot.active = true;
        enabled = true;
    } catch (const std::exception& error) {
        slot.active = false;
        message = error.what();
        d2d::log::warn("Offline party: {}", message);
    }
}

// Not a party game (a network or LAN one): the roster stays as it was, unused.
void OfflineParty::leave() {
    independent = {};
    reset_camp();
    town_.cancel();
    available = enabled = open = false;
    for (auto& slot : slots) {
        slot.player = -1;
        slot.brain.reset();
    }
}

// d2d's own (game.exe has no offline party): any local softcore expansion hero may lead. The heroes are saved in a
// folder of the leader's, "<leader>-party" beside the leader's save, so they aren't in the
// character list; the --offline-party game (`fixed`) keeps them beside Lyra in its own folder.
// A leader's first roster is all on the bench (Lyra's: four joined), so a high-level hero
// doesn't take new level 1 heroes along unasked.
void OfflineParty::enter(ClientSession& session) {
    leave();
    message.clear();
    const auto& world = session.world;
    const auto& lead = world.lead().character;
    if (session.autopilot_hero != leader_) leader_.clear();       // another led since: the roster's read again
    if (!world.characters || !session.scene || lead.header.hardcore() || !lead.expansion || lead.name.empty()) return;
    if (fixed && lead.name != "Lyra") return;
    available = true;
    enabled = fixed;
    store_.dir = fixed ? world.characters->dir : world.characters->dir / (lead.name + "-party");
    store_.tables = world.characters->tables;
    if (leader_ != lead.name) {
        leader_ = lead.name;
        for (std::size_t index = 0; index < slots.size(); ++index) {
            slots[index].active = fixed && kStarters[index];
            slots[index].build = Build::automatic;
        }
        if (std::ifstream input(store_.dir / "roster.txt"); input) {
            int lead_build = 0;
            if (input >> lead_build && lead_build >= 0 && lead_build <= 2) session.autopilot.set_build(Build(lead_build));
            for (auto& slot : slots) {
                int plan = 0;
                bool active = false;
                if (!(input >> active >> plan) || plan < 0 || plan > 2) { message = "Incomplete roster"; break; }
                slot.active = active;
                slot.build = Build(plan);
            }
        }
    }
    for (auto& slot : slots)
        if (slot.active) join(session, slot);
    if (!message.empty()) open = true;
}

void OfflineParty::store(const ClientSession& session) {
    if (store_.dir.empty()) return;
    std::error_code made;
    std::filesystem::create_directories(store_.dir, made);
    auto roster = std::to_string(int(session.autopilot.status().build)) + "\n";
    for (const auto& slot : slots) roster += std::format("{} {}\n", int(slot.active), int(slot.build));
    if (const auto error = d2d::d2s::write_file_atomic(store_.dir / "roster.txt", std::as_bytes(std::span(roster))); !error.empty())
        message = "Could not save the roster";
}

void OfflineParty::tick(d2d::game::World& world, std::vector<d2d::game::Order>& orders) {
    // Rotate the first chance at unclaimed drops.
    for (std::size_t index = 0; index < slots.size(); ++index) {
        auto& slot = slots[(index + world.now / 120) % slots.size()];
        if (!slot.active || !slot.brain) continue;
        if (auto* member = world.player_by_id(slot.player)) slot.brain->assist(world, *member, orders);
    }
    rest(world, !orders.empty());
}

namespace {
constexpr camp::Box kLines{ 178, 67, 124, 34 };
constexpr camp::Box kLiving{ 308, 67, 131, 34 };
}  // namespace

void OfflineParty::rest(const d2d::game::World& world, bool orders) {
    if (!town_.enabled) return;
    namespace ids = d2d::rules::level_ids;
    const auto* map = world.level;
    if (!map || !ids::is_town(map->id) || world.split_levels) { town_.cancel(); return; }
    const auto& lead = world.lead().player;
    const bool busy = orders || std::ranges::any_of(world.players, [](const auto& hero) { return living::busy(*hero); });
    if (!town_.advance(map->id, { lead.x, lead.y }, busy)) return;

    if (town_.walks.empty() && town_.quiet != living::kSettle) {
        town_.cancel();
        return;
    }
    auto lanes = living::streets(*map);
    for (const auto& gate : world.portal)
        if (gate.level == map) lanes.stops.push_back({ gate.x, gate.y });
    for (std::size_t i = 0; i < std::min(map->npcs.size(), world.npc_states.size()); ++i)
        if (map->npcs[i].root == "monsters") {
            const auto& npc = world.npc_states[i];
            if (map->npcs[i].interact && (npc.x != map->npcs[i].x || npc.y != map->npcs[i].y))
                lanes.stops.push_back({ npc.x, npc.y });
            lanes.occupied.push_back({ npc.x, npc.y });
        }
    if (town_.quiet == living::kSettle) {
        const auto act = std::size_t(ids::act_of(map->id));
        for (std::size_t i = 0; i < slots.size(); ++i) {
            const auto& slot = slots[i];
            if (!slot.active || !slot.brain) continue;
            std::vector<living::Point> others;
            const d2d::game::World::Player* member = nullptr;
            for (const auto& hero : world.players) {
                if (hero->id == slot.player) member = hero.get();
                else others.push_back({ hero->player.x, hero->player.y });
            }
            if (member && member->offline_follower)
                town_.place(*map, lanes, others, act, member->id, { member->player.x, member->player.y }, i);
        }
    } else {
        for (const auto& walk : town_.walks) {
            if (!lanes.free(walk.to) || !living::reachable(*map, walk.from, walk.to)
                || std::ranges::any_of(lanes.occupied, [&](living::Point pos) {
                    return living::clearance(pos, walk.from, walk.to) < 0.8f;
                })) {
                town_.cancel();
                return;
            }
        }
    }
    town_.converse(true);
}

void OfflineParty::pose(const ClientSession& session, std::vector<Unit>& units) {
    if (!town_.enabled || town_.walks.empty()) return;
    const auto& view = session.view;
    if (!enabled || session.net_game || session.lan_host || session.lan_client
        || !view.level || view.level->id != town_.level || view.player.walking || view.dead
        || town_.leader != living::Point{ view.player.x, view.player.y }) {
        town_.cancel();
        return;
    }
    if (open || !session.focus_free() || session.left_panel_open() || session.scroll.open || session.loot_chooser.open
        || session.autopilot_hud.open() || session.driving_autopilot() || session.skillbar.wheel_on)
        town_.converse(false);
    const living::Exchange* story = nullptr;
    if (town_.line >= 0)
        story = &stories.choose(town_, slots, session.journey, session.party_meter.difficulty(),
                                 bonds.active() && session.coop.empty() ? &bonds : nullptr,
                                 bonds.active() && session.coop.empty() ? &memories : nullptr);
    for (auto& unit : units) {
        if (unit.npc > -4000 || std::size_t(-4000 - unit.npc) >= view.others.size()) continue;
        const auto& other = view.others[std::size_t(-4000 - unit.npc)];
        if (other.dead || other.ghost || other.mode >= 0 || other.unit.walking) continue;
        const auto pose = town_.pose(int(other.id), { unit.x, unit.y });
        if (!pose) continue;
        unit.x = pose->pos.x;
        unit.y = pose->pos.y;
        unit.dir = d2d::game::direction16(pose->face.x - unit.x, pose->face.y - unit.y);
        if (pose->walking) {
            const int mode = d2d::game::kModeTW;
            const auto* disguise = session.scene->disguise_anim(other.states, mode);
            unit.anim = disguise ? disguise : &session.scene->composite(other.cls, mode, other.gfx);
        } else if (!unit.says && unit.said.empty()) unit.said = story && story->first >= 0
            ? story->words(int(other.id), town_.line) : pose->text;
    }
}

void OfflineParty::select(const ClientSession& session, int index) {
    fitting_ = {};
    selected_ = index;
    const auto* name = slots[std::size_t(index)].name;
    history_.select(session.journey, name, session.party_meter.difficulty());
    personal_.select(memories.read(name), session.party_meter.career(name));
}

bool OfflineParty::inspect(const ClientSession& session, int hovered) {
    if (!available || open || !enabled || !d2d::game::in_town(session.world.level)) return false;
    const int index = camp::target(hovered, session.view.others, slots);
    if (index < 0) return false;
    select(session, index);
    open = true;
    return true;
}

namespace {
using CampHero = d2d::game::World::Player;

struct Option {
    const camp::Item* item;
    bool gift;
};

std::vector<Option> options(const d2d::game::World& world, const CampHero& member, int slot) {
    std::vector<Option> result;
    for (const auto* owner : std::array<const CampHero*, 2>{ &member, &world.lead() })
        for (const auto& item : owner->character.items)
            if (camp::candidate(world.game_data->rules, item, slot)) result.push_back({ &item, owner != &member });
    return result;
}

std::string_view assign(d2d::game::World& world, CampHero& member, const Option& option, int slot) {
    const auto& data = *world.game_data;
    const auto& item = *option.item;
    const auto print = item.uid;
    auto& lead = world.lead();
    auto& owner = member.character;
    const int cls = owner.header.cls;
    const auto& layout = data.inv_layout[std::size_t(cls)];
    auto trial = owner;
    auto kept = member.kept_weapon;
    const auto wearer = d2d::game::wearer(data, cls, owner.items, owner.stats);
    if (const auto why = camp::try_fit(data.rules, item, option.gift, trial.items, slot, wearer,
            d2d::game::required_level(data, item, cls), layout.cols, layout.rows, kept); !why.empty()) return why;
    if (slot == d2d::d2s::body_location::kBelt &&
        data.belts[std::size_t(d2d::game::belt_index(data, trial.items))].boxes <
        data.belts[std::size_t(d2d::game::belt_index(data, owner.items))].boxes) return "Cannot shrink the belt.";
    d2d::game::settle_requirements(data, trial);
    const auto put = std::ranges::find(trial.items, item.id, &camp::Item::id);
    if (put == trial.items.end() || !d2d::rules::item_usable(*put) || !camp::kept_others(owner.items, trial.items, slot))
        return "Would disable or displace other gear.";
    auto& donor = lead.character.items;
    const auto given = std::ranges::find(donor, item.id, &camp::Item::id);
    if (option.gift && (given == donor.end() || &*given != &item)) return "Leader's bag changed.";
    if (!world.by_hand.set_camp_lock(print, true)) return "Cannot save protection. No change.";
    if (option.gift) donor.erase(given);
    owner.items = std::move(trial.items);
    member.kept_weapon = kept;
    // The same post-equip refresh as World::tick_level, without advancing a tick.
    struct Restore {
        d2d::game::World& world;
        CampHero& previous;
        ~Restore() { world.act_as(previous); }
    } restore{ world, *world.actor };
    world.act_as(member);
    world.hand_skills(world.now);
    world.fight.gear_worn(world.now);
    const auto* weapon = d2d::rules::wielded_weapon(data.rules, owner.items);
    const auto base = weapon ? data.rules.item_base.find(weapon->code) : data.rules.item_base.end();
    member.player_combat.bow = base != data.rules.item_base.end() && base->second.wclass == "bow";
    return {};
}
}  // namespace

void OfflineParty::equipment(ClientSession& session, int x, int y) {
    auto& world = session.world;
    const camp::Layout layout(ui_width(), ui_height());
    auto& edit = fitting_;
    if (!d2d::game::in_town(world.level) || !world.game_data || !world.actor) return;
    auto* member = world.player_by_id(slots[std::size_t(selected_)].player);
    if (!member || !member->offline_follower) return;
    if (!edit.slot) {
        for (int place = 1; place <= d2d::d2s::body_location::kLast; ++place)
            if (layout.gear(place).contains(x, y)) edit.slot = place;
        return;
    }
    const auto clicked = [&](int index) { return camp::Fitting::control(layout, index).contains(x, y); };
    if (clicked(0)) { edit = {}; return; }
    const auto& lead = world.lead();
    if (member->held || member->ghost || member->body || member->away_until || !world.here(*member) ||
        lead.held || lead.ghost || lead.body || session.held || member->store.npc >= 0 || lead.store.npc >= 0) {
        edit.notice = "Close shops and clear both hands first.";
        return;
    }
    auto& items = member->character.items;
    const auto worn = std::ranges::find_if(items, [&](const auto& item) { return camp::worn_slot(item) == edit.slot; });
    if (clicked(1) && worn != items.end()) {
        if (!camp::assignable(world.game_data->rules, *worn, edit.slot)) { edit.notice = "This item cannot be locked."; return; }
        if (!world.by_hand.set_camp_lock(worn->uid, !worn->camp_locked)) { edit.notice = "Cannot save protection."; return; }
        worn->camp_locked = !worn->camp_locked;
        edit.candidate = -1;
        edit.notice = worn->camp_locked ? "Locked. Unlock before replacing." : "Unlocked. Sale protection stays.";
        return;
    }
    if (worn != items.end() && worn->camp_locked) { edit.notice = "Unlock first to change gear."; return; }
    const auto list = options(world, *member, edit.slot);
    if (clicked(2)) {
        edit.page = (edit.page + 1) % std::max(1, (int(list.size()) + 5) / 6);
        edit.candidate = -1;
        edit.notice.clear();
        return;
    }
    for (int row = 0; row < camp::Fitting::kRows; ++row) {
        const auto index = std::size_t(edit.page * camp::Fitting::kRows + row);
        if (index >= list.size() || !camp::Fitting::option(layout, row).contains(x, y)) continue;
        edit.candidate = list[index].item->id;
        edit.fingerprint = list[index].item->uid;
        edit.gift = list[index].gift;
        edit.notice = edit.gift ? "Equip transfers from leader and locks." : "Equip replaces this slot and locks it.";
        return;
    }
    if (!clicked(3) || edit.candidate < 0) return;
    for (const auto& option : list) {
        if (option.item->id != edit.candidate || option.item->uid != edit.fingerprint || option.gift != edit.gift) continue;
        const auto why = assign(world, *member, option, edit.slot);
        if (!why.empty()) edit.notice = why;
        else { edit = {}; session.publish(); }
        return;
    }
    edit.notice = "Bag changed. Select again.";
    edit.candidate = -1;
}

void OfflineParty::click(ClientSession& session, int mouse_x, int mouse_y) {
    if (independent.active() || independent.requested()) {
        message = "Reunite in town before changing the roster";
        return;
    }
    message.clear();
    town_.cancel();
    if (selected_ < 0 && kLines.contains(mouse_x, mouse_y)) {
        stories.toggle();
        return;
    }
    if (selected_ < 0 && kLiving.contains(mouse_x, mouse_y)) {
        town_.enabled = !town_.enabled;
        return;
    }
    if (selected_ >= 0) {
        const camp::Layout layout(ui_width(), ui_height());
        if (layout.close().contains(mouse_x, mouse_y)) open = false;
        else if (layout.roster().contains(mouse_x, mouse_y)) reset_camp();
        else if (const int index = layout.pick(mouse_x, mouse_y); index >= 0) select(session, index);
        else if (layout.switch_view().contains(mouse_x, mouse_y)) {
            fitting_ = {};
            if (personal_.shown) personal_.shown = false;
            else if (history_.shown) {
                history_.shown = false;
                personal_.shown = true;
                personal_.page = 0;
            } else history_.shown = true;
        } else if (personal_.shown) {
            if (layout.newer().contains(mouse_x, mouse_y) && personal_.page) --personal_.page;
            if (layout.older().contains(mouse_x, mouse_y) && personal_.page + 1 < personal_.pages()) ++personal_.page;
        } else if (history_.shown) history_.click(layout, mouse_x, mouse_y);
        else equipment(session, mouse_x, mouse_y);
        return;
    }
    if (d2d::game::in_town(session.world.level) && camp::kCampButton.contains(mouse_x, mouse_y)) {
        const auto joined = std::ranges::find_if(slots, [](const Slot& slot) { return slot.player >= 0; });
        select(session, joined == slots.end() ? 0 : int(joined - slots.begin()));
        return;
    }
    if (mouse_x >= 616 && mouse_x < 712 && mouse_y >= 67 && mouse_y < 101) { open = false; return; }
    if (mouse_y < kTop || mouse_y >= kTop + kRow * 8) return;
    const int row = (mouse_y - kTop) / kRow;
    if (mouse_x >= 446 && mouse_x < 605) {
        if (row == 0) session.autopilot.set_build(next_build(session.autopilot.status().build));
        else {
            auto& slot = slots[std::size_t(row - 1)];
            slot.build = next_build(slot.build);
            if (slot.brain) slot.brain->set_build(slot.build);
        }
    } else if (row > 0 && mouse_x >= 612 && mouse_x < 711) {
        if (!d2d::game::in_town(session.world.level)) { message = "Change the lineup in town"; return; }
        auto& slot = slots[std::size_t(row - 1)];
        if (!slot.active) join(session, slot);
        else {
            if (const auto error = session.save(); !error.empty()) { message = "Save failed. Member kept."; return; }
            if (const auto error = session.world.leave(slot.player); !error.empty()) message = error;
            slot.active = false;
            slot.player = -1;
            slot.brain.reset();
            enabled = fixed || std::ranges::any_of(slots, [](const Slot& each) { return each.player >= 0; });
        }
        session.publish();
    } else return;
    store(session);
}

void OfflineParty::draw(const Canvas& framebuffer, const ClientSession& session, int mouse_x, int mouse_y) const {
    const auto& scene = *session.scene;
    const auto& pal = scene.act_pal.entries().empty() ? scene.pal : scene.act_pal;
    const auto& font = scene.font_small.line_height() > 0 ? scene.font_small : scene.font;
    const int width = fb_width(framebuffer);
    const int offset = open ? (width - ui_width()) / 2 : 0;   // ponytail: laid out for 800x600; at 640x480 its edges are cut off
    const auto text = [&](int left, int top, std::string_view value, bool gold = false) {
        font.draw_tinted(framebuffer, std::uint32_t(width), std::uint32_t(fb_height()), pal, left + offset, top, value,
                         gold ? 249 : 222, gold ? 211 : 229, gold ? 129 : 231);
    };
    const auto box = [&](int left, int top, int wide, int high, bool accent = false) {
        framebuffer.box(left + offset, top, left + offset + wide, top + high, { 16, 18, 21, 255 });
        framebuffer.outline(left + offset, top, left + offset + wide, top + high,
                            accent ? d2d::palette::Rgba{ 189, 146, 79, 255 } : d2d::palette::Rgba{ 78, 70, 62, 255 });
    };
    const auto count = session.world.players.size();
    if (!open) {
        if (session.game_menu.open || session.hireling.open || session.left_panel_open()) return;
        const int drop = party_portraits(session.world).empty() ? 0 : kPortraitsDrop;
        box(80, 46 + drop, 155, 23);
        text(89, 50 + drop, enabled ? std::format("F8   Party   {} / 8", count) : std::string("Party"), true);
        return;
    }
    if (d2d::game::in_town(session.world.level) && selected_ >= 0) {
        const camp::Layout layout(ui_width(), ui_height());
        const auto card = [&](camp::Box rect, bool active) {
            box(rect.x, rect.y, rect.width, rect.height, active);
        };
        const auto control = [&](camp::Box rect, std::string_view label) {
            card(rect, rect.contains(mouse_x, mouse_y));
            text(rect.x + (rect.width - font.measure(label)) / 2, rect.y + 6, label, true);
        };
        const auto fit = [&](std::string value, int pixels) {
            if (font.measure(value) <= pixels) return value;
            while (!value.empty() && font.measure(value) + font.measure("...") > pixels) {
                auto start = value.size() - 1;
                while (start && (static_cast<unsigned char>(value[start]) & 0xc0) == 0x80) --start;
                value.resize(start);
            }
            return value + "...";
        };
        const auto member_of = [&](const Slot& slot) {
            const auto& players = session.world.players;
            const auto found = std::ranges::find_if(players, [&](const auto& player) {
                return slot.player >= 0 && player->id == slot.player && player->offline_follower;
            });
            return found == players.end() ? nullptr : found->get();
        };
        card(layout.frame(), true);
        const int left = layout.left + 14, top = layout.top;
        const int difficulty = session.party_meter.difficulty();
        text(left, top + 14, std::format("CAMP    /    {}    /    Paused", d2d::autopilot::difficulty_label(difficulty)), true);
        control(layout.roster(), "Roster");
        control(layout.close(), "Close");
        const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        for (int index = 0; index < int(slots.size()); ++index) {
            const auto& slot = slots[std::size_t(index)];
            const auto rect = layout.portrait(index);
            card(rect, index == selected_ || rect.contains(mouse_x, mouse_y));
            const int middle = rect.x + rect.width / 2;
            if (const auto* member = member_of(slot); member && !member->ghost && !member->body) {
                const auto& look = member->character.appearance;
                const auto& anim = scene.composite(slot.cls, d2d::game::kModeTN,
                    look ? *look : scene.starting_gear[std::size_t(slot.cls)]);
                draw_composite(framebuffer, anim, pal, index < 3 ? 2 : 0,
                               std::uint32_t(now) + std::uint32_t(index * 317), middle + offset, rect.y + 89);
            } else {
                const auto& icon = scene.class_icons[std::size_t(slot.cls)];
                if (icon.total_frames()) {
                    const auto& frame = icon.frame(0, 0);
                    blit_sprite(framebuffer, frame, pal, middle + offset - int(frame.width) / 2, rect.y + 14);
                }
                const std::string_view state = member ? "Fallen" : "Bench";
                text(middle - font.measure(state) / 2, rect.y + 76, state);
            }
            text(middle - font.measure(slot.name) / 2, rect.y + 100, slot.name, selected_ == index);
        }
        const auto& slot = slots[std::size_t(selected_)];
        const auto* member = member_of(slot);
        const auto record = session.party_meter.career(slot.name);
        const auto current = session.party_meter.read(slot.name);
        const std::string level = member ? std::format("  L{}", member->character.stats.get(d2d::d2s::kLevel)) : std::string{};
        const auto detail = [&](int height, const std::string& label, bool gold = false) {
            text(left, top + height, fit(label, 214), gold);
        };
        detail(169, std::format("{}  /  {}{}", slot.name, kClasses[slot.cls], level), true);
        detail(186, std::format("{} / {}", camp::distinction(record), build_name(slot.build, slot.cls)));
        detail(204, "THIS GAME", true);
        detail(220, std::format("{} damage   {} kills", current.total() / 256, current.kills));
        detail(238, "HALL OF FAME", true);
        detail(254, std::format("{} games   {} kills", record.games, record.kills));
        detail(270, std::format("{} wins   {} best 5s", record.damage_wins, record.burst / 256));
        if (bonds.active() && session.coop.empty() && !session.lan_client && !session.lan_host && !session.net_game) {
            if (bonds.warning()) text(left + 246, top + 14, "Bonds unsaved", true);
            for (const bool rival : { false, true }) {
                const auto [other, link] = bonds.strongest(slot.name, rival);
                const int row = rival ? 332 : 292;
                const std::string_view label = rival ? "Rival" : "Friend";
                if (!link) detail(row, std::format("{}  /  --", label));
                else {
                    const std::string_view stage = rival ? (link->rivals() ? "Rivals" : "Contenders") : link->stage();
                    detail(row, std::format("{}  {}  /  {}", label, other, stage), true);
                    detail(row + 16, link->reason(rival));
                }
            }
        }
        control(layout.switch_view(), personal_.shown ? "View equipment" : history_.shown ? "View journal" : "View history");
        const int right = layout.gear(1).x;
        if (personal_.shown) {
            text(right, top + 171, memories.warning() ? "Memories unsaved" : "PERSONAL JOURNAL    /    UTC", true);
            for (std::size_t row = 0; row < camp::Journal::kRows; ++row) {
                const auto index = personal_.page * camp::Journal::kRows + row;
                if (index >= personal_.lines.size()) break;
                const auto& line = personal_.lines[index];
                text(right, top + 193 + int(row) * 19, fit(line.text, 348), line.gold);
            }
            control(layout.newer(), "Previous");
            control(layout.older(), "Next");
            text(right + 112, top + 394, fit(std::format("{} / {}", personal_.page + 1, personal_.pages()), 136));
            return;
        }
        if (history_.shown) {
            text(right, top + 171, "PARTY MOMENTS    /    UTC", true);
            if (history_.positions.empty()) text(right, top + 202, "No party moments yet with this leader.");
            for (std::size_t row = 0; row < camp::History::kRows; ++row) {
                const auto* event = history_.entry(session.journey, row);
                if (!event) break;
                const int y = top + 193 + 38 * int(row);
                const auto time = std::chrono::sys_seconds{ std::chrono::seconds(event->stamp) };
                text(right, y, std::format("{:%F %R}", time), true);
                text(right, y + 16, fit(event->title, 348));
            }
            control(layout.newer(), "Newer");
            control(layout.older(), "Older");
            text(right + 136, top + 394, std::format("{} / {}", history_.page + 1, history_.pages()));
            return;
        }
        if (member && fitting_.slot) {
            const auto& edit = fitting_;
            const int place = edit.slot;
            const auto& items = member->character.items;
            const auto worn = std::ranges::find_if(items, [&](const auto& item) { return camp::worn_slot(item) == place; });
            const bool locked = worn != items.end() && worn->camp_locked;
            const auto label = [&](const auto& item) { return d2d::game::item_label(scene, item, difficulty).text; };
            text(right, top + 171, std::format("{}   /   {}", camp::kPlaces[std::size_t(place - 1)], locked ? "Locked" : "Select from bags"), true);
            text(right, top + 192, worn == items.end() ? "Empty slot" : fit("Worn: " + label(*worn), 344));
            const auto list = options(session.world, *member, place);
            const auto action = [&](int index, std::string_view title) { control(camp::Fitting::control(layout, index), title); };
            action(0, "Back");
            if (worn != items.end()) action(1, locked ? "Unlock" : "Lock");
            if (!locked && list.size() > camp::Fitting::kRows) action(2, "Next");
            if (!locked && edit.candidate >= 0) action(3, "Equip");
            const camp::Item* hover = nullptr;
            if (locked) text(right, top + 227, "The AI cannot replace this item.");
            else if (list.empty()) text(right, top + 227, "No eligible items in either backpack.");
            else for (int row = 0; row < camp::Fitting::kRows; ++row) {
                const auto index = std::size_t(edit.page * camp::Fitting::kRows + row);
                if (index >= list.size()) break;
                const auto& choice = list[index];
                const auto rect = camp::Fitting::option(layout, row);
                const bool chosen = edit.candidate == choice.item->id && edit.fingerprint == choice.item->uid && edit.gift == choice.gift;
                card(rect, chosen);
                text(right + 5, rect.y + 4, choice.gift ? "Leader" : slot.name, true);
                text(right + 84, rect.y + 4, fit(label(*choice.item), 257), chosen);
                if (rect.contains(mouse_x, mouse_y)) hover = choice.item;
            }
            text(right, top + 365, fit(edit.notice, 346), true);
            if (hover) draw_hover_text(framebuffer.part(offset, ui_width()), scene,
                d2d::game::item_lines(scene, *hover, int(member->character.stats.get(d2d::d2s::kLevel)), nullptr,
                                      &items, { difficulty }), right, right + 350, mouse_y + 12, mouse_y - 12);
            return;
        }
        text(right, top + 171, "Click a slot to change    /    * Locked", true);
        if (!member) {
            text(right, top + 206, "On the bench. Join from Roster to see gear.");
            return;
        }
        const auto& owner = member->character;
        std::array<const d2d::d2s::Item*, camp::kPlaces.size()> worn{};
        for (const auto& item : owner.items)
            if (const int place = camp::worn_slot(item)) worn[std::size_t(place - 1)] = &item;
        int hover = 0;
        for (int place = 1; place <= int(worn.size()); ++place) {
            const auto rect = layout.gear(place);
            const auto* item = worn[std::size_t(place - 1)];
            if (item && rect.contains(mouse_x, mouse_y)) hover = place;
            if (hover == place || place % 2) card(rect, hover == place);
            text(right + 5, rect.y + 2, std::format("{}{}", item && item->camp_locked ? "*" : "", camp::kPlaces[std::size_t(place - 1)]));
            text(right + 93, rect.y + 2, item ? fit(d2d::game::item_label(scene, *item, difficulty).text, 249) : "-", item != nullptr);
        }
        if (hover) {
            const auto rect = layout.gear(hover);
            const auto lines = d2d::game::item_lines(scene, *worn[std::size_t(hover - 1)],
                int(owner.stats.get(d2d::d2s::kLevel)), nullptr, &owner.items, { difficulty });
            draw_hover_text(framebuffer.part(offset, ui_width()), scene, lines, rect.x, rect.x + rect.width,
                            rect.y + rect.height, rect.y);
        }
        return;
    }
    box(68, 60, 664, 478, true);
    box(kLines.x, kLines.y, kLines.width, kLines.height, true);
    text(kLines.x + 8, kLines.y + 9, stories.overhead ? "Reactions On" : "Reactions Off", stories.overhead);
    box(kLiving.x, kLiving.y, kLiving.width, kLiving.height, true);
    text(kLiving.x + 8, kLiving.y + 9, town_.enabled ? "Living Towns On" : "Living Towns Off", town_.enabled);
    if (d2d::game::in_town(session.world.level)) {
        const auto rect = camp::kCampButton;
        box(rect.x, rect.y, rect.width, rect.height, true);
        text(rect.x + 20, rect.y + 9, "Visit Camp", true);
    }
    text(85, 79, std::format("Party {} / 8", count), true);
    box(616, 67, 96, 34, true);
    text(628, 76, "F8  Close", true);
    text(92, 116, "Hero", true);
    text(216, 116, "Class", true);
    text(348, 116, "Level", true);
    text(453, 116, "Build", true);
    text(623, 116, "Roster", true);
    for (int index = 0; index < 8; ++index) {
        const int top = kTop + index * kRow;
        const Slot* slot = index ? &slots[std::size_t(index - 1)] : nullptr;
        const int player_id = slot ? slot->player : session.hero.id;
        const auto found = std::ranges::find_if(session.world.players, [&](const auto& player) { return player->id == player_id; });
        const auto* member = found == session.world.players.end() ? nullptr : found->get();
        const int cls = slot ? slot->cls : session.hero.character.character_class;
        const Build build = slot ? slot->build : session.autopilot.status().build;
        box(84, top, 632, 40);
        text(94, top + 12, slot ? slot->name : session.hero.character.name, member != nullptr);
        text(216, top + 12, kClasses[cls]);
        if (member) text(350, top + 12, member->ghost ? "Ghost" : member->away_until != 0 ? "In town" : std::to_string(member->character.stats.get(d2d::d2s::kLevel)));
        box(446, top + 4, 159, 32, true);
        text(455, top + 12, build_name(build, cls), true);
        if (slot) box(612, top + 4, 99, 32, member == nullptr);
        text(625, top + 12, !slot ? "Leader" : member ? "Bench" : "Join", !member);
    }
    const std::string hint = independent.trip().runner >= 0
        ? (independent.requested() ? std::string(independent.trip().activity()) + ". Press I to recall." : "Regroup in the same town.")
        : independent.requested() ? "Independent guards on. Press I to recall to town."
        : independent.active() ? "Waiting for everyone in the same town. I cancels recall."
        : "I: guards. 1-7: send follower to Countess (Galen 1, Ember 7).";
    text(92, 505, message.empty() ? hint : message, true);
}

}  // namespace d2d::client
