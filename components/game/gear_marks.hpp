// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <charconv>
#include <cstdint>
#include <format>
#include <set>
#include <string>
#include <string_view>

namespace d2d::game {

// Keep the hexadecimal fingerprint first so earlier clients still see sale protection.
struct GearMarks {
    std::set<std::uint32_t> gear, locked;

    void read_mark(std::string_view line) {
        if (line.ends_with('\r')) line.remove_suffix(1);
        if (line.empty()) return;
        std::uint32_t print = 0;
        const auto parsed = std::from_chars(line.data(), line.data() + line.size(), print, 16);
        if (parsed.ec != std::errc{} || !print) return;
        gear.insert(print);
        if (line.substr(std::size_t(parsed.ptr - line.data())) == " camp") locked.insert(print);
    }

    [[nodiscard]] std::string marks() const {
        std::string text;
        for (const auto print : gear)
            text += std::format("{:08x}{}\n", print, locked.contains(print) ? " camp" : "");
        return text;
    }

    void lock(std::uint32_t print, bool enabled) {
        if (!print) return;
        gear.insert(print);  // Unlocking allows upgrades, never sale.
        if (enabled) locked.insert(print);
        else locked.erase(print);
    }
};

}  // namespace d2d::game
