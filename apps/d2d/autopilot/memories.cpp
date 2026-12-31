// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/memories.hpp"

#include "autopilot/bonds.hpp"

#include <save_file.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <ios>
#include <locale>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>

namespace d2d::client::living {
namespace {
constexpr std::size_t kBytes = 2097152, kHeroes = 512;
constexpr int kMaximum = 100000000;

bool date(int day) { return day > 0 && day <= 2932896; }
bool rank_valid(int rank) { return rank == 1 || rank == 2 || (rank >= 26 && rank <= 33); }

bool valid(std::string_view text, std::size_t limit = 64) {
    if (text.empty() || text.size() > limit || text.find_first_not_of(' ') == text.npos) return false;
    // Reject malformed UTF-8, control bytes and incomplete characters.
    for (std::size_t i = 0; i < text.size();) {
        const auto first = static_cast<unsigned char>(text[i++]);
        if (first < 32 || first == 127) return false;
        if (first < 128) continue;
        if (first < 194 || first > 244 || i == text.size()) return false;
        const auto second = static_cast<unsigned char>(text[i]);
        if ((first == 224 && second < 160) || (first == 237 && second >= 160)
            || (first == 240 && second < 144) || (first == 244 && second >= 144)) return false;
        for (int count = first < 224 ? 1 : first < 240 ? 2 : 3; count; --count)
            if (i == text.size() || (static_cast<unsigned char>(text[i++]) & 192) != 128) return false;
    }
    return true;
}

bool read_text(const std::filesystem::path& path, std::string& text) {
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    if (status.type() == std::filesystem::file_type::not_found) return true;
    if (error || !std::filesystem::is_regular_file(status)) return false;
    const auto size = std::filesystem::file_size(path, error);
    if (error || !size || size > kBytes) return false;
    std::ifstream input(path, std::ios::binary);
    text.resize(std::size_t(size));
    return input.read(text.data(), std::streamsize(size)) && input.peek() == std::char_traits<char>::eof() && !input.bad();
}

// One bounded row per hero, with a checksum to catch even a changed digit.
std::uint32_t checksum(std::string_view text) {
    std::uint32_t result = 2166136261U;
    for (const char letter : text) result = (result ^ static_cast<unsigned char>(letter)) * 16777619U;
    return result;
}

std::string encode(const auto& records) {
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << "party-memories-v1\n";
    for (const auto& [key, row] : records) {
        const auto& [leader, mode, name] = key;
        output << "hero " << std::quoted(leader) << ' ' << int(mode) << ' ' << std::quoted(name);
        for (const auto& win : row.wins) {
            output << ' ' << win.day;
            if (!win.day) continue;
            output << ' ' << win.level;
            for (const auto& other : win.company) output << ' ' << std::quoted(other);
        }
        output << ' ' << row.escaped << ' ' << row.lowest << ' ' << row.difficulty << ' ' << std::quoted(row.area)
               << ' ' << row.darkest << ' ' << row.deaths << ' ' << row.finds.size();
        for (const auto& found : row.finds)
            output << ' ' << found.day << ' ' << found.rank << ' ' << std::quoted(found.item) << ' ' << std::quoted(found.area);
        output << ' ' << row.ties.size();
        for (const auto& [other, tie] : row.ties) {
            output << ' ' << std::quoted(other) << ' ' << tie.saved << ' ' << tie.last;
            for (int day : tie.dates) output << ' ' << day;
        }
        output << '\n';
    }
    const auto check = checksum(output.view());
    output << "end " << check << '\n';
    return std::move(output).str();
}

bool decode(std::istringstream& input, LifeStory& row, const std::string& name) {
    for (auto& win : row.wins) {
        if (!(input >> win.day)) return false;
        if (!win.day) continue;
        if (!date(win.day) || !(input >> win.level) || win.level < 1 || win.level > 99) return false;
        bool empty = false;
        for (auto& other : win.company) {
            if (!(input >> std::quoted(other))) return false;
            if (other.empty()) empty = true;
            else if (empty || !valid(other) || other == name || std::ranges::count(win.company, other) != 1) return false;
        }
    }
    int count = 0;
    if (!(input >> row.escaped >> row.lowest >> row.difficulty >> std::quoted(row.area) >> row.darkest >> row.deaths >> count)
        || count < 0 || count > 5 || row.difficulty < 0 || row.difficulty > 2) return false;
    if (row.escaped) {
        if (!date(row.escaped) || row.lowest < 0 || row.lowest > 10 || !valid(row.area, 128)) return false;
    } else if (row.lowest != 11 || row.difficulty || !row.area.empty()) return false;
    if (row.darkest ? !date(row.darkest) || row.deaths < 3 || row.deaths > kMaximum : row.deaths != 0) return false;
    int last = 34;
    for (int i = 0; i < count; ++i) {
        auto& found = row.finds.emplace_back();
        if (!(input >> found.day >> found.rank >> std::quoted(found.item) >> std::quoted(found.area))
            || !date(found.day) || !rank_valid(found.rank) || found.rank > last || !valid(found.item, 256)
            || !valid(found.area, 128)) return false;
        last = found.rank;
    }
    if (!(input >> count) || count < 0 || count > 7) return false;
    for (int i = 0; i < count; ++i) {
        std::string other;
        Ally tie;
        if (!(input >> std::quoted(other) >> tie.saved >> tie.last) || !valid(other) || other == name
            || tie.saved < 0 || tie.saved > kMaximum || (tie.saved ? !date(tie.last) : tie.last != 0)) return false;
        for (auto& day : tie.dates) if (!(input >> day) || (day && !date(day))) return false;
        if (!row.ties.emplace(std::move(other), tie).second) return false;
    }
    return true;
}

int flags(const Bond* link) {
    if (!link) return 0;
    const auto stage = link->stage();
    return (stage == "Sworn" ? 7 : stage == "Friends" ? 3 : stage == "Companions" ? 1 : 0) | (link->rivals() ? 8 : 0);
}
}  // namespace

bool Memories::load() {
    if (file_.empty()) return true;
    if (!read_text(file_, original_)) return false;
    if (original_.empty()) return true;
    std::istringstream input(original_);
    input.imbue(std::locale::classic());
    std::string token;
    if (!(input >> token) || token != "party-memories-v1") return false;
    Table rows;
    while (input >> token && token == "hero") {
        std::string leader, name;
        int mode = 0;
        if (rows.size() >= kHeroes || !(input >> std::quoted(leader) >> mode >> std::quoted(name))
            || (mode != 0 && mode != 1) || !valid(leader) || !valid(name)) return false;
        auto [position, added] = rows.try_emplace(Key{ std::move(leader), mode == 1, name });
        if (!added || !decode(input, position->second, name)) return false;
    }
    if (token != "end" || encode(rows) != original_) return false;
    records_ = std::move(rows);
    return true;
}

void Memories::save() {
    if (blocked_ || file_.empty()) return;
    auto text = encode(records_);
    if (text == original_) return;
    std::string current;
    if (text.size() > kBytes || !read_text(file_, current) || current != original_
        || !d2s::write_file_atomic(file_, std::as_bytes(std::span(text))).empty()) blocked_ = true;
    else original_ = std::move(text);
}

int Memories::today() {
    return int(std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now()).time_since_epoch().count());
}

