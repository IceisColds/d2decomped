// SPDX-License-Identifier: GPL-3.0-or-later
// Offline party memories. Unit ids last one game, names last across games.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

namespace d2d::client::living {

struct Bond {
    int friendship = 0, rivalry = 0, ticks = 0;
    int raises = 0, escapes = 0, bosses = 0, damage = 0, kills = 0, leads = 0;

    [[nodiscard]] constexpr std::string_view stage() const {
        if (friendship >= 100 && ticks >= 135000) return "Sworn";
        if (friendship >= 25) return "Friends";
        return friendship >= 5 ? "Companions" : "Strangers";
    }
    [[nodiscard]] constexpr bool rivals() const { return rivalry >= 10; }
    [[nodiscard]] std::string reason(bool competition) const;
};

class Bonds {
public:
    void start(const std::filesystem::path& file, const std::string& leader, bool hardcore);
    void tick();
    void bind(int id, const std::string& name);
    void channel(int helper, int fallen);
    int revived(int fallen);  // Sole confirmed helper, or -1 when unclear.
    void hit(int id, int loss, int boss);
    void kill(int id, int boss);
    void life(int id, int area, std::int64_t value, std::int64_t maximum);
    void end_tick();
    void finish(std::string_view previous, std::string_view winner);
    void cancel() { active_ = false; }
    [[nodiscard]] bool active() const { return active_; }
    [[nodiscard]] bool warning() const { return blocked_ || file_.empty(); }
    [[nodiscard]] const Bond* lookup(std::string_view first, std::string_view second) const;
    [[nodiscard]] std::pair<std::string, const Bond*> strongest(std::string_view name, bool competition) const;

private:
    struct Hero {
        std::string name;
        int id = -1, raising = -1, area = 0, life = 0;
        std::int64_t damage = 0, kills = 0;
        bool present = false;
        std::set<int> hits;
    };
    struct Shared {
        Bond counts;
        int remaining = 0, area = 0;
        bool ready = false;
    };
    using Key = std::tuple<std::string, bool, std::string, std::string>;
    using Table = std::map<Key, Bond>;
    Table records_;
    std::filesystem::path file_;
    std::string leader_, original_;
    bool hardcore_ = false, active_ = false, blocked_ = false, missing_ = false;
    std::array<Hero, 8> heroes_{};
    std::array<std::array<Shared, 8>, 8> pairs_{};
    std::set<int> slain_;

    [[nodiscard]] Hero* member(int id);
    Shared& pair(const Hero& first, const Hero& second);
    bool load();
    bool save();
};

}  // namespace d2d::client::living
