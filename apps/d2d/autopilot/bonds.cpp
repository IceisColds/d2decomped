// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/bonds.hpp"

#include <save_file.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iomanip>
#include <ios>
#include <istream>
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
constexpr int kLimit = 100000000;
constexpr std::size_t kBytes = 262144, kRows = 2048;

bool valid(std::string_view name) {
    return !name.empty() && name.size() <= 32 && std::ranges::none_of(name, [](unsigned char letter) {
        return letter < 33 || letter == 127 || letter == '"' || letter == '\\';
    });
}

bool read_name(std::istream& input, std::string& name) {
    input >> std::ws;
    if (input.get() != '"') return false;
    return std::getline(input, name, '"') && !input.eof() && valid(name);
}

bool read_text(const std::filesystem::path& path, std::string& text, bool& missing) {
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    missing = status.type() == std::filesystem::file_type::not_found;
    if (missing) return true;
    if (error || !std::filesystem::is_regular_file(status)) return false;
    const auto length = std::filesystem::file_size(path, error);
    if (error || !length || length > kBytes) return false;
    std::ifstream input(path, std::ios::binary);
    text.resize(std::size_t(length));
    return input.read(text.data(), std::streamsize(length)) && input.peek() == std::char_traits<char>::eof() && !input.bad();
}

bool bounded(const Bond& row) {
    for (const int number : { row.friendship, row.rivalry, row.ticks, row.raises, row.escapes, row.bosses,
                              row.damage, row.kills, row.leads })
        if (number < 0 || number > kLimit) return false;
    const int friends = row.raises + row.escapes + row.bosses;
    const int rivals = row.damage + row.kills + row.leads;
    return (friends || rivals) && row.friendship <= friends && row.rivalry <= rivals
        && (friends == 0) == (row.friendship == 0) && (rivals == 0) == (row.rivalry == 0);
}

void add(int& value, int amount = 1) { value = std::min(kLimit, value + amount); }

bool close_score(std::int64_t first, std::int64_t second, std::int64_t minimum) {
    const auto high = std::max(first, second);
    return std::min(first, second) >= minimum && high - std::min(first, second) <= high / 10;
}
}  // namespace

std::string Bond::reason(bool competition) const {
    if (competition) {
        if (leads) return std::format("Hall lead changes: {}", leads);
        if (kills >= damage) return std::format("Close kill races: {}", kills);
        return std::format("Close damage races: {}", damage);
    }
    if (raises) return std::format("Revives together: {}", raises);
    if (escapes) return std::format("Shared escapes: {}", escapes);
    return std::format("Act bosses together: {}", bosses);
}

bool Bonds::load() {
    if (file_.empty()) return true;
    if (!read_text(file_, original_, missing_)) return false;
    if (missing_) return true;
    std::istringstream input(original_);
    input.imbue(std::locale::classic());
    std::string token;
    if (!(input >> token) || token != "party-bonds-v1") return false;
    Table loaded;
    while (input >> token && token == "pair") {
        int mode = 0;
        std::string leader, first, second;
        Bond row;
        if (loaded.size() >= kRows || !read_name(input, leader) || !(input >> mode)
            || !read_name(input, first) || !read_name(input, second)
            || !(input >> row.friendship >> row.rivalry >> row.ticks >> row.raises >> row.escapes >> row.bosses
            >> row.damage >> row.kills >> row.leads)) return false;
        if ((mode != 0 && mode != 1) || first >= second || !bounded(row)) return false;
        if (!loaded.emplace(Key{ std::move(leader), mode == 1, std::move(first), std::move(second) }, row).second) return false;
    }
    if (token != "end" || input >> token || !input.eof()) return false;
    records_ = std::move(loaded);
    return true;
}

bool Bonds::save() {
    if (file_.empty()) return true;
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << "party-bonds-v1\n";
    for (const auto& [key, row] : records_) {
        const auto& [leader, mode, first, second] = key;
        output << "pair " << std::quoted(leader) << ' ' << int(mode) << ' ' << std::quoted(first) << ' ' << std::quoted(second)
               << ' ' << row.friendship << ' ' << row.rivalry << ' ' << row.ticks << ' ' << row.raises << ' ' << row.escapes
               << ' ' << row.bosses << ' ' << row.damage << ' ' << row.kills << ' ' << row.leads << '\n';
    }
    output << "end\n";
    auto text = std::move(output).str();
    if (text.size() > kBytes) return false;
    std::string current;
    bool missing = false;
    if (!read_text(file_, current, missing) || missing != missing_ || current != original_) return false;
    if (!d2s::write_file_atomic(file_, std::as_bytes(std::span(text))).empty()) return false;
    original_ = std::move(text);
    missing_ = false;
    return true;
}

void Bonds::start(const std::filesystem::path& file, const std::string& leader, bool hardcore) {
    if (active_) finish({}, {});
    if (file != file_) {
        file_ = file;
        records_.clear();
        original_.clear();
        blocked_ = !load();
    }
    leader_ = leader;
    hardcore_ = hardcore;
    heroes_ = {};
    pairs_ = {};
    slain_.clear();
    active_ = valid(leader);
}

void Bonds::tick() {
    for (auto& hero : heroes_) {
        hero.present = false;
        hero.raising = -1;
        hero.area = 0;
    }
}

void Bonds::bind(int id, const std::string& name) {
    if (!active_ || id < 0 || !valid(name)) return;
    for (auto& hero : heroes_) {
        if (hero.name.empty() || hero.name == name) {
            // Two people sharing a name cannot be distinguished in the Hall.
            if (hero.id < 0 && !hero.name.empty()) return;
            if (hero.present && hero.id != id) {
                hero.id = -1;
                return;
            }
            hero.id = id;
            hero.name = name;
            hero.present = true;
            return;
        }
    }
}

