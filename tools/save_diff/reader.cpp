// SPDX-License-Identifier: GPL-3.0-or-later
// One .d2s on stdin, one JSON snapshot on stdout. No game session or save store.
#include <d2s.hpp>
#include <d2s_items.hpp>
#include <d2s_write.hpp>
#ifdef SAVE_DIFF_MPQ
#include <mpq.hpp>
#endif
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace fs = std::filesystem;
using namespace d2d::d2s;

static std::string quote(std::string_view value) {
    std::string s = "\"";
    for (const char c : value) {
        const auto n = static_cast<unsigned char>(c);
        if (n < 32 || n >= 127 || c == '"' || c == '\\') s += std::format("\\u{:04x}", unsigned(n));
        else s += c;
    }
    return s + '"';
}

template<class Range, class Print>
static void array(std::ostream& out, const Range& values, Print print) {
    bool first = true;
    out << '[';
    for (const auto& v : values) {
        if (!first) out << ',';
        first = false;
        print(out, v);
    }
    out << ']';
}

static void number(std::ostream& out, int n) { out << n; }

static void item_json(std::ostream& out, const Item& it) {
    out << "{\"code\":" << quote(it.code) << ",\"uid\":" << it.uid
        << ",\"place\":[" << it.location << ',' << it.slot << ',' << it.panel << ',' << it.column << ',' << it.row << ']'
        << ",\"quality\":" << it.quality << ",\"ilvl\":" << it.ilvl << ",\"identified\":" << it.identified
        << ",\"ethereal\":" << it.ethereal << ",\"quantity\":" << it.quantity << ",\"sockets\":" << it.sockets
        << ",\"defense\":" << it.defense << ",\"durability\":" << it.durability
        << ",\"max_durability\":" << it.max_durability << ",\"set_id\":" << it.set_id
        << ",\"unique_id\":" << it.unique_id << ",\"runeword_id\":" << it.runeword_id
        << ",\"prefix\":" << it.prefix << ",\"suffix\":" << it.suffix << ",\"affixes\":";
    array(out, it.affixes, number);
    const auto property = [](std::ostream& s, const ItemProp& p) {
        s << '[' << p.stat << ',' << p.param << ',' << p.value << ']';
    };
    out << ",\"properties\":";
    array(out, it.props, property);
    out << ",\"set_properties\":";
    array(out, it.set_props, property);
    out << ",\"contents\":";
    array(out, it.socketed_items, item_json);
    out << '}';
}

struct Tables {
    fs::path dir;
#ifdef SAVE_DIFF_MPQ
    d2d::mpq::Stack stack;
#endif
    Tables() {
        if (const char* path = std::getenv("D2_SAVE_DIFF_TABLES"); path && *path) {
            dir = path;
            return;
        }
#ifdef SAVE_DIFF_MPQ
        const auto* mpqs = std::getenv("D2_MPQ_DIR");
        const auto* patch = std::getenv("D2_PATCH_INSTALLER");
        if (!mpqs || !patch) throw std::runtime_error("Set D2_MPQ_DIR and D2_PATCH_INSTALLER or use --tables");
        stack.push_installer(patch);
        if (fs::exists(fs::path(mpqs)/"d2exp.mpq")) stack.push(fs::path(mpqs)/"d2exp.mpq");
        stack.push(fs::path(mpqs)/"d2data.mpq");
#else
        throw std::runtime_error("This standalone reader needs --tables or --header-only");
#endif
    }

    d2d::txt::Table get(const std::string& name) const {
#ifdef SAVE_DIFF_MPQ
        if (dir.empty()) {
            const auto bytes = stack.read("data\\global\\excel\\" + name + ".txt");
            if (bytes.empty()) throw std::runtime_error("Archive lacks " + name);
            return d2d::txt::Table(bytes);
        }
#endif
        std::ifstream file(dir/(name+".txt"), std::ios::binary);
        if (!file) throw std::runtime_error("Missing table " + name + ".txt");
        std::string raw((std::istreambuf_iterator<char>(file)), {});
        if (raw.empty()) throw std::runtime_error("Empty table " + name);
        return d2d::txt::Table(std::as_bytes(std::span(raw)));
    }
};

