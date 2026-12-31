// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/camp_journal.hpp"

#include "autopilot/journey.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace d2d::client::camp {
namespace {
std::string dated(int day) {
    return std::format("{:%F}", std::chrono::year_month_day(std::chrono::sys_days(std::chrono::days(day))));
}
}  // namespace

void Journal::select(const living::LifeStory& story, const autopilot_ui::PartyCareer& hall) {
    constexpr std::array levels{ "Normal", "Nightmare", "Hell" };
    constexpr std::array stages{ "Companions", "Friends", "Sworn", "Rivals" };
    page = 0;
    lines.clear();
    const auto section = [&](std::string title, std::string body) {
        if (lines.size() % kRows == kRows - 1) lines.push_back({ {}, false });
        lines.push_back({ std::move(title), true });
        lines.push_back({ std::move(body), false });
    };
    std::vector<Line> prior;
    bool greatest = true;
    for (std::size_t i = story.wins.size(); i > 0; --i) {
        const auto& win = story.wins[i - 1];
        if (!win.day) continue;
        const auto index = i - 1;
        const auto title = std::format("Defeated {} {}", levels[index / 5], kActBosses[index % 5].name);
        if (greatest) {
            section("Greatest triumph", title);
            if (story.completed()) lines.push_back({ "Hell completed", true });
        } else prior.push_back({ title, true });
        auto& target = greatest ? lines : prior;
        greatest = false;
        target.push_back({ std::format("{}   Level {}", dated(win.day), win.level), false });
        for (const auto& other : win.company)
            if (!other.empty()) target.push_back({ "Alongside " + other, false });
    }
    if (story.escaped) {
        section("Closest call", std::format("Back from {}% life   /   {}", story.lowest ? std::to_string(story.lowest) : "<1",
                                            dated(story.escaped)));
        lines.push_back({ std::format("{}   /   {}", levels[std::size_t(story.difficulty)], story.area), false });
    }
    const auto helper = story.trusted();
    if (!helper.empty()) {
        const auto& ally = story.ties.at(std::string(helper));
        section("Trusted ally", std::format("{} rescues by {}", ally.saved, helper));
    }
    for (const auto& find : story.finds) {
        if (&find == &story.finds.front()) section("Memorable discovery", find.item);
        else {
            if (lines.size() % kRows == kRows - 1) lines.push_back({ {}, false });      // its date on the same page
            lines.push_back({ find.item, false });
        }
        lines.push_back({ dated(find.day) + "   /   " + find.area, false });
    }
    if (story.darkest) section("Darkest day", std::format("{} party deaths   /   {}", story.deaths, dated(story.darkest)));
    bool first = true;
    for (const auto& [name, tie] : story.ties) {
        for (std::size_t i = 0; i < stages.size(); ++i) {
            if (!tie.dates[i]) continue;
            auto entry = std::format("{}  {}  /  {}", dated(tie.dates[i]), stages[i], name);
            if (first) section("Bonds", std::move(entry));
            else lines.push_back({ std::move(entry), false });
            first = false;
        }
    }
    if (lines.empty()) lines.push_back({ "Their story starts here.", false });
    if (hall.best_damage || hall.best_kills || hall.burst) {
        section("Best performance", std::format("Damage {}   /   Kills {}", hall.best_damage / 256, hall.best_kills));
        lines.push_back({ std::format("Best 5 seconds   {}", hall.burst / 256), false });
    }
    // Keep the other first victories after the personal highlights.
    for (std::size_t i = 0; i < prior.size(); ++i) {
        if (prior[i].gold) {
            std::size_t length = 1;
            while (i + length < prior.size() && !prior[i + length].gold) ++length;
            if (lines.size() % kRows + length > kRows) lines.resize(lines.size() + kRows - lines.size() % kRows);
        }
        lines.push_back(std::move(prior[i]));
    }
}
}  // namespace d2d::client::camp