void Memories::start(const std::filesystem::path& path, const std::string& leader, bool hardcore, int difficulty) {
    if (file_ != path) {
        file_ = path;
        original_.clear();
        records_.clear();
        blocked_ = !load();
    }
    leader_ = leader;
    hardcore_ = hardcore;
    difficulty_ = difficulty;
    active_ = valid(leader) && difficulty >= 0 && difficulty <= 2;
    previous_.clear();
    joined_.clear();
    present_.clear();
}

void Memories::begin() {
    // Reuse the roster nodes across ticks. -2 means absent, -1 ambiguous.
    for (auto& person : present_) person.second = -2;
}

void Memories::bind(int id, const std::string& name) {
    if (!active_ || id < 0 || !valid(name) || (!joined_.contains(name) && joined_.size() >= 8)) return;
    auto [position, inserted] = present_.try_emplace(name, id);
    if (inserted) joined_.insert(name);
    else position->second = position->second == -2 ? id : -1;
}

const std::string* Memories::who(int id) const {
    if (active_ && id >= 0)
        for (const auto& [name, number] : present_) if (number == id) return &name;
    return nullptr;
}

LifeStory* Memories::edit(const std::string& name) {
    if (!active_ || !joined_.contains(name)) return nullptr;
    const Key key{ leader_, hardcore_, name };
    if (records_.size() >= kHeroes && !records_.contains(key)) { blocked_ = true; return nullptr; }
    return &records_[key];
}

const LifeStory& Memories::read(const std::string& name) const {
    static const LifeStory empty;
    const auto found = records_.find({ leader_, hardcore_, name });
    return found == records_.end() ? empty : found->second;
}

void Memories::win(int boss, std::span<const Witness> present, int day) {
    if (!active_ || !date(day) || boss < 0 || boss >= 5) return;
    const auto eligible = [&](const Witness& person) {
        const auto found = present_.find(person.name);
        return person.alive && person.level >= 1 && person.level <= 99 && found != present_.end() && found->second >= 0;
    };
    bool changed = false;
    for (const auto& person : present) {
        if (!eligible(person)) continue;
        auto* story = edit(person.name);
        if (!story) continue;
        auto& first = story->wins[std::size_t(difficulty_ * 5 + boss)];
        if (first.day) continue;
        first.day = day;
        first.level = person.level;
        std::size_t count = 0;
        for (const auto& other : present)
            if (count < 3 && eligible(other) && other.name != person.name && !std::ranges::contains(first.company, other.name))
                first.company[count++] = other.name;
        changed = true;
    }
    if (changed) save();
}

void Memories::revive(int helper, int fallen, int day) {
    const auto* saved = who(fallen);
    const auto* other = who(helper);
    if (!saved || !other || helper == fallen || !date(day)) return;
    if (auto* row = edit(*saved)) {
        if (row->ties.size() >= 7 && !row->ties.contains(*other)) return;
        auto& tie = row->ties[*other];
        tie.saved = std::min(kMaximum, tie.saved + 1);
        tie.last = day;
    }
}