static void full(std::ostream& out, std::span<const std::byte> save, const Header& h) {
    Tables tables;
    const auto types = tables.get("ItemTypes");
    const auto t = ItemTables::from(tables.get("ItemStatCost"), tables.get("armor"),
                                   tables.get("weapons"), tables.get("misc"), &types);
    const auto stats = parse_stats(save, t);
    const auto at = stats.items_at;
    if (at + 4 > save.size() || save[at] != std::byte{'J'} || save[at+1] != std::byte{'M'})
        throw std::runtime_error("Missing player item list");
    const auto player = parse_items(save, t);
    const auto corpse = parse_corpse(save, t);
    if (corpse.end == corpse.begin) throw std::runtime_error("Missing corpse list or mismatched tables");
    const auto merc = parse_merc(save, t);
    const auto golem = parse_golem(save, t);
    if (h.expansion() && (!merc.has || !golem.has))
        throw std::runtime_error("Missing expansion item sections or mismatched tables");
    out << ",\"stats\":";
    array(out, stats.values, [](std::ostream& s, std::int64_t n) { s << n; });
    out << ",\"skills\":";
    array(out, stats.skills, number);
    const auto levels = tables.get("Levels");
    std::array<std::string, 40> waypoints{};
    for (std::size_t i = 0; i < levels.size(); ++i) {
        const auto value = levels.get(i, "Waypoint");
        if (value.empty()) continue;
        const int wp = std::stoi(std::string(value));
        if (wp >= 0 && std::size_t(wp) < waypoints.size())
            waypoints[std::size_t(wp)] = levels.get(i, "LevelName");
    }
    out << ",\"waypoint_names\":";
    array(out, waypoints, [](std::ostream& s, const std::string& n) { s << quote(n); });
    const auto skills = tables.get("Skills");
    constexpr std::string_view classes[] = {"ama","sor","nec","pal","bar","dru","ass"};
    std::vector<std::string> names;
    for (std::size_t i = 0; i < skills.size(); ++i)
        if (skills.get(i,"charclass") == classes[h.cls]) names.emplace_back(skills.get(i,"skill"));
    out << ",\"skill_names\":";
    array(out, names, [](std::ostream& s, const std::string& n) { s << quote(n); });
    out << ",\"items\":{\"hero\":";
    array(out, player, item_json);
    out << ",\"corpse\":";
    array(out, corpse.items, item_json);
    out << ",\"mercenary\":";
    array(out, merc.items, item_json);
    out << ",\"golem\":[";
    if (golem.item) item_json(out, *golem.item);
    out << "]}";
}

int main(int argc, char** argv) try {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
#endif
    const bool header_only = argc == 2 && std::string_view(argv[1]) == "--header-only";
    if (!header_only && argc != 1) return 2;
    std::string input((std::istreambuf_iterator<char>(std::cin)), {});
    const auto save = std::as_bytes(std::span(input));
    const auto h = parse_header(save);
    std::uint32_t length{}, checksum{};
    std::memcpy(&length, save.data()+8, 4);
    std::memcpy(&checksum, save.data()+12, 4);
    if (length != save.size() || checksum != save_checksum(save)) throw std::runtime_error("Length or checksum mismatch");
    if (!sections_good(save)) throw std::runtime_error("Missing or damaged quest and waypoint sections");
    std::ostringstream out;
    out << "{\"name\":" << quote(h.name) << ",\"class\":" << int(h.cls) << ",\"level\":" << int(h.level)
        << ",\"difficulty\":" << h.active_difficulty() << ",\"act\":" << h.active_act()+1
        << ",\"weapon_set\":" << h.weapon_set << ",\"merc_dead\":" << h.merc_dead << ",\"merc_exp\":" << h.merc_exp
        << ",\"merc_type\":" << h.merc_type << ",\"merc_seed\":" << h.merc_seed
        << ",\"progression\":" << int(h.progression) << ",\"status\":" << int(h.status) << ",\"quests\":";
    const auto bytes = [](std::ostream& s, const auto& row) { array(s, row, number); };
    array(out, h.quests, bytes);
    out << ",\"waypoints\":";
    array(out, h.waypoints, bytes);
    if (!header_only) full(out, save, h);
    std::cout << out.str() << "}\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 2;
}
