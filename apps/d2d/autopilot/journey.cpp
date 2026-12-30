// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/journey.hpp"

#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <system_error>
#include <utility>

namespace d2d::client {

double Battle::pace() const { return millis ? double(loss) * 1000 / (256 * double(millis)) : 0; }

void Journey::open(const std::filesystem::path& file, const CareerHero& hero, int difficulty, int level) {
    end(Result::interrupted);
    if (hero_ != hero || file_ != file) {
        *this = {};
        hero_ = hero;
        file_ = file;
        if (!file_.empty()) load();
    }
    recovery_ = {};
    quiet_ticks_ = 0;
    battle_ = {};
    last_kill_ = -1;
    difficulty_ = difficulty;
    level_ = level;
}

void Journey::tick(const BattleSample& sample, int step_ms) {
    if (step_ms <= 0 || difficulty_ < 0 || difficulty_ > 2) return;
    summary_ms_ = std::max(0, summary_ms_ - step_ms);
    if (battle_.boss >= 0 && battle_.result == Result::active) {
        if (sample.dead && !sample.credited && sample.id != unit_) end(Result::death);
        else if (sample.boss < 0) end(Result::retreat);
        else if (sample.id != unit_ || sample.boss != battle_.boss) end(Result::interrupted);
    }
    if (sample.id < 0 || sample.id == last_kill_ || sample.boss < 0 || std::size_t(sample.boss) >= kActBosses.size()) return;
    if (sample.missing && !sample.credited) {
        end(sample.dead ? Result::death : Result::interrupted);
        return;
    }
    const int left = sample.credited ? 0 : std::max(0, sample.after);
    const int lost = std::max(0, sample.before - left);
    if (battle_.boss < 0 || battle_.result != Result::active) {
        if ((!lost && !sample.credited) || sample.maximum <= 0) return;
        battle_ = { sample.boss, difficulty_ };
        battle_.full = sample.before == sample.maximum;
        unit_ = sample.id;
        recent_.clear();
        rolling_ = 0;
    }
    battle_.millis += step_ms;
    battle_.life = left;
    battle_.maximum = sample.maximum;
    battle_.loss += lost;
    battle_.incoming += sample.incoming;
    battle_.potions += sample.potions;
    if (lost) {
        recent_.push_back({ battle_.millis, lost });
        rolling_ += lost;
    }
    while (!recent_.empty() && recent_.front().millis <= battle_.millis - 3000) {
        rolling_ -= recent_.front().loss;
        recent_.pop_front();
    }
    if (sample.credited) end(Result::victory);
    else if (sample.dead) end(Result::death);
    else if (!left) end(Result::interrupted);
}

const Battle* Journey::display() const {
    return battle_.boss >= 0 && (battle_.result == Result::active || summary_ms_ > 0) ? &battle_ : nullptr;
}

double Journey::recent_pace() const {
    const auto span = std::min<std::int64_t>(battle_.millis, 3000);
    return span ? double(rolling_) * 1000 / (256 * double(span)) : 0;
}

void Journey::end(Result result) {
    if (battle_.boss < 0 || battle_.result != Result::active || result == Result::active) return;
    battle_.result = result;
    summary_ms_ = 8000;
    const auto index = std::size_t(battle_.boss);
    if (result == Result::victory) {
        last_kill_ = unit_;
        const auto best = records_[std::size_t(difficulty_)][index].fastest;
        battle_.record = battle_.full && (!best || battle_.millis < best);
    }
    const auto name = kActBosses[index].name;
    const auto outcome = result == Result::victory ? "Victory" : result == Result::death ? "Died" :
                         result == Result::retreat ? "Retreated" : "Interrupted";
    append({ 0, difficulty_, level_, std::string(name), std::format("{}  {:.2f}s{}", outcome,
             double(battle_.millis) / 1000, battle_.record ? "  PB" : ""), battle_ });
}

void Journey::accept(JourneyEntry entry) {
    const auto& run = entry.battle;
    if (run.boss >= 0) {
        auto& row = records_[std::size_t(entry.difficulty)][std::size_t(run.boss)];
        if (run.result == Result::victory) {
            ++row.wins;
            if (run.full) {
                if (!row.fastest || run.millis < row.fastest) row.fastest = run.millis;
                if (row.least_potions < 0 || run.potions < row.least_potions) row.least_potions = run.potions;
                if (row.least_incoming < 0 || run.incoming < row.least_incoming) row.least_incoming = run.incoming;
                row.best_pace = std::max(row.best_pace, run.pace());
            }
        } else if (run.result == Result::death) ++row.deaths;
        else if (run.result == Result::retreat) ++row.retreats;
        else ++row.interrupted;
    }
    if (entry.place > 0 && entry.place < 256) visited_[std::size_t(entry.difficulty)][std::size_t(entry.place)] = true;
    pages_[std::size_t(entry.chapter)].push_back(entries_.size());
    // Also index existing J1/J2 history without writing duplicate entries.
    if (entry.chapter != Chapter::moments && (run.result == Result::victory || entry.chapter == Chapter::finds))
        pages_[std::size_t(Chapter::moments)].push_back(entries_.size());
    if (run.result == Result::death || run.result == Result::retreat)
        pages_[std::size_t(Chapter::setbacks)].push_back(entries_.size());
    entries_.push_back(std::move(entry));
}

// One sample at the end of each 25 Hz tick. An invalid place cancels the attempt.
void Journey::survival(int place, std::string_view area, std::int64_t life, std::int64_t maximum) {
    if (quiet_ticks_ > 0) --quiet_ticks_;
    if (place <= 0 || life <= 0 || maximum <= 0) {
        recovery_ = {};
        return;
    }
    if (place != recovery_.place) recovery_ = { place };
    const auto fraction = double(life) / double(maximum);
    if (recovery_.remaining && --recovery_.remaining == 0) recovery_.lowest = 100;
    if (!quiet_ticks_ && !recovery_.remaining && recovery_.above && fraction <= 0.25)
        recovery_.remaining = 251;  // Include the 250th tick after crossing.
    recovery_.above = fraction > 0.25;
    if (!recovery_.remaining) return;
    if (fraction < 0.5) {
        recovery_.lowest = std::min(recovery_.lowest, int(fraction * 100));
        return;
    }
    const auto low = recovery_.lowest ? std::to_string(recovery_.lowest) : std::string("<1");
    note(Chapter::moments, area, std::format("Close call  {}% to {}% life", low, int(std::min(fraction, 1.0) * 100)));
    recovery_ = { place, 0, 100, true };
    quiet_ticks_ = 25 * 60;
}

void Journey::visit(int place, std::string_view area, int level) {
    if (difficulty_ < 0 || difficulty_ > 2 || level < 1 || level > 99) return;
    const bool gained = level > level_;
    level_ = level;
    if (place > 0 && place < 256 && !visited_[std::size_t(difficulty_)][std::size_t(place)])
        append({ 0, difficulty_, level_, std::string(area), "First visit", {}, Chapter::progress, place });
    if (gained) note(Chapter::progress, area, std::format("Reached level {}", level_));
}

void Journey::note(Chapter chapter, std::string_view area, std::string title) {
    if (difficulty_ < 0 || difficulty_ > 2 || chapter == Chapter::all || chapter >= Chapter::count || title.empty()) return;
    append({ 0, difficulty_, level_, std::string(area), std::move(title), {}, chapter });
}

std::size_t Journey::count(Chapter chapter) const {
    return chapter == Chapter::all ? entries_.size() : pages_.at(std::size_t(chapter)).size();
}

const JourneyEntry& Journey::entry(Chapter chapter, std::size_t newest) const {
    const auto offset = count(chapter) - 1 - newest;
    return entries_.at(chapter == Chapter::all ? offset : pages_.at(std::size_t(chapter)).at(offset));
}

void Journey::append(JourneyEntry entry) {
    for (auto* text : { &entry.area, &entry.title })
        for (auto& letter : *text)
            if (letter == '\n' || letter == '\r') letter = ' ';
    entry.stamp = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    if (!file_.empty()) {
        const auto& run = entry.battle;
        std::ofstream output(file_, std::ios::app);
        // A leading newline isolates a partial row left by an interrupted write.
        output << "\nJ2 " << std::quoted(hero_.name) << ' ' << hero_.role << ' ' << hero_.expansion << ' ' << hero_.hardcore
               << ' ' << entry.stamp << ' ' << entry.difficulty << ' ' << entry.level << ' ' << std::quoted(entry.area)
               << ' ' << std::quoted(entry.title) << ' ' << run.boss << ' ' << int(run.result) << ' ' << run.full
               << ' ' << run.millis << ' ' << run.loss << ' ' << run.incoming << ' ' << run.potions
               << ' ' << int(entry.chapter) << ' ' << entry.place << '\n';
        output.close();
        if (!output) warning_ = true;
    }
    accept(std::move(entry));
}

void Journey::load() {
    std::error_code error;
    if (!std::filesystem::exists(file_, error)) { warning_ = bool(error); return; }
    std::ifstream input(file_);
    if (!input) { warning_ = true; return; }
    for (std::string line; std::getline(input, line); ) {
        if (line.empty()) continue;
        std::istringstream fields(line);
        std::string version;
        CareerHero owner;
        JourneyEntry entry;
        auto& run = entry.battle;
        int result = 0, chapter = int(Chapter::bosses);
        if (!(fields >> version >> std::quoted(owner.name) >> owner.role >> owner.expansion >> owner.hardcore
              >> entry.stamp >> entry.difficulty >> entry.level >> std::quoted(entry.area) >> std::quoted(entry.title)
              >> run.boss >> result >> run.full >> run.millis >> run.loss >> run.incoming >> run.potions)
            || (version == "J2" && !(fields >> chapter >> entry.place))
            || !(fields >> std::ws).eof() || (version != "J1" && version != "J2")
            || chapter <= 0 || chapter >= int(Chapter::count) || entry.place < 0 || entry.place >= 256
            || (run.boss < 0 && result != 0) || entry.stamp < 0 || entry.stamp > 253402300799LL
            || entry.difficulty < 0 || entry.difficulty > 2 || entry.level < 1 || entry.level > 99
            || run.boss < -1 || run.boss >= int(kActBosses.size()) || result < 0 || result > int(Result::interrupted)
            || (run.boss >= 0 && (!result || run.millis <= 0)) || run.loss < 0 || run.incoming < 0 || run.potions < 0) {
            warning_ = true;
            continue;
        }
        if (owner != hero_) continue;
        entry.chapter = Chapter(chapter);
        run.difficulty = entry.difficulty;
        run.result = Result(result);
        accept(std::move(entry));
    }
    if (input.bad()) warning_ = true;
}

}  // namespace d2d::client