Bonds::Hero* Bonds::member(int id) {
    if (active_ && id >= 0)
        for (auto& hero : heroes_) if (hero.present && hero.id == id) return &hero;
    return nullptr;
}

Bonds::Shared& Bonds::pair(const Hero& first, const Hero& second) {
    const auto left = std::size_t(&first - heroes_.data()), right = std::size_t(&second - heroes_.data());
    return pairs_[std::min(left, right)][std::max(left, right)];
}

void Bonds::channel(int helper, int fallen) {
    if (auto* hero = member(helper); hero && helper != fallen && member(fallen)) hero->raising = fallen;
}

int Bonds::revived(int fallen) {
    int helper = -1, count = 0;
    if (const auto* saved = member(fallen))
        for (auto& hero : heroes_) if (hero.present && hero.raising == fallen) {
            helper = hero.id;
            ++count;
            add(pair(hero, *saved).counts.raises);
            hero.raising = -1;
        }
    return count == 1 ? helper : -1;
}

void Bonds::hit(int id, int loss, int boss) {
    if (auto* hero = member(id); hero && loss > 0) {
        hero->damage += loss;
        if (boss >= 0) hero->hits.insert(boss);
    }
}

void Bonds::kill(int id, int boss) {
    auto* killer = member(id);
    if (!killer || (boss >= 0 && !slain_.insert(boss).second)) return;
    ++killer->kills;
    if (boss < 0) return;
    killer->hits.insert(boss);
    for (const auto& first : heroes_) {
        if (!first.present || !first.hits.contains(boss)) continue;
        for (const auto& second : heroes_)
            if (first.id < second.id && second.present && second.hits.contains(boss))
                add(pair(first, second).counts.bosses);
    }
}

void Bonds::life(int id, int area, std::int64_t value, std::int64_t maximum) {
    if (auto* hero = member(id); hero && area > 0 && value > 0 && maximum > 0) {
        hero->area = area;
        hero->life = value <= maximum / 4 ? 1 : value >= maximum - maximum / 2 ? 3 : 2;
    }
}

void Bonds::end_tick() {
    if (!active_) return;
    for (std::size_t i = 0; i < heroes_.size(); ++i) {
        const auto& first = heroes_[i];
        if (first.name.empty()) break;
        for (std::size_t j = i + 1; j < heroes_.size(); ++j) {
            const auto& second = heroes_[j];
            if (second.name.empty()) break;
            auto& shared = pairs_[i][j];
            const int area = first.area == second.area ? first.area : 0;
            if (!area || area != shared.area) {
                shared.remaining = 0;
                shared.ready = false;
                shared.area = area;
            }
            if (!area) continue;
            add(shared.counts.ticks);
            if (shared.remaining) {
                if (first.life == 3 && second.life == 3) {
                    add(shared.counts.escapes);
                    shared.remaining = 0;
                } else --shared.remaining;
            }
            if (!shared.remaining && first.life > 1 && second.life > 1) shared.ready = true;
            if (shared.ready && first.life == 1 && second.life == 1) {
                shared.remaining = 250;
                shared.ready = false;
            }
        }
    }
}

void Bonds::finish(std::string_view previous, std::string_view winner) {
    if (!active_) return;
    active_ = false;
    bool changed = false;
    for (std::size_t i = 0; i < heroes_.size(); ++i) {
        const auto& first = heroes_[i];
        if (first.name.empty()) break;
        for (std::size_t j = i + 1; j < heroes_.size(); ++j) {
            const auto& second = heroes_[j];
            if (second.name.empty()) break;
            if (first.id < 0 || second.id < 0) continue;
            auto& gain = pairs_[i][j].counts;
            gain.damage = int(close_score(first.damage, second.damage, 1000 * 256));
            gain.kills = int(close_score(first.kills, second.kills, 10));
            gain.leads = int((previous == first.name && winner == second.name) || (previous == second.name && winner == first.name));
            const bool friendly = gain.raises || gain.escapes || gain.bosses;
            const bool rivals = gain.damage || gain.kills || gain.leads;
            const auto [left, right] = std::minmax(first.name, second.name);
            const Key key{ leader_, hardcore_, left, right };
            if (!friendly && !rivals && !records_.contains(key)) continue;
            if (records_.size() >= kRows && !records_.contains(key)) { blocked_ = true; continue; }
            auto& row = records_[key];
            add(row.friendship, int(friendly));
            add(row.rivalry, int(rivals));
            add(row.ticks, gain.ticks);
            add(row.raises, gain.raises);
            add(row.escapes, gain.escapes);
            add(row.bosses, gain.bosses);
            add(row.damage, gain.damage);
            add(row.kills, gain.kills);
            add(row.leads, gain.leads);
            changed = true;
        }
    }
    if (changed && !blocked_ && !save()) blocked_ = true;
}

const Bond* Bonds::lookup(std::string_view first, std::string_view second) const {
    const auto found = records_.find({ leader_, hardcore_, std::string(std::min(first, second)), std::string(std::max(first, second)) });
    return found == records_.end() ? nullptr : &found->second;
}

std::pair<std::string, const Bond*> Bonds::strongest(std::string_view name, bool competition) const {
    std::pair<std::string, const Bond*> result;
    int highest = 0;
    for (const auto& [key, row] : records_) {
        const auto& [leader, mode, first, second] = key;
        if (leader != leader_ || mode != hardcore_ || (first != name && second != name)) continue;
        const int score = competition ? row.rivalry : row.friendship;
        const auto& other = first == name ? second : first;
        if (score > highest || (score > 0 && score == highest && other < result.first)) {
            result = { other, &row };
            highest = score;
        }
    }
    return result;
}

}  // namespace d2d::client::living
