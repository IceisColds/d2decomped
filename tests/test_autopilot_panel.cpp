// SPDX-License-Identifier: GPL-3.0-or-later
// test-links: autopilot
// test-sources: apps/d2d/autopilot/journey.cpp apps/d2d/autopilot/panel.cpp apps/d2d/autopilot/party_meter.cpp apps/d2d/autopilot/recap.cpp
// test-includes: apps/d2d
// The autopilot panel (apps/d2d/autopilot/panel.cpp): the button and the status box open the
// tabbed panel, tabs switch and keep their gaps, every press on the panel is
// taken (so it never walks the hero), and the buttons drive the brain's
// on/off, pause, mode, farm target and build. Layout is read back through a
// recording Canvas, so the test clicks where the panel really drew. No game files.
#include "autopilot/panel.hpp"

#include <autopilot.hpp>

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <exception>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace d2d::client::autopilot_ui;
using d2d::autopilot::Brain;
using d2d::autopilot::Build;
using d2d::autopilot::Mode;

namespace {

struct Drawn {
    Rect rect;
    std::string text;
};

// Records fills and text with a fixed-width stand-in font.
class Recorder final : public Canvas {
public:
    std::vector<Drawn> fills, texts;
    void fill(const Rect& rect, Colour, int) override { fills.push_back({ rect, "" }); }
    void frame(const Rect& rect, Colour) override { fills.push_back({ rect, "frame" }); }
    int text(int x, int middle, std::string_view value, Face face, Colour, Align align) override {
        const int width = measure(value, face);
        if (align == Align::centre) x -= width / 2;
        if (align == Align::right) x -= width;
        texts.push_back({ { x, middle - 6, width, 12 }, std::string(value) });
        return width;
    }
    [[nodiscard]] int measure(std::string_view value, Face face) const override {
        return int(value.size()) * (face == Face::small ? 5 : 7);
    }
    [[nodiscard]] bool has(std::string_view value) const {
        return std::ranges::any_of(texts, [&](const Drawn& drawn) { return drawn.text == value; });
    }
    // Centre of the drawn text `value`, the `nth` one.
    [[nodiscard]] std::pair<int, int> centre_of(std::string_view value, int nth = 0) const {
        for (const Drawn& drawn : texts) {
            if (drawn.text != value) continue;
            if (nth-- == 0) return { drawn.rect.mid_x(), drawn.rect.mid_y() };
        }
        std::fprintf(stderr, "no text '%s'\n", std::string(value).c_str());
        assert(false);
        return { -1, -1 };
    }
};

void draw(Recorder& recorder, const Panel& panel, const Model& model) {
    recorder.fills.clear();
    recorder.texts.clear();
    panel.draw(recorder, model);
}

Model running_model() {
    Model model;
    model.status.enabled = true;
    model.status.objective = "Clear the Den of Evil";
    model.area = "Blood Moor";
    model.character_class = 3;
    return model;
}

struct Click {
    bool taken = false;
    Action action = Action::none;
};

Click click(Panel& panel, int x, int y, const Model& model, Brain& brain) {
    Click result;
    result.action = panel.press(x, y, model, brain, result.taken);
    if (result.action == Action::toggle_enabled) brain.toggle();
    if (result.action == Action::toggle_pause) brain.toggle_pause();
    return result;
}

Click click_text(Panel& panel, const Model& model, Brain& brain, std::string_view value, int nth = 0) {
    Recorder drawn;
    draw(drawn, panel, model);
    const auto [x, y] = drawn.centre_of(value, nth);
    return click(panel, x, y, model, brain);
}

}  // namespace

