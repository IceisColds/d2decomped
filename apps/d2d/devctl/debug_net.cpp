// SPDX-License-Identifier: GPL-3.0-or-later
// devctl `debug` sub-verbs for joined games, local co-op and chat
// (docs/control_channel.md). In name order: a new one goes where it sorts.

#include "debug.hpp"

#include <companion.hpp>
#include <join.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <optional>
#include <string>
#include <utility>

namespace d2d::client {

void DebugVerbs::add_net() {
    add("alt", [this](const Args& args) -> Reply {   // hold "Show Items" (Alt) as if pressed: `debug alt on|off`
        session.alt_held = args.size() >= 3 && args[2] == "on";
        return std::string("ok\n");
    });
    add("chat", [this](const Args& args) -> Reply {   // a chat line shown as received (its look; no one is told)
        if (args.size() < 3) return std::nullopt;
        std::string text = args[2];
        for (std::size_t i = 3; i < args.size(); ++i) text += " " + args[i];
        session.add_chat(text);
        return std::string("ok\n");
    });
    add("chatlog", [this](const Args& /*args*/) -> Reply {   // the chat lines on screen now, oldest first (a LAN game's chat and news)
        std::string out;
        for (const auto& line : session.chat_lines) out += line.text + "\n";
        return out + "ok\n";
    });
    add("net", [this](const Args& /*args*/) -> Reply {   // a joined game: where the host has us, where d2d has us (act subtiles), and how far apart
        if (!session.net_game || !session.level) return std::nullopt;
        const float local_x = (session.hero.player.x + float(session.level->world_x)) * 5.f, local_y = (session.hero.player.y + float(session.level->world_y)) * 5.f;
        std::string out = std::format("host {:.0f} {:.0f} local {:.0f} {:.0f} apart {:.1f} units {} trade {} self {}\n", session.net_game->host_x, session.net_game->host_y, local_x, local_y,
                                      std::hypot(session.net_game->host_x - local_x, session.net_game->host_y - local_y), session.net_game->units.size(), session.net_game->trade.state, session.net_game->self_id);
        for (const auto& other : session.view.others)   // the other players: id, name, cell
            out += std::format("player\t{}\t{}\t{:.1f}\t{:.1f}\n", other.id, other.name, other.unit.x, other.unit.y);
        return out + "ok\n";
    });
    add("netsend", [this](const Args& args) -> Reply {   // a raw C->S packet to the host, hex bytes (live checks)
        if (args.size() < 3 || !session.net_game) return std::nullopt;
        d2d::net::Bytes packet;
        for (std::size_t i = 2; i < args.size(); ++i) {
            char* end = nullptr;
            const unsigned long byte = std::strtoul(args[i].c_str(), &end, 16);
            if (args[i].empty() || *end != '\0' || byte > 0xff) return std::string("err not a hex byte: ") + args[i] + "\n";
            packet.push_back(std::uint8_t(byte));
        }
        session.net_game->send_items({ std::move(packet) });
        return std::string("ok\n");
    });
    // Drive the same save/re-entry path as the bot, with no ticks between observations.
    add("offline", [this](const Args& args) -> Reply {
        auto& party = session.offline_party;
        auto& world = session.world;
        if (args.size() != 3 || !party.enabled || !session.scene || (args[2] != "clock" && !session.autopilot.paused()))
            return "err pause the offline party first\n";
        using d2d::autopilot::ClientAction;
        if (args[2] == "restart" || args[2] == "next") {
            if (args[2] == "next" && world.lead().character.header.active_difficulty() >= 2) return "err last difficulty\n";
            session.restart_autopilot(args[2] == "next" ? ClientAction::next_difficulty : ClientAction::save_and_restart);
            return party.message.empty() ? "ok\n" : "err " + party.message + "\n";
        }
        if (args[2] == "timeout" && party.fixed && world.shared_screen() && !world.lead().ghost) {
            // Advance only the bot clock. No follower can reach the leader during this wait.
            world.lead().pmode = d2d::game::kModeDD;
            world.become_ghost(world.lead());
            session.autopilot.set_paused(false);
            for (unsigned tick = 0; tick < 30000 / d2d::game::kTickMs; ++tick)
                session.drive_autopilot();
            session.autopilot.set_paused(true);
            return party.message.empty() ? "ok\n" : "err " + party.message + "\n";
        }
        if (args[2] == "fall" && party.fixed) {
            // An hour into the session the party falls: the running loop itself starts the next game.
            constexpr std::uint32_t hour_ms = 60 * 60 * 1000;
            session.clock.game_ms += hour_ms;
            session.world_ms += hour_ms;
            for (auto& member : world.players) {   // all of them, or one raises the leader
                member->pmode = d2d::game::kModeDD;
                world.become_ghost(*member);
            }
            session.autopilot.set_paused(false);
            return "ok\n";
        }
        if (args[2] == "clock")   // how far the World's clock is behind the game's: under a tick, or it runs fast to catch up
            return std::format("{}\nok\n", session.clock.game_ms - session.world_ms);
        if (args[2] == "seed" && party.fixed) {
            int index = 0;
            for (auto& member : world.players) {
                world.act_as(*member);
                auto& hero = member->character;
                hero.stats.values[d2d::d2s::kLevel] = 2;
                hero.stats.values[d2d::d2s::kExp] = 550 + index;
                hero.stats.values[d2d::d2s::kGold] = 1000 + index;
                world.set_waypoint(1 + index);
                hero.header.quests[0][2] |= 1;   // Den reward
                if (!member->companion.hired && !d2d::game::companion_hire(world)) {
                    world.act_as(world.lead());
                    return "err cannot hire companion\n";
                }
                ++index;
            }
            world.act_as(world.lead());
            return "ok\n";
        }
        if (args[2] != "status") return "err offline status|seed|restart|timeout|next|fall|clock\n";
        std::string out;
        for (const auto& member : world.players) {
            const auto& hero = member->character;
            int plan = int(session.autopilot.status().build);
            for (const auto& slot : party.slots)
                if (slot.player == member->id && slot.brain) plan = int(slot.brain->status().build);
            out += std::format("{} {} {} {} {} {} {} {}", hero.name, plan, hero.header.active_difficulty(),
                               hero.stats.get(d2d::d2s::kLevel), hero.stats.get(d2d::d2s::kExp), hero.stats.get(d2d::d2s::kGold),
                               int(member->companion.hired), member->companion.level);
            for (const auto& item : hero.items)
                out += std::format(" {}:{}:{}:{}:{}:{}:{}:{}", item.code, item.location, item.slot, item.column,
                                   item.row, item.quality, item.durability, item.quantity);
            out += "\n";
        }
        return out + "ok\n";
    });
    add("party", [this](const Args& args) -> Reply {   // the Party screen with three sample players (no joined game needed): `debug party on|off`
        session.party_preview.clear();
        if (args.size() >= 3 && args[2] == "on")
            session.party_preview = { { 2, "Ally", 3, 25, 1, 1, 0, "Rogue Encampment", false }, { 3, "Stranger", 4, 12, 0xffff, 0, 1, {}, false },
                                   { 4, "Rival", 6, 40, 0xffff, 2, 0, {}, true, 0, 8 } };
        session.party.open = !session.party_preview.empty();
        return std::string("ok\n");
    });
    add("players", [this](const Args& args) -> Reply {   // the game's players (local co-op): id, name, cell, seat (-1: the first player's), mode (-1 none), ghost, level id[, quest q's bits]
        const int quest = args.size() >= 3 ? std::atoi(args[2].c_str()) : -1;
        if (args.size() >= 3 && (quest < 0 || quest >= 48)) return std::string("err quest 0..47\n");
        std::string out;
        for (const auto& player : session.world.players) {
            const auto coop_player = std::ranges::find(session.coop, player->id, &ClientSession::CoopPlayer::id);
            const auto* at_level = player->on_level ? player->on_level : session.world.level;
            out += std::format("{}\t{}\t{:.2f}\t{:.2f}\t{}\t{}\t{}\t{}", player->id, player->character.name, player->player.x, player->player.y,
                               coop_player == session.coop.end() ? -1 : coop_player->seat, player->pmode, int(player->ghost), at_level ? at_level->id : -1);
            if (quest >= 0) {
                const auto& header = player->character.header;
                const auto& bits = header.quests[std::size_t(std::clamp(header.active_difficulty(), 0, 2))];
                out += std::format("\t{:#06x}", bits[std::size_t(quest * 2)] | bits[std::size_t(quest * 2 + 1)] << 8);
            }
            out += "\n";
        }
        return out + "ok\n";
    });
    add("roster", [this](const Args& /*args*/) -> Reply {   // the joining pads' rosters: seat, stage, pick, entries (* greyed)
        std::string out;
        for (const auto& coop_player : session.coop) {
            if (!coop_player.roster) continue;
            const auto& roster = *coop_player.roster;
            out += std::format("{}\t{}\t{}\t", coop_player.seat, int(roster.stage), roster.pick);
            for (const auto& entry : roster.entries) out += (entry.usable ? "" : "*") + entry.name + ",";
            out += "\t" + roster.name + "\n";
        }
        return out + "ok\n";
    });
    add("tradestate", [this](const Args& args) -> Reply {   // a joined game: the trade's state, set here (its window's look; the host isn't told)
        if (args.size() < 3 || !session.net_game) return std::nullopt;
        session.net_game->trade.state = std::atoi(args[2].c_str());
        return std::string("ok\n");
    });
    add("typing", [this](const Args& args) -> Reply {   // the chat edit box open with this text (its look; nothing is sent)
        std::string text;
        for (std::size_t i = 2; i < args.size(); ++i) text += (i > 2 ? " " : "") + args[i];
        session.chat_typing = std::move(text);
        return std::string("ok\n");
    });
    add("view", [this](const Args& /*args*/) -> Reply {   // what this screen was last told: its level, the monsters (and their positions summed), the other players (a LAN joiner's View)
        const auto& view = session.view;
        std::string others;
        for (const auto& other : view.others) others += (others.empty() ? "" : ",") + other.name;
        double spread = 0;                                     // where the monsters are, summed: it changes as they move
        for (const auto& monster : view.monsters) spread += monster.unit.x + monster.unit.y;
        const auto nearest = std::ranges::min_element(view.monsters, {}, [&](const auto& monster) { return std::hypot(monster.unit.x - view.player.x, monster.unit.y - view.player.y); });
        const std::string closest = nearest == view.monsters.end() ? std::string("-") : std::format("{:.1f},{:.1f}", nearest->unit.x, nearest->unit.y);
        std::string ids;                                       // the monsters' unit ids: which ones they are
        for (const auto& monster : view.monsters) ids += (ids.empty() ? "" : ",") + std::to_string(monster.id);
        return std::format("ok level={} monsters={} others={} ground={} where={:.1f} near={} ids={}\n", view.level ? view.level->id : -1, view.monsters.size(), others.empty() ? "-" : others, view.ground.size(), spread, closest, ids.empty() ? "-" : ids);
    });
}

}  // namespace d2d::client