void Memories::escape(int id, int percent, const std::string& area, int day) {
    const auto* name = who(id);
    if (!name || !date(day) || !valid(area, 128) || percent < 0 || percent > 10) return;
    if (auto* row = edit(*name); row && percent < row->lowest) {
        row->lowest = percent;
        row->difficulty = difficulty_;
        row->area = area;
        row->escaped = day;
    }
}

void Memories::find(const std::string& name, int rank, const std::string& item, const std::string& area, int day) {
    const auto found = present_.find(name);
    if (found == present_.end() || found->second < 0 || !rank_valid(rank) || !date(day)
        || !valid(item, 256) || !valid(area, 128)) return;
    if (auto* row = edit(name)) {
        auto& list = row->finds;
        const auto position = std::ranges::find_if(list, [&](const Discovery& entry) { return entry.rank < rank; });
        list.insert(position, Discovery{ day, rank, item, area });
        if (list.size() > 5) list.pop_back();
    }
}

void Memories::before(const Bonds& bonds) {
    for (const auto& first : joined_)
        for (const auto& second : joined_) if (first < second)
            previous_[{ first, second }] = flags(bonds.lookup(first, second));
}

void Memories::finish(const Bonds& bonds, int deaths, int day) {
    if (!active_ || !date(day)) return;
    for (const auto& name : joined_)
        if (deaths >= 3 && deaths <= kMaximum && deaths > read(name).deaths)
            if (auto* row = edit(name)) { row->deaths = deaths; row->darkest = day; }
    for (const auto& [pair, prior] : previous_) {
        const auto& [first, second] = pair;
        const int gained = flags(bonds.lookup(first, second)) & ~prior;
        if (!gained) continue;
        for (const auto* person : { &first, &second }) {
            const auto& other = person == &first ? second : first;
            auto* row = edit(*person);
            if (!row || (row->ties.size() >= 7 && !row->ties.contains(other))) continue;
            auto& dates = row->ties[other].dates;
            for (std::size_t i = 0; i < dates.size(); ++i) if ((gained & (1 << i)) && !dates[i]) dates[i] = day;
        }
    }
    active_ = false;
    if (!joined_.empty()) save();
}

std::string_view LifeStory::trusted() const {
    std::string_view best;
    int count = 0;
    for (const auto& [name, tie] : ties)
        if (tie.saved > count) { count = tie.saved; best = name; }
    return best;
}

// Older Bonds anecdotes use the same spacing as the personal journal.
// Reserve the unordered pair once for the session, across bot restarts.
bool Memories::shared(std::string_view first, std::string_view second) {
    if (!active_ || quiet_ < 5 || first == second) return false;
    const Key key{ leader_, hardcore_, std::string(std::min(first, second)) + "/" + std::string(std::max(first, second)) };
    if (!heard_.emplace(key, MemoryKind::count).second) return false;
    quiet_ = 0;
    return true;
}

Recollection Memories::talk(std::span<const std::string_view> speakers, int day, bool idle) {
    if (quiet_ < 5) ++quiet_;
    if (!active_ || !idle || quiet_ < 5 || speakers.size() < 2 || !date(day)) return {};
    Recollection best;
    int oldest = day + 1;  // Every week-old memory outranks every recent one.
    for (const auto name : speakers) {
        const Key key{ leader_, hardcore_, std::string(name) };
        const auto& story = read(std::get<2>(key));
        const auto consider = [&](MemoryKind kind, int when, std::string_view partner = {}) {
            if (!when || when >= oldest || heard_.contains({ key, kind })) return;
            for (const auto other : speakers) {
                if (other == name || (!partner.empty() && partner != other)) continue;
                if ((kind == MemoryKind::friendship || kind == MemoryKind::rivalry)
                    && heard_.contains({ Key{ leader_, hardcore_, std::string(other) }, kind })) continue;
                oldest = when;
                best = { kind, name, other, std::size_t((day + when) % 2) };
                break;
            }
        };
        for (const auto& victory : story.wins) consider(MemoryKind::triumph, victory.day);
        consider(MemoryKind::escape, story.escaped);
        for (const auto& found : story.finds) consider(MemoryKind::discovery, found.day);
        consider(MemoryKind::loss, story.darkest);
        for (const auto& [other, tie] : story.ties) {
            consider(MemoryKind::rescue, tie.last, other);
            for (std::size_t i = 0; i < 3; ++i) consider(MemoryKind::friendship, tie.dates[i], other);
            consider(MemoryKind::rivalry, tie.dates[3], other);
        }
    }
    if (best.kind != MemoryKind::count) {
        quiet_ = 0;
        heard_.emplace(Key{ leader_, hardcore_, std::string(best.speaker) }, best.kind);
        if (best.kind == MemoryKind::friendship || best.kind == MemoryKind::rivalry)
            heard_.emplace(Key{ leader_, hardcore_, std::string(best.listener) }, best.kind);
    }
    return best;
}
}  // namespace d2d::client::living
