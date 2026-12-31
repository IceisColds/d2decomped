// SPDX-License-Identifier: GPL-3.0-or-later
// Fixed personal records for the local party. Dates are UTC epoch days.
#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace d2d::client::living {
class Bonds;

struct Witness {
    std::string name;
    int level = 0;
    bool alive = false;
};

struct Win {
    int day = 0, level = 0;
    std::array<std::string, 3> company;
};

struct Discovery {
    int day = 0, rank = 0;
    std::string item, area;
};

struct Ally {
    int saved = 0, last = 0;
    std::array<int, 4> dates{};
};

struct LifeStory {
    std::array<Win, 15> wins{};
    int lowest = 11, difficulty = 0, escaped = 0;
    std::string area;
    std::vector<Discovery> finds;
    int deaths = 0, darkest = 0;
    std::map<std::string, Ally> ties;
    [[nodiscard]] bool completed() const { return wins.back().day != 0; }
    [[nodiscard]] std::string_view trusted() const;
};

enum class MemoryKind { triumph, escape, rescue, discovery, loss, friendship, rivalry, count };
struct Recollection {
    MemoryKind kind = MemoryKind::count;
    std::string_view speaker, listener;
    std::size_t turn = 0;
};

class Memories {
public:
    static int today();
    void start(const std::filesystem::path& path, const std::string& leader, bool hardcore, int difficulty);
    void cancel() { active_ = false; }
    void begin();
    void bind(int id, const std::string& name);
    void win(int boss, std::span<const Witness> present, int day);
    void revive(int helper, int fallen, int day);
    void escape(int id, int percent, const std::string& area, int day);
    void find(const std::string& name, int rank, const std::string& item, const std::string& area, int day);
    void before(const Bonds& bonds);
    void finish(const Bonds& bonds, int deaths, int day);
    [[nodiscard]] const LifeStory& read(const std::string& name) const;
    [[nodiscard]] bool warning() const { return blocked_ || file_.empty(); }
    bool shared(std::string_view first, std::string_view second);
    [[nodiscard]] Recollection talk(std::span<const std::string_view> speakers, int day, bool idle);
private:
    using Key = std::tuple<std::string, bool, std::string>;
    using Table = std::map<Key, LifeStory>;
    Table records_;
    std::filesystem::path file_;
    std::string original_, leader_;
    bool hardcore_ = false, active_ = false, blocked_ = false;
    int difficulty_ = 0;
    std::map<std::string, int> present_;
    std::set<std::string> joined_;
    std::map<std::pair<std::string, std::string>, int> previous_;
    std::set<std::tuple<Key, MemoryKind>> heard_;
    std::size_t quiet_ = 0;
    [[nodiscard]] const std::string* who(int id) const;
    LifeStory* edit(const std::string& name);
    bool load();
    void save();
};
}  // namespace d2d::client::living