int main() try {
    // While the bot is off, a small button beside Party: a wide bar there took the clicks on what stood under it.
    {
        Panel panel;
        Brain brain;
        Model model;
        model.area = "Rogue Encampment";
        Recorder drawn;
        draw(drawn, panel, model);
        assert(drawn.has("Autopilot"));
        assert(!drawn.has("Pause"));
        assert(!panel.expanded());
        assert(panel.covers(90, 57, model));
        assert(!panel.covers(135, 104, model));
        assert(compact_rect(model).high <= 23 && compact_rect(model).wide <= 120);
        Model with_party = model;
        with_party.party_available = true;
        assert(compact_rect(with_party).x >= 235);          // the Party button ends there
        with_party.party_portraits = true;                   // under the followers' portraits, which reach y 82
        assert(compact_rect(with_party).y >= 84 && !panel.covers(250, 57, with_party) && panel.covers(250, 101, with_party));
        with_party.status.enabled = true;
        assert(compact_rect(with_party).y == 74 + 44);
        assert(!panel.covers(400, 300, model));
        // A press off the bar is not the panel's.
        Click outside = click(panel, 400, 300, model, brain);
        assert(!outside.taken && !panel.expanded());
        // The button opens the panel; the press is taken.
        Click open = click(panel, 100, 57, model, brain);
        assert(open.taken && panel.expanded());
        Recorder seen;
        draw(seen, panel, model);
        assert(seen.has("AUTOPILOT"));
    }

    // Not in a joined or hosted game while the bot is off.
    {
        Panel panel;
        Model model;
        model.local_game = false;
        Recorder seen;
        draw(seen, panel, model);
        assert(seen.texts.empty());
        assert(!panel.covers(100, 57, model));
    }

    // While it plays, the status box: the goal, the area and the deaths, short of the right-hand panels.
    {
        const Panel panel;
        Model model = running_model();
        model.status.deaths = 3;
        model.status.objective = "A goal a good deal longer than the box has the room to show";
        Recorder seen;
        draw(seen, panel, model);
        assert(seen.has("Running") && seen.has("Blood Moor") && seen.has("Leveling   Deaths 3"));
        const Rect status = compact_rect(model);
        assert(status.right() <= 400);
        for (const Drawn& drawn : seen.texts) assert(drawn.rect.x >= status.x && drawn.rect.right() <= status.right());
    }

    // No text runs out of the panel, on any tab.
    {
        Panel panel;
        Model model = running_model();
        model.party_available = true;
        model.party = { { "Lyra", "Sorceress", "42", "Frozen Orb", true, true } };
        const Rect rect = panel_rect();
        for (const Tab tab : { Tab::overview, Tab::farming, Tab::builds, Tab::party, Tab::loot, Tab::statistics, Tab::inspector, Tab::gear, Tab::grail }) {
            panel.show(tab);
            Recorder seen;
            draw(seen, panel, model);
            for (const Drawn& drawn : seen.texts) assert(drawn.rect.x >= rect.x + 24 && drawn.rect.right() <= rect.right() - 24);
        }
    }

    // Loot: the newest first, eight to a page; a tile lists its own kind alone.
    {
        std::vector<LootRow> finds;
        for (int index = 0; index < 11; ++index)
            finds.push_back({ .kind = index == 0 ? LootKind::unique : LootKind::rune, .name = "Find " + std::to_string(index), .colour = {},
                              .finder = "Kira", .area = "Arcane Sanctuary", .now = "Stash, Lyra" });
        Model model = running_model();
        model.loot = finds;
        model.loot_counts = { 1, 0, 0, 10, 0, 0 };
        model.loot_gold = 1234;
        Panel panel;
        Brain brain;
        panel.show(Tab::loot);
        Recorder seen;
        draw(seen, panel, model);
        assert(seen.has("Find 10") && seen.has("Find 3") && !seen.has("Find 2"));
        assert(seen.has("1 - 8 of 11     Gold picked up: 1234"));
        assert(click_text(panel, model, brain, "Older").taken);
        draw(seen, panel, model);
        assert(seen.has("Find 2") && seen.has("Find 0") && !seen.has("Find 3"));
        click_text(panel, model, brain, "Older");              // the last page stays
        draw(seen, panel, model);
        assert(seen.has("Find 0"));
        click_text(panel, model, brain, "UNIQUES");
        draw(seen, panel, model);
        assert(seen.has("Find 0") && !seen.has("Find 1") && seen.has("1 - 1 of 1     Gold picked up: 1234"));
        click_text(panel, model, brain, "SETS");
        draw(seen, panel, model);
        assert(seen.has("None of these yet"));
        click_text(panel, model, brain, "SETS");
        draw(seen, panel, model);
        assert(seen.has("Find 10"));
        click_text(panel, model, brain, "Filters");
        click_text(panel, model, brain, "Endgame");
        click_text(panel, model, brain, "-", 1);
        draw(seen, panel, model);
        assert(seen.has("Boots") && seen.has("4.5 / 6") && seen.has("5 / 6"));
        click_text(panel, model, brain, "Cancel");
        draw(seen, panel, model);
        assert(seen.has("Find 10"));
    }

    // Per-hour rates use active time and page by target even for a single finder.
    {
        Panel panel;
        Brain brain;
        auto model = running_model();
        d2d::autopilot::FarmStats stats;
        model.statistics = &stats;
        model.status.mode = Mode::farming;
        model.status.paused = false;
        panel.show(Tab::statistics);
        Recorder seen;
        model.status.farm_target = "countess";
        stats.begin(model.status, 1, 50);
        stats.finish(model.status, 50, 1000);
        model.status.farm_target = "chaosbaal";
        stats.begin(model.status, 2, 50);
        stats.pickup("Lyra", 7, "cap");
        stats.pickup("Lyra", 5, "cap");
        stats.pickup("Lyra", 2, "r26");
        stats.pickup("Lyra", 2, "r25");
        ++model.status.runs;
        ++model.status.deaths;
        model.status.chickens += 2;
        stats.finish(model.status, 100, 1800000);
        click_text(panel, model, brain, "Rates");
        draw(seen, panel, model);
        assert(seen.has("Hell / Chaos and Baal") && seen.has("2.00 / 4.00"));
        assert(std::ranges::count(seen.texts, "2.00", &Drawn::text) == 4);
        for (const auto key : d2d::autopilot::farm_targets()) {
            model.status.farm_target = key;
            stats.begin(model.status, 2, 100);
            stats.finish(model.status, 100, 1000);
        }
        click_text(panel, model, brain, "Next");
        draw(seen, panel, model);
        assert(seen.has("Hell / Ancient Tunnels") && !seen.has("Nightmare / Countess"));
    }

    // Crafting scans on demand. Reading and paging the snapshot do not touch the world.
    {
        Panel panel;
        Brain brain;
        panel.show(Tab::loot);
        Model model = running_model();
        int scans = 0;
        model.scan_crafts = [&scans](bool words) {
            ++scans;
            CraftReport report;
            report.shared = true;
            report.words = words;
            if (words) {
                CraftOption word;
                word.name = "Example";
                word.parts = { { "El", "Materials", 1, 1 }, { "El", "", 0, 1 } };
                word.missing = 1;
                word.bases = { { "Cap", "Lyra +5.0", 5 }, { "Crown", "", 0 } };
                report.options.push_back(std::move(word));
                return report;
            }
            report.ready = 1;
            report.options.push_back({ "Ring", { { "Jewel", "Shared tab 2", 1, 1 } }, 0, true });
            report.options.push_back({ "Rune", { { "El", "Materials", 1, 3 } }, 2, false });
            return report;
        };
        Recorder seen;
        click_text(panel, model, brain, "Crafting");
        draw(seen, panel, model);
        assert(seen.has("Supplied") && seen.has("Shared tab 2") && seen.has("Leader needs Cube"));
        click_text(panel, model, brain, "Next");
        draw(seen, panel, model);
        assert(scans == 1 && seen.has("Missing 2") && seen.has("Materials") && seen.has("1 / 3"));
        click_text(panel, model, brain, "Rescan");
        draw(seen, panel, model);
        assert(scans == 2 && seen.has("Supplied"));
        click_text(panel, model, brain, "Runewords");
        draw(seen, panel, model);
        assert(seen.has("1.  El") && seen.has("2.  El") && seen.has("Missing 1"));
        assert(seen.has("Estimated upgrades   /   Lyra +5.0") && !seen.has("Leader needs Cube"));
        click_text(panel, model, brain, "Next base");
        draw(seen, panel, model);
        assert(scans == 3 && seen.has("Base 2 / 2   Crown"));
        click_text(panel, model, brain, "Rescan");
        draw(seen, panel, model);
        assert(seen.has("Base 1 / 2   Cap"));
        click_text(panel, model, brain, "Cube recipes");
        click_text(panel, model, brain, "Back");
        draw(seen, panel, model);
        assert(seen.has("Filters"));
        model.local_game = false;
        click_text(panel, model, brain, "Crafting");
        assert(scans == 5);
    }

    // Career pages use the offline journal, even during manual play.
    {
        Panel panel;
        Brain brain;
        Model model;
        Recorder seen;
        panel.show(Tab::statistics);
        click_text(panel, model, brain, "Career");
        draw(seen, panel, model);
        assert(seen.has("Career tracking requires an offline journal."));
        d2d::client::CareerStats history;
        history.hero = { "Lyra", 1, true, false };
        model.career = &history;
        draw(seen, panel, model);
        assert(seen.has("Waiting for the first journal event."));
        history.highest_level = 40;
        history.total.gold = 6000015000ULL;
        history.total.kills = 2048;
        history.best.kills = 1102;
        history.current.kills = 45;
        draw(seen, panel, model);
        assert(seen.has("Lyra   /   Career") && seen.has("6,000,015,000") && seen.has("2,048"));
        click_text(panel, model, brain, "Records");
        draw(seen, panel, model);
        assert(seen.has("Lyra   /   Personal records") && seen.has("1,102") && seen.has("45"));
        history.warning = true;
        draw(seen, panel, model);
        assert(seen.has("Journal incomplete. Totals may be partial."));
        click_text(panel, model, brain, "Career");
        draw(seen, panel, model);
        assert(seen.has("TOTAL KILLS") && !seen.has("BEST KILL STREAK"));
    }

    // Session highlights use the departure area across a restart and the current Loot name.
    {
        Panel panel;
        Brain brain;
        auto model = running_model();
        d2d::autopilot::FarmStats stats;
        Recap recap;
        model.statistics = &stats;
        model.recap = &recap;
        model.status.mode = Mode::farming;
        model.status.farm_target = "countess";
        std::vector<LootRow> items{ { .name = "Ring", .finder = "Lyra" } };
        model.loot = items;
        panel.show(Tab::statistics);
        click_text(panel, model, brain, "Recap");
        Recorder seen;
        recap.begin(stats.session(), "Tower", 2, 70);
        stats.begin(model.status, 2, 10);
        stats.pickup("Lyra", 7, "rin");
        recap.find(0, "Tower");
        ++model.status.runs;
        stats.finish(model.status, 24, 2000);
        recap.finish(stats.session(), 71, "countess");
        draw(seen, panel, model);
        assert(seen.has("Lyra found Ring") && seen.has("Level 71") && seen.has("Cleared Countess"));
        model.small_screen = true;
        draw(seen, panel, model);
        for (const auto label : { "Recap", "Mark now", "Older", "Newer", "Hell / Tower" }) {
            const auto [x, y] = seen.centre_of(label);
            assert(x < 640 && y < 480);
        }
        items.front().name = "Stone of Jordan";
        assert(click_text(panel, model, brain, "Mark now").action == Action::toggle_mark);
        recap.toggle_mark(stats.session());
        assert(recap.visible() == 0);
        recap.begin(stats.session(), "Travincal", 2, 71);
        stats.begin(model.status, 2, 24);
        ++model.status.chickens;
        stats.new_game();
        stats.finish(model.status, 0, 1000);
        recap.finish(stats.session(), 71, "countess");
        draw(seen, panel, model);
        assert(seen.has("00:00:01") && seen.has("Hell / Travincal") && seen.has("Emergency exit"));
        assert(!seen.has("Level 71") && recap.visible() == 1);
        assert(click_text(panel, model, brain, "Clear mark").action == Action::toggle_mark);
        recap.toggle_mark(stats.session());
        draw(seen, panel, model);
        assert(seen.has("Lyra found Stone of Jordan") && seen.has("00:00:03"));
        for (int i = 0; i < 4; ++i) recap.find(0, "Tower");
        click_text(panel, model, brain, "Older");
        draw(seen, panel, model);
        assert(seen.has("Lyra found Stone of Jordan") && !seen.has("Emergency exit"));
        click_text(panel, model, brain, "Newer");
        draw(seen, panel, model);
        assert(seen.has("Emergency exit"));
        recap.toggle_mark(stats.session());
        for (std::size_t i = 0; i <= Recap::capacity; ++i) recap.find(i, "Tower");
        assert(recap.truncated() && recap.visible() == Recap::capacity && recap.events().back().row == 1);
        recap.toggle_mark(stats.session());
        recap.toggle_mark(stats.session());
        assert(!recap.truncated() && recap.visible() == 0 && recap.baseline().experience == 14);
    }

    // Highlights reuse the loot row after identification and stay available
    // with Live off. Exercise real button positions at both panel sizes.
    for (const bool small : { false, true }) {
        Panel panel;
        Brain brain;
        Recorder seen;
        auto model = running_model();
        model.small_screen = small;
        Recap recap;
        Expeditions runs;
        d2d::autopilot::FarmStats stats;
        model.statistics = &stats;
        model.recap = &recap;
        model.expeditions = &runs;
        std::vector<LootRow> drops{ { .name = "Unidentified", .finder = "Galen" } };
        model.loot = drops;
        panel.show(Tab::statistics);
        click_text(panel, model, brain, "Recap");
        click_text(panel, model, brain, "Highlights");
        draw(seen, panel, model);
        assert(seen.has("Complete a farming run to see its highlights."));
        runs.begin("countess", 2, 0, 0);
        runs.damage("Nox", 200 * 256, 120 * 256);
        runs.life("Ember", 2, 0, 90, 100);
        runs.life("Ember", 2, 40, 7, 100);
        runs.life("Ember", 2, 80, 60, 100);
        runs.find(0, 7, "rin");
        runs.finish(120, 1);
        drops.front().name = "Stone of Jordan";
        draw(seen, panel, model);
        assert(seen.has("Nox / 200 damage") && seen.has("Nox / 120"));
        assert(seen.has("Ember / 7% life") && seen.has("Galen / Stone of Jordan"));
        runs.begin("countess", 2, 120, 1);
        runs.damage("Vex", 90 * 256, 0);
        runs.finish(200, 2);
        draw(seen, panel, model);
        assert(seen.has("Vex / 90 damage") && !seen.has("Ember / 7% life"));
        click_text(panel, model, brain, "Older");
        draw(seen, panel, model);
        assert(seen.has("Nox / 120"));
        click_text(panel, model, brain, "Latest");
        draw(seen, panel, model);
        assert(seen.has("Vex / 90 damage"));
        click_text(panel, model, brain, "Back");
        click_text(panel, model, brain, "Live off");
        panel.collapse();
        stats.begin(model.status, 2, 0);
        stats.finish(model.status, 0, 200);
        draw(seen, panel, model);
        assert(seen.has("MVP: Vex / 90 damage"));
        stats.begin(model.status, 2, 0);
        stats.finish(model.status, 0, 8000);
        draw(seen, panel, model);
        assert(!seen.has("MVP: Vex / 90 damage"));
    }

    // The passive feed does not take world clicks. Its clock stops with active time.
    for (const bool small : { false, true }) {
        Panel panel;
        Brain brain;
        auto model = running_model();
        model.small_screen = small;
        d2d::autopilot::FarmStats stats;
        Recap recap;
        model.statistics = &stats;
        model.recap = &recap;
        recap.begin(stats.session(), "Tower", 2, 70);
        stats.begin(model.status, 2, 50);
        ++model.status.deaths;
        ++model.status.chickens;
        ++model.status.runs;
        stats.finish(model.status, 20, 1000);
        recap.finish(stats.session(), 71, "countess");
        Recorder seen;
        draw(seen, panel, model);
        assert(!seen.has("Emergency exit"));
        panel.show(Tab::statistics);
        click_text(panel, model, brain, "Recap");
        assert(click_text(panel, model, brain, "Live off").action == Action::none);
        panel.collapse();
        draw(seen, panel, model);
        assert(seen.has("Emergency exit") && seen.has("Death") && seen.has("Cleared Countess"));
        assert(!seen.has("Level 71") && seen.has("Runs 1   Exits 1   XP -30"));
        const auto [x, y] = seen.centre_of("Death");
        assert(!panel.covers(x, y, model) && !click(panel, x, y, model, brain).taken);
        for (const auto& fill : seen.fills)
            if (fill.rect.y > compact_rect(model).bottom()) assert(fill.rect.right() <= (small ? 300 : 398));
        model.status.paused = true;
        draw(seen, panel, model);
        assert(seen.has("Death"));
        model.status.paused = false;
        stats.begin(model.status, 2, 20);
        stats.finish(model.status, 20, 8000);
        draw(seen, panel, model);
        assert(!seen.has("Death") && !seen.has("Emergency exit"));
        panel.show(Tab::statistics);
        click_text(panel, model, brain, "Live on");
        panel.collapse();
        draw(seen, panel, model);
        assert(!seen.has("Runs 1   Exits 1   XP -30"));
    }

    // The caption reads the Inspector's warnings. One transition, one line.
    {
        using d2d::autopilot::Severity;
        d2d::autopilot::DecisionTrace trace;
        trace.state = "Fighting";
        trace.reasons = { { "Life", "85%" }, { "Nearby monsters", "9", Severity::caution },
                          { "Nearby elites", "2", Severity::caution }, { "Healing potions", "0" } };
        Commentary voice;
        voice.hall("Nox passed Lyra in damage", 0);
        assert(!voice.hall_ready(0) && voice.caption(0).empty());
        voice.observe(trace, 0);
        assert(voice.caption(0).empty());
        voice.toggle();
        voice.hall("Nox passed Lyra in damage", 0);
        assert(voice.caption(0) == "Nox passed Lyra in damage" && !voice.urgent());
        assert(voice.caption(6000).empty() && !voice.hall_ready(14999) && voice.hall_ready(15000));
        voice.new_game();
        voice.hall("Nox - best kills 3", 0);
        voice.observe(trace, 0);
        assert(voice.caption(0) == "Nearby: 9 total, 2 elite");
        voice.observe(trace, 5900);
        assert(voice.caption(6000).empty());
        trace.state = "Traveling";
        voice.observe(trace, 6100);
        trace.state = "Fighting";
        voice.observe(trace, 6200);
        assert(voice.caption(6200).empty());    // repeated pack within 30 seconds
        trace.next_action = "Fight the nearby boss";
        voice.observe(trace, 6400);
        assert(voice.caption(6400) == "Boss nearby - taking the fight");
        trace.reasons.front() = { "Life", "31%", Severity::caution };
        voice.observe(trace, 6600);
        assert(voice.urgent() && voice.caption(6600) == "Life hit 31% - no healing potions");
        voice.hall("Nox - best kills 4", 6650);
        assert(voice.caption(6650) == "Life hit 31% - no healing potions");
        voice.equipped("Cap", 6700);
        assert(voice.urgent());
        trace.reasons.front() = { "Life", "74%" };
        voice.observe(trace, 7000);
        assert(voice.caption(7000) == "Life recovered from 31% to 74%");
        trace.state = "Retreating";
        trace.reasons.front() = { "Life below threshold", "25%", Severity::critical };
        voice.observe(trace, 7200);
        assert(voice.caption(7200) == "Fell back at 25% life");
        voice.new_game();
        assert(voice.enabled() && voice.caption(7300).empty());
        trace.state = "Running";
        trace.next_action = "Find and kill Andariel";
        voice.observe(trace, 7400);
        assert(voice.caption(7400) == trace.next_action);
        voice.equipped("  Raven Frost\nRing", 7500);
        assert(voice.caption(7500) == "Equipped Raven Frost");
        voice.toggle();
        assert(voice.caption(7500).empty());
        voice.toggle();
        trace.state = "Fighting";
        voice.observe(trace, 8000);
        trace.state = "Recovering";
        voice.observe(trace, 8100);
        trace.state = "Fighting";
        trace.reasons.clear();
        voice.observe(trace, 8200);
        assert(voice.caption(8200).empty());   // no false recovery after death

        namespace cmd = d2d::game::cmd;
        assert(equip_candidate({ cmd::EquipFromBag{ 91 } }) == 91);
        assert(equip_candidate({ cmd::ToCursor{ 92 }, cmd::ToBody{ 4 } }) == 92);
        assert(equip_candidate({ cmd::ToBody{ 4 } }) == -1);
        assert(equip_candidate({ cmd::ToCursor{ 93 }, cmd::Run{ true }, cmd::ToBody{ 4 } }) == -1);
    }

    for (const bool small : { false, true }) {
        Panel panel;
        Brain brain;
        auto model = running_model();
        model.small_screen = small;
        Recap recap;
        d2d::autopilot::FarmStats stats;
        model.recap = &recap;
        model.statistics = &stats;
        panel.show(Tab::statistics);
        click_text(panel, model, brain, "Recap");
        const auto enable = click_text(panel, model, brain, "Director off");
        assert(enable.action == Action::toggle_director);
        model.directed = true;
        const auto disable = click_text(panel, model, brain, "Director on");
        assert(disable.action == Action::toggle_director);
        assert(click_text(panel, model, brain, "Commentary off").action == Action::toggle_commentary);
        recap.commentary.toggle();
        recap.commentary.equipped("Spirit", 0);
        panel.collapse();
        Recorder seen;
        draw(seen, panel, model);
        assert(seen.has("Equipped Spirit") && !seen.has("Runs 0   Exits 0   XP +0"));
        const auto [x, y] = seen.centre_of("Equipped Spirit");
        assert(!click(panel, x, y, model, brain).taken);
        recap.commentary.new_game();
        recap.commentary.hall("Nox passed Lyra in damage", 0);
        draw(seen, panel, model);
        assert(seen.has("Nox passed Lyra in damage") && recap.visible() == 0);
        recap.commentary.equipped("Spirit", 0);
        panel.show(Tab::statistics);
        click_text(panel, model, brain, "Live off");
        panel.collapse();
        draw(seen, panel, model);
        assert(seen.has("Equipped Spirit") && seen.has("Runs 0   Exits 0   XP +0"));
        assert(seen.centre_of("Equipped Spirit").second > y && recap.visible() == 0);
        panel.show(Tab::statistics);
        assert(click_text(panel, model, brain, "Commentary on").action == Action::toggle_commentary);
    }

    // Only Live takes over the compact display. Records are available with the HUD off.
    for (const bool small : { false, true }) {
        Panel panel;
        Brain brain;
        auto model = running_model();
        model.small_screen = small;
        model.status.difficulty = 2;
        d2d::client::Journey journal;
        journal.open({}, { "Lyra", 1, true, false }, 2, 77);
        model.journey = &journal;
        Recap recap;
        d2d::autopilot::FarmStats stats;
        model.recap = &recap;
        model.statistics = &stats;
        d2d::client::BattleSample fight{ 3, 25, 25600, 12800, 25600 };
        journal.tick(fight, 1000);
        Recorder seen;
        draw(seen, panel, model);
        assert(!seen.has("Diablo   50.0%   1.00s"));
        panel.show(Tab::statistics);
        click_text(panel, model, brain, "Recap");
        click_text(panel, model, brain, "Live off");
        panel.collapse();
        draw(seen, panel, model);
        assert(seen.has("Diablo   50.0%   1.00s") && seen.has("Boss loss 50   3s DPS 50"));
        fight.before = fight.after;
        fight.credited = true;
        journal.tick(fight, 1000);
        draw(seen, panel, model);
        assert(seen.has("Diablo   Victory  PB   2.00s"));
        panel.show(Tab::statistics);
        click_text(panel, model, brain, "Bosses");
        draw(seen, panel, model);
        assert(seen.has("Andariel") && seen.has("Baal") && seen.has("2.00s"));
        click_text(panel, model, brain, "Nightmare");
        draw(seen, panel, model);
        assert(!seen.has("2.00s"));
    }

    // Journey chapters have their own paging and never change the selected difficulty.
    for (const bool small : { false, true }) {
        using d2d::client::Chapter;
        Panel panel;
        Brain brain;
        auto model = running_model();
        model.small_screen = small;
        d2d::client::Journey journal;
        journal.open({}, { "Lyra", 1, true, false }, 2, 77);
        model.journey = &journal;
        journal.visit(37, "Catacombs", 77);
        for (int index = 0; index < 8; ++index)
            journal.note(Chapter::finds, "Tower", "Rune " + std::to_string(index));
        panel.show(Tab::statistics);
        click_text(panel, model, brain, "Journey");
        Recorder seen;
        draw(seen, panel, model);
        assert(seen.has("Rune 7") && !seen.has("First visit"));
        click_text(panel, model, brain, "Older");
        draw(seen, panel, model);
        assert(seen.has("First visit") && !seen.has("Rune 7"));
        click_text(panel, model, brain, "Latest");
        click_text(panel, model, brain, "Progress");
        draw(seen, panel, model);
        assert(seen.has("First visit") && !seen.has("Rune 7"));
        click_text(panel, model, brain, "Fights");
        draw(seen, panel, model);
        assert(seen.has("No events in this chapter yet."));
        click_text(panel, model, brain, "Finds");
        draw(seen, panel, model);
        assert(seen.has("Rune 7"));
        journal.note(Chapter::moments, "Lyra", "Led damage  1234");
        click_text(panel, model, brain, "Moments");
        draw(seen, panel, model);
        assert(seen.has("Led damage  1234") && seen.has("Rune 7") && !seen.has("First visit"));
        click_text(panel, model, brain, "Older");
        draw(seen, panel, model);
        assert(seen.has("Rune 0") && !seen.has("First visit"));
        click_text(panel, model, brain, "Latest");
        draw(seen, panel, model);
        for (const auto label : { "Journey", "Setbacks", "Moments", "Older", "Latest", "Rune 7" }) {
            const auto [x, y] = seen.centre_of(label);
            assert(x < (small ? 640 : 800) && y < (small ? 480 : 600));
        }
    }

    {
        Panel panel;
        Brain brain;
        auto model = running_model();
        model.party_available = true;
        model.party = { { "Lyra", "Sorceress", "80", "Orb", true, true }, { "Nox", "Necromancer", "79", "Bone", true } };
        panel.show(Tab::party);
        assert(click_text(panel, model, brain, "Meters").action == Action::none);
        Recorder seen;
        draw(seen, panel, model);
        assert(seen.has("--"));
        model.party[0].totals = { 76800, 512, 19, 3 };
        model.party[1].totals.direct = 25600;
        draw(seen, panel, model);
        assert(seen.has("75.0%") && seen.has("25.0%") && seen.has("300") && seen.has("19"));
        model.small_screen = true;
        for (int index = 2; index < 8; ++index)
            model.party.push_back({ "Hero" + std::to_string(index), "Barbarian", "75", "Automatic", true });
        model.party[1].joined = false;
        model.party[1].totals.pets = 51200;
        model.party[0].totals.raising = 1.25;
        model.unassigned = 768;
        draw(seen, panel, model);
        assert(seen.has("50.0%") && seen.has("Hero7"));
        click_text(panel, model, brain, "Sources");
        draw(seen, panel, model);
        assert(seen.has("PETS") && seen.has("200") && seen.has("Hero7"));
        click_text(panel, model, brain, "Support");
        draw(seen, panel, model);
        assert(seen.has("1.25") && seen.has("Hero7"));
        click_text(panel, model, brain, "Last Game");
        draw(seen, panel, model);
        assert(!seen.has("BEST 5s"));
        d2d::client::autopilot_ui::PartyMeter meter;
        meter.begin("Lyra", 2);
        meter.step();
        meter.hit("Lyra", d2d::game::HitSource::player, 256);
        meter.begin("Lyra", 2);
        for (int i = 0; i < 1525; ++i) meter.step();
        for (const auto& row : model.party) meter.totals(row.name).kills = 1;
        meter.hit("Lyra", d2d::game::HitSource::player, 51200);
        meter.finish();
        model.hall = &meter;
        model.previous = &meter.last();
        draw(seen, panel, model);
        assert(seen.has("BEST 5s") && seen.has("Hero7") && seen.has("200*") && seen.has("1:01"));
        click_text(panel, model, brain, "Hall");
        draw(seen, panel, model);
        assert(seen.has("Hero7") && seen.has("201") && seen.has("HALL OF FAME   /   Hell"));
        click_text(panel, model, brain, "Bests");
        draw(seen, panel, model);
        assert(seen.has("BESTS") && seen.has("200") && seen.has("Hero7"));
        click_text(panel, model, brain, "Awards");
        draw(seen, panel, model);
        assert(seen.has("RAISE") && seen.has("STREAK") && seen.has("Hero7"));
        click_text(panel, model, brain, "Career");
        draw(seen, panel, model);
        assert(seen.has("GAMES") && seen.has("201"));
        model.party[1].joined = true;
        click_text(panel, model, brain, "Totals");
        draw(seen, panel, model);
        assert(seen.has("50.0%") && seen.has("5s DPS"));
        click_text(panel, model, brain, "Lineup");
        draw(seen, panel, model);
        assert(seen.has("Sorceress") && !seen.has("DIRECT"));
    }

    // A completed run, the finder and the target are visible on their own pages.
    {
        Panel panel;
        Brain brain;
        auto model = running_model();
        d2d::autopilot::FarmStats stats;
        model.statistics = &stats;
        model.status.enabled = true;
        model.status.paused = false;
        model.status.mode = Mode::farming;
        model.status.farm_target = "countess";
        stats.begin(model.status, 1, 0);
        stats.pickup("Lyra", 6, "rin");
        stats.ring(stats.active_target(), "Lyra", 5.f);
        ++model.status.runs;
        stats.finish(model.status, 50, 2500);
        panel.show(Tab::statistics);
        Recorder seen;
        draw(seen, panel, model);
        assert(seen.has("00:00:02") && seen.has("2.50 s") && seen.has("1 / 1 / 1"));
        click_text(panel, model, brain, "Lifetime");
        draw(seen, panel, model);
        assert(seen.has("FASTEST RUN"));
        click_text(panel, model, brain, "Targets");
        draw(seen, panel, model);
        assert(seen.has("Nightmare / Countess"));
        click_text(panel, model, brain, "Heroes");
        draw(seen, panel, model);
        assert(seen.has("Lyra") && seen.has("1 / 1"));
    }

    // Tabs: nine, evenly sized, with the same generous gap between neighbours, inside the panel.
    {
        const Rect panel = panel_rect();
        for (int index = 0; index < 9; ++index) {
            const Rect tab = tab_rect(index);
            assert(tab.x >= panel.x && tab.right() <= panel.right());
            assert(tab.wide == tab_rect(0).wide && tab.high >= 36);
            if (index > 0) assert(tab.x - tab_rect(index - 1).right() >= 12);
        }
        assert(panel.bottom() < 552);   // above the bottom control bar
    }

    // Grail filters leave the category total alone. Ethereal shows its own first find.
    {
        Panel panel;
        Brain brain;
        panel.show(Tab::grail);
        Model model = running_model();
        std::vector<d2d::client::GrailEntry> entries{
            { "Bright Cap", "Helms", 3, 1, { 1000, 0, "Lyra", "Moor" }, { 86400000, 2, "Kira", "Tower" } },
            { "Dark Cap", "Helms" }, { "Ruby", "Sets" },
        };
        model.collection = entries;
        Recorder seen;
        draw(seen, panel, model);
        assert(seen.has("1 / 3 found  (33%)") && seen.has("Lyra") && seen.has("3 / 1"));
        static_cast<void>(click_text(panel, model, brain, "All categories >"));
        static_cast<void>(click_text(panel, model, brain, "Missing"));
        draw(seen, panel, model);
        assert(seen.has("1 / 2 found  (50%)") && seen.has("Dark Cap") && !seen.has("Bright Cap") && !seen.has("Ruby"));
        static_cast<void>(click_text(panel, model, brain, "Ethereal"));
        draw(seen, panel, model);
        assert(seen.has("Kira") && seen.has("1970-01-02") && seen.has("Hell / Tower") && !seen.has("Dark Cap"));
        static_cast<void>(click_text(panel, model, brain, "Reset"));
        static_cast<void>(click_text(panel, model, brain, "U"));
        draw(seen, panel, model);
        assert(seen.has("Ruby") && !seen.has("Bright Cap"));
        static_cast<void>(click_text(panel, model, brain, "Reset"));
        entries.back().copies = 1;
        entries.back().first = { 1000, 0, "", "Stash" };
        draw(seen, panel, model);
        assert(seen.has("Stash import") && !seen.has("Normal / Stash"));
        entries.resize(8, { "Last", "Sets" });
        model.collection = entries;
        static_cast<void>(click_text(panel, model, brain, "Next"));
        draw(seen, panel, model);
        assert(seen.has("Page 2 / 2") && !seen.has("Ruby") && seen.has("Last"));
    }

    // Tab switching by clicking the tab labels.
    {
        Panel panel;
        Brain brain;
        panel.expand();
        const Model model = running_model();
        for (const std::string_view label : { "Farming", "Builds", "Party", "Loot", "Statistics", "Inspector", "Gear", "Grail", "Overview" }) {
            Click switched = click_text(panel, model, brain, label);
            assert(switched.taken && panel.expanded());
        }
        assert(panel.tab() == Tab::overview);
        static_cast<void>(click_text(panel, model, brain, "Builds"));
        assert(panel.tab() == Tab::builds);
        // A press on empty panel space is still taken.
        const Rect rect = panel_rect();
        Click empty = click(panel, rect.x + 4, rect.bottom() - 4, model, brain);
        assert(empty.taken);
        assert(panel.covers(rect.x + 4, rect.bottom() - 4, model));
        // A click outside closes the panel and is taken, so it doesn't walk the hero.
        Click away = click(panel, 20, 580, model, brain);
        assert(away.taken && !panel.expanded());
    }

    // Overview: Start, Pause / Resume, Stop, and the mode buttons.
    {
        Panel panel;
        Brain brain;
        panel.show(Tab::overview);
        Model model;
        model.character_class = 3;
        Recorder seen;
        draw(seen, panel, model);
        assert(seen.has("Start Autopilot"));
        Click start = click_text(panel, model, brain, "Start Autopilot");
        assert(start.taken && brain.enabled());
        model = running_model();
        static_cast<void>(click_text(panel, model, brain, "Pause", 0));
        assert(brain.paused());
        model.status.paused = true;
        static_cast<void>(click_text(panel, model, brain, "Resume", 0));
        assert(!brain.paused());
        model.status.paused = false;
        static_cast<void>(click_text(panel, model, brain, "Farming", 1));   // 0 is the tab, 1 the mode button
        assert(brain.status().mode == Mode::farming);
        model.status.mode = Mode::farming;
        static_cast<void>(click_text(panel, model, brain, "Leveling"));
        assert(brain.status().mode == Mode::leveling);
        static_cast<void>(click_text(panel, model, brain, "Stop", 0));      // the header's Stop
        assert(!brain.enabled());
    }

    // The header's Start / Stop, and Close.
    {
        Panel panel;
        Brain brain;
        panel.expand();
        Model model;
        static_cast<void>(click_text(panel, model, brain, "Start"));
        assert(brain.enabled());
        model = running_model();
        static_cast<void>(click_text(panel, model, brain, "Stop", 0));
        assert(!brain.enabled());
        Click close = click_text(panel, model, brain, "Close");
        assert(close.taken && !panel.expanded());
    }

    // The original card and its ten boxes are fixed landmarks in the 800x600 UI.
    for (const int count : { 10, 11, 12, 14 }) {
        constexpr Rect card{ 74, 268, 652, 230 };
        for (int index = 0; index < count; ++index) {
            const Rect box = farm_rect(index, count);
            assert(box.wide > 0 && box.high >= 16);
            assert(box.x >= card.x && box.y >= card.y && box.right() <= card.right() && box.bottom() <= card.bottom());
            if (count == 10) {
                assert(box.x == (index < 5 ? 86 : 407) && box.y == 280 + 44 * (index % 5));
                assert(box.wide == 307 && box.high == 38);
            }
            for (int prior = 0; prior < index; ++prior) {
                const Rect other = farm_rect(prior, count);
                assert(box.right() <= other.x || other.right() <= box.x || box.bottom() <= other.y || other.bottom() <= box.y);
            }
        }
    }

    // Farming: a target switches to Farming; the mode cards switch back.
    {
        Panel panel;
        Brain brain;
        brain.set_enabled(true);
        panel.show(Tab::farming);
        Model model = running_model();
        Recorder drawn;
        draw(drawn, panel, model);
        for (const auto key : d2d::autopilot::farm_targets()) {
            const auto name = d2d::autopilot::farm_name(key);
            assert(drawn.has(name));
            static_cast<void>(click_text(panel, model, brain, name));
            assert(brain.status().farm_target == key);
        }
        static_cast<void>(click_text(panel, model, brain, "Pindleskin"));
        assert(brain.status().farm_target == "pindle");
        assert(brain.status().mode == Mode::farming);
        model.status.mode = Mode::farming;
        model.status.farm_target = "pindle";
        static_cast<void>(click_text(panel, model, brain, "Leveling"));
        assert(brain.status().mode == Mode::leveling);
        // Off, the targets don't change.
        Brain off;
        Model stopped = model;
        stopped.status.enabled = false;
        stopped.status.mode = Mode::leveling;
        static_cast<void>(click_text(panel, stopped, off, "Mephisto"));
        assert(off.status().farm_target != "mephisto");
    }

    // Builds: the three plans.
    {
        Panel panel;
        Brain brain;
        panel.show(Tab::builds);
        const Model model = running_model();
        Recorder drawn;
        draw(drawn, panel, model);
        assert(drawn.has("Blessed Hammer"));
        assert(drawn.has("Holy Fire / Zeal"));
        static_cast<void>(click_text(panel, model, brain, "Endgame plan"));
        assert(brain.status().build == Build::endgame);
        static_cast<void>(click_text(panel, model, brain, "Leveling plan"));
        assert(brain.status().build == Build::leveling);
        static_cast<void>(click_text(panel, model, brain, "Auto"));
        assert(brain.status().build == Build::automatic);
    }

    // Party: Open Roster asks the session to open the offline party roster, only when there is one.
    {
        Panel panel;
        Brain brain;
        panel.show(Tab::party);
        Model model = running_model();
        Click none = click_text(panel, model, brain, "Open Roster");
        assert(none.taken && none.action == Action::none);
        model.party_available = true;
        model.party = { { "Lyra", "Sorceress", "42", "Frozen Orb", true, true }, { "Galen", "Paladin", "40", "Auto", true, false } };
        Recorder seen;
        draw(seen, panel, model);
        assert(seen.has("Galen"));
        Click open = click_text(panel, model, brain, "Open Roster");
        assert(open.taken && open.action == Action::open_party);
    }

    // The status box's Pause.
    {
        Panel panel;
        Brain brain;
        brain.set_enabled(true);
        const Model model = running_model();
        Click pause = click_text(panel, model, brain, "Pause");
        assert(pause.taken && brain.paused() && !panel.expanded());
    }

    {
        Panel panel;
        Brain brain;
        Model model = running_model();
        panel.show(Tab::gear);
        assert(click_text(panel, model, brain, "Scan gear").action == Action::scan_gear);
        panel.set_gear({});
        Recorder seen;
        draw(seen, panel, model);
        assert(seen.has("No qualifying upgrades found"));
        d2d::autopilot::GearTip tip;
        tip.hero = "Lyra";
        tip.slot = "Right ring";
        tip.current = "Old ring";
        tip.candidate = "New ring";
        tip.source = "Shared tab 2";
        tip.recipient = "Nox";
        tip.before.speed[0] = 95;
        tip.after.speed[0] = 105;
        tip.before.ticks[0] = 9;
        tip.after.ticks[0] = 8;
        auto later = tip;
        later.required = 50;
        later.candidate = std::string(180, 'X');
        panel.set_gear({ tip, later });
        draw(seen, panel, model);
        assert(seen.has("Old item for Nox"));
        assert(seen.has("New ring") && seen.has("Shared tab 2") && seen.has("95 > 105%  9>8t"));
        assert(click_text(panel, model, brain, "Next").taken);
        draw(seen, panel, model);
        assert(seen.has("Level 50   +0.0 score"));
        for (const auto& text : seen.texts) assert(text.rect.right() <= panel_rect().right() - 24);
        assert(click_text(panel, model, brain, "Previous").taken);
        assert(click_text(panel, model, brain, "Rescan").action == Action::scan_gear);
        assert(click_text(panel, model, brain, "Party gear").action == Action::plan_gear);
        d2d::autopilot::PartyPlan plan;
        plan.heroes = { "Lyra", "Nox" };
        plan.shared = true;
        panel.set_plan(plan);
        draw(seen, panel, model);
        assert(seen.has("No eligible party upgrades"));
        plan.moves.push_back({ tip, 0 });
        tip.hero = "Nox";
        tip.source = "Lyra / Right ring";
        for (int i = 1; i < 6; ++i) plan.moves.push_back({ tip, i });
        panel.set_plan(plan);
        assert(click_text(panel, model, brain, "Nox").taken);
        draw(seen, panel, model);
        assert(seen.has("Shared stash included") && seen.has("After step 1  /  Lyra / Right ring"));
        for (int i = 0; i < 5; ++i) assert(click_text(panel, model, brain, "Next").taken);
        draw(seen, panel, model);
        assert(seen.has("After step 5  /  Lyra / Right ring"));
        for (const auto& text : seen.texts) assert(text.rect.right() <= panel_rect().right() - 24);
        assert(click_text(panel, model, brain, "Priority: Equal").action == Action::plan_gear);
        assert(panel.priority() == "Lyra");
        assert(click_text(panel, model, brain, "1.5x: Lyra").action == Action::plan_gear);
        assert(panel.priority() == "Nox");
        assert(click_text(panel, model, brain, "1.5x: Nox").action == Action::plan_gear);
        assert(panel.priority().empty());
        assert(click_text(panel, model, brain, "Rescan").action == Action::plan_gear);
        assert(click_text(panel, model, brain, "Individual").taken);
        panel.collapse();
        panel.show(Tab::gear);
        model.local_game = false;
        assert(click_text(panel, model, brain, "Scan gear").action == Action::none);
        assert(click_text(panel, model, brain, "Party gear").action == Action::none);
    }

    // The smaller immediate gain frees a much better hand-me-down. Use the
    // production allocator so a higher score cannot reuse the shared spare.
    {
        using d2d::autopilot::GearOffer;
        using d2d::autopilot::PartyPlan;
        Panel panel;
        Brain brain;
        panel.show(Tab::gear);
        const auto model = running_model();
        const auto offer = [](int seat, int item, int releases, float gain) {
            GearOffer made{ seat, item, releases, {} };
            made.tip.hero = seat == 0 ? "Lyra" : "Nox";
            made.tip.source = item == 0 ? "Shared tab 2" : "Nox / Helm";
            made.tip.candidate = item == 0 ? "Crown" : "Cap";
            made.tip.gain = gain;
            return made;
        };
        const std::vector offers{ offer(0, 0, -1, 10), offer(1, 0, 1, 8), offer(0, 1, -1, 12) };
        std::vector<std::string> calls;
        const auto scan = [&](std::string_view priority) {
            calls.emplace_back(priority);
            PartyPlan plan;
            plan.heroes = { "Lyra", "Nox" };
            plan.shared = true;
            plan.priority = priority;
            const int focus = priority.empty() ? -1 : priority == "Lyra" ? 0 : 1;
            plan.moves = d2d::autopilot::allocate_gear(offers, 1, 2, 2, focus);
            return plan;
        };
        panel.set_plan(scan("Lyra"));
        calls.clear();
        assert(click_text(panel, model, brain, "Optimize").action == Action::optimize_gear);
        panel.optimize_gear(scan);
        assert((calls == std::vector<std::string>{ "", "Lyra", "Nox" }));
        Recorder seen;
        draw(seen, panel, model);
        assert(panel.priority() == "Nox" && seen.has("2 steps") && seen.has("From Shared tab 2"));
        assert(seen.has("Advisory   /   Equal vs best   /   Heroes 10.0 to 20.0   /   Mercs 0.0 to 0.0"));
        static_cast<void>(click_text(panel, model, brain, "Next"));
        draw(seen, panel, model);
        assert(seen.has("After step 1  /  Nox / Helm"));
        assert(calls.size() == 3);
        // Mercenary points break a tie but cannot outweigh even one lost hero point.
        panel.optimize_gear([](std::string_view priority) {
            PartyPlan plan;
            plan.heroes = { "Lyra", "Nox" };
            plan.priority = priority;
            plan.moves.resize(2);
            plan.moves[0].tip.gain = priority == "Lyra" ? 9.f : 10.f;
            plan.moves[1].tip.merc = true;
            plan.moves[1].tip.gain = priority == "Lyra" ? 100.f : priority == "Nox" ? 7.f : 5.f;
            return plan;
        });
        assert(panel.priority() == "Nox");
        panel.optimize_gear([&](std::string_view priority) {
            auto plan = scan({});
            plan.priority = priority;
            return plan;
        });
        assert(panel.priority().empty());
        PartyPlan solo;
        solo.heroes = { "Lyra" };
        panel.set_plan(std::move(solo));
        assert(click_text(panel, model, brain, "Optimize").action == Action::none);
    }

    // Inspector tab: shows the brain's decision, and Pin Overlay keeps the card up once the panel closes.
    {
        using d2d::autopilot::DecisionReason;
        using d2d::autopilot::Severity;
        using d2d::autopilot::Tone;
        Panel panel;
        Brain brain;
        brain.set_enabled(true);
        panel.expand();
        Model model = running_model();
        auto& trace = model.status.decision;
        trace.objective = "Hell Mephisto";
        trace.state = "Retreating";
        trace.tone = Tone::critical;
        trace.reasons = { { "Life below threshold", "34%", Severity::caution }, { "Nearby champions", "3", Severity::critical },
                          { "Lightning resistance", "22%", Severity::caution }, { "Rejuvenation potions", "0", Severity::caution } };
        trace.next_action = "Return to town and replenish supplies";
        trace.history = { { "Traveling", "Hell Mephisto" }, { "Fighting", "Hell Mephisto" }, { "Retreating", "Hell Mephisto" } };
        Click opened = click_text(panel, model, brain, "Inspector");
        assert(opened.taken && panel.tab() == Tab::inspector);
        Recorder seen;
        draw(seen, panel, model);
        for (const std::string_view text : { "AUTOPILOT - DECISION INSPECTOR", "Hell Mephisto", "Retreating", "Life below threshold", "34%",
                                             "Nearby champions", "Lightning resistance", "22%", "Rejuvenation potions", "NEXT ACTION",
                                             "Return to town and replenish", "supplies", "Traveling", "Fighting", "Pin Overlay" })
            assert(seen.has(text));
        assert(!panel.inspector_pinned());
        trace.history.insert(trace.history.begin(), { "A very long earlier state that cannot fit in the history strip", "" });
        draw(seen, panel, model);
        assert(seen.has("Fighting") && !seen.has(trace.history.front().state));
        Click pin = click_text(panel, model, brain, "Pin Overlay");
        assert(pin.taken && panel.inspector_pinned() && panel.expanded());
        draw(seen, panel, model);
        assert(seen.has("Unpin Overlay"));

        // Closed: the compact bar and the pinned card, both live.
        Click close = click_text(panel, model, brain, "Close");
        assert(close.taken && !panel.expanded() && panel.inspector_pinned());
        draw(seen, panel, model);
        assert(seen.has("Running") && seen.has("AUTOPILOT - DECISION INSPECTOR") && seen.has("Reason:") && seen.has("Next action:"));
        assert(seen.has("Unpin") && seen.has("Panel"));
        const Rect card = inspector_rect();
        assert(card.x > compact_rect(model).right() - 200);   // on the right, away from the Party button
        assert(card.right() <= 800 && card.y >= 0);
        // The pinned card sits below the status box (which ends at y 138), so it never covers the box or its
        // Pause / Panel buttons, and stays clear of the Autopilot button beside Party while the bot is off.
        assert(card.y >= 74 + 64);
        assert(card.y > compact_rect(model).bottom());
        Model off = model;
        off.status.enabled = false;
        assert(card.y > compact_rect(off).bottom());
        // The card as drawn: its bottom edge stays well above the mana orb, and there is no excess gap
        // between the next action text and the card's Unpin / Panel buttons.
        int card_bottom = 0;
        for (const Drawn& fill : seen.fills)
            if (fill.rect.x >= card.x && fill.rect.right() <= card.right() && fill.rect.y >= card.y && fill.rect.wide == card.wide)
                card_bottom = std::max(card_bottom, fill.rect.bottom());
        assert(card_bottom > card.y && card_bottom < 500);
        const auto [nx, ny] = seen.centre_of("Return to town and replenish supplies");
        const auto [ux, uy] = seen.centre_of("Unpin");
        static_cast<void>(nx); static_cast<void>(ux);
        assert(uy > ny && uy - ny <= 40);
        assert(card_bottom - uy <= 24);
        // A press just below the card's bottom edge is the world's.
        assert(!panel.covers(card.mid_x(), card_bottom + 2, model));
        assert(panel.covers(card.mid_x(), card_bottom - 2, model));
        assert(panel.covers(card.x + 4, card.y + 4, model));
        assert(!panel.covers(card.x - 20, card.y + 4, model));
        assert(!panel.covers(card.mid_x(), 500, model));
        // A press on the card's text is taken, so it never walks the hero, and the card stays.
        const auto [ox, oy] = seen.centre_of("Objective:");
        Click on_card = click(panel, ox, oy, model, brain);
        assert(on_card.taken && panel.inspector_pinned() && !panel.expanded());
        // The card's Panel opens the panel; closing it leaves the card pinned.
        panel.show(Tab::overview);
        static_cast<void>(click_text(panel, model, brain, "Close"));
        Click open_panel = click_text(panel, model, brain, "Panel", 1);
        assert(panel.tab() == Tab::inspector);   // 0 is the status box's Panel
        assert(open_panel.taken && panel.expanded() && panel.inspector_pinned());
        static_cast<void>(click_text(panel, model, brain, "Close"));
        assert(!panel.expanded());
        // Unpin hides the card, and the spot is the world's again.
        Click unpin = click_text(panel, model, brain, "Unpin");
        assert(unpin.taken && !panel.inspector_pinned());
        assert(!panel.covers(ox, oy, model));
        Click world = click(panel, ox, oy, model, brain);
        assert(!world.taken);
    }

    std::puts("test_autopilot_panel: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "test_autopilot_panel: %s\n", error.what());
    return 1;
}
