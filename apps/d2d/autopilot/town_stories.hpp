// SPDX-License-Identifier: GPL-3.0-or-later
// Read the same leader's journal as Camp. A memory belongs to the finder
// or record holder only when the producer actually recorded that name.
#pragma once

#include "autopilot/bonds.hpp"
#include "autopilot/journey.hpp"
#include "autopilot/living_towns.hpp"
#include "autopilot/memories.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace d2d::client::living {

struct Voice {
    std::string_view name;
    // A habit, a question and a thought for the road.
    std::string_view idle[3];
    std::string_view reply[3];
    std::string_view victory, danger, find, feat;
};

inline constexpr Voice kVoices[]{
    { "Galen", { "I'll take first watch.", "Join me for a prayer?", "Stay close on the road." },
      { "I'll keep you company.", "Gladly, my friend.", "We go together." },
      "Light guide us onward.", "No one gets left behind.", "May it serve you well.", "An honor to fight beside you." },
    { "Rurik", { "Time to hone the axes.", "Care for a wrestle?", "I call the front rank." },
      { "Save some work for me.", "After supper!", "I'll make us a path." },
      "Ha! I'd do it again.", "Next time, get behind me.", "Can I hit things with it?", "Now I've got a mark to beat." },
    { "Nox", { "I'm counting bones.", "Fancy a game of bones?", "The dead can lead the way." },
      { "A fine way to pass a life.", "Ask again after I'm dead.", "I'll bring up the remains." },
      "Such interesting bones.", "I prefer a living captain.", "No curse? How dull.", "The dead are impressed." },
    { "Kira", { "Time to restring my bow.", "A round of target practice?", "I'll take the high ground." },
      { "Keep an eye on the gate.", "If we keep score.", "Leave me a clear shot." },
      "One less target.", "I'll cover the retreat.", "Good eye.", "Let's see you do it twice." },
    { "Rowan", { "The wolves need feeding.", "Come feed the wolves?", "The wind has turned." },
      { "I'll sit with you.", "When the pack settles.", "The pack stays together." },
      "The wilds can breathe again.", "Even wolves fall back.", "A gift from the trail.", "The pack is stronger for it." },
    { "Vex", { "Checking the tripwires.", "Up for a knife trick?", "Watch where you step." },
      { "Quietly, please.", "Pass. I'm on watch.", "I'll scout ahead." },
      "One name crossed off.", "We need a second way out.", "Keep that out of sight.", "Clean work." },
    { "Ember", { "I'll light the fire.", "Anyone want hot tea?", "Mind the sparks." },
      { "I'll put the kettle on.", "Only if there's time.", "Try to keep up." },
      "That calls for a toast.", "I hate those close shaves.", "Let me see the markings!", "Show me how you did that." },
    { "Lyra", { "Checking my map again.", "Walk the perimeter with me?", "Leave a torch at the fork." },
      { "I'll lend a hand.", "One round, then we rest.", "I'll mark the way back." },
      "One less shadow on the road.", "Let's get everyone home.", "Save room for that.", "I owe you a drink." }
};

struct Speaker {
    int id;
    const Voice* voice;
};

enum class Topic { victory, danger, find, feat, idle };

struct Exchange {
    int first = -1, second = -1;
    std::string_view opening;
    std::string_view reply;

    std::string_view words(int id, int line) const {
        if (line < 0 || line >= 2 * kLine) return {};
        if (line < kLine && id == first) return opening;
        if (line >= kLine && id == second) return reply;
        return {};
    }
};

// The first line recalls a shared event. Neither speaker claims the
// other's credit. The answer changes as the pair grows closer.
constexpr Exchange reminisce(const Bond& link, int first, int second, std::size_t turn) {
    const bool compete = link.rivalry && (!link.friendship || turn % 2);
    const bool alternate = (link.rivalry && link.friendship ? turn / 2 : turn) % 2 != 0;
    Exchange lines{ first, second, {}, {} };
    if (compete) {
        if (link.leads) lines.opening = alternate ? "The Hall lead changed hands." : "Remember that Hall upset?";
        else if (link.kills) lines.opening = alternate ? "That kill race was close." : "We nearly tied on kills.";
        else lines.opening = alternate ? "That damage race was close." : "We nearly tied on damage.";
        if (!link.rivals()) lines.reply = alternate ? "Fancy another round?" : "I was keeping count.";
        else if (link.friendship >= 25) lines.reply = alternate ? "Still friends. Still rivals." : "Best of three, old friend?";
        else lines.reply = alternate ? "Try to keep up this time." : "Next round is mine.";
    } else {
        if (link.raises) lines.opening = alternate ? "Remember that rescue?" : "One of us nearly stayed down.";
        else if (link.escapes) lines.opening = alternate ? "We both barely made it." : "Remember our narrow escape?";
        else lines.opening = alternate ? "A lord fell to us." : "We brought down a lord together.";
        if (link.stage() == "Sworn") lines.reply = alternate ? "Together to the very end." : "My life is bound to yours.";
        else if (link.stage() == "Friends") lines.reply = alternate ? "Always at your side, friend." : "I trust you with my life.";
        else if (link.stage() == "Companions") lines.reply = alternate ? "We make a good team." : "I've got your back.";
        else lines.reply = alternate ? "A promising start." : "I'm glad we met.";
    }
    return lines;
}

enum class Reaction { saved, rescue, escape, death, third, boss, unique, set, rune, taking, losing, home, count };

class Stories {
public:
    bool overhead = true;
    void restart(std::size_t baseline = 0);
    void toggle();
    void begin(std::uint32_t now);
    void bind(int id, std::string_view name);
    void status(int id, bool dead, std::int64_t life, std::int64_t maximum, bool field,
                Memories* book = nullptr, std::string_view area = {});
    [[nodiscard]] int party_deaths() const { return int(deaths_) + extra_deaths_; }
    void finish(bool town, std::string_view front);
    void rescue(int helper, int fallen);
    void victory(int id);
    void found(std::string_view name, Reaction kind);
    void caption(std::string_view text);
    [[nodiscard]] Exchange show(std::uint32_t now, bool busy, const Bonds& bonds, bool strip = false);
    static std::string_view memory_line(std::string_view name, MemoryKind kind, std::size_t part);
    static std::string phrase(std::string_view name, Reaction event, std::size_t turn, const Bond* link);

    // Session-local. Select once at the first visible frame, then keep the
    // same two people and words even if a journal row arrives mid-reply.
    template<class Slots>
    const Exchange& choose(const Town& town, const Slots& slots, const Journey& journal, int difficulty,
                           const Bonds* bonds = nullptr, Memories* book = nullptr) {
        if (serial_ == town.exchange) return current_;
        serial_ = town.exchange;
        current_ = {};
        std::array<Speaker, std::size(kVoices)> speakers{};
        std::size_t count = 0;
        for (const auto& walk : town.walks) {
            const auto slot = std::ranges::find_if(slots, [&](const auto& row) { return row.player == walk.id; });
            if (slot == slots.end() || count == speakers.size()) continue;
            const auto voice = std::ranges::find(kVoices, std::string_view(slot->name), &Voice::name);
            if (voice != std::end(kVoices)) speakers[count++] = { walk.id, voice };
        }
        if (count < 2) return current_;
        if (leader_ != journal.hero()) {
            leader_ = journal.hero();
            memories_ = {};
            heard_ = {};
            recent_ = { Topic::idle, Topic::idle };
        }
        if (bonds && recall_party(std::span(speakers).first(count), *bonds)) {
            if (book) static_cast<void>(book->talk({}, 0, false));  // Count this fresh exchange.
            return current_;
        }
        std::size_t first = (serial_ - 1) % count;
        Topic topic = Topic::idle;
        const auto total = journal.count(Chapter::all);
        // Absolute row numbers survive appends. Never quote file text.
        for (std::size_t i = 0; i < std::min(total, heard_.size()); ++i) {
            const auto number = total - i;
            if (number <= baseline_) break;
            if (heard_[number % heard_.size()] == number) continue;
            const auto& event = journal.entry(Chapter::all, i);
            if (event.difficulty != difficulty) continue;
            const auto memory = recall(event);
            if (memory.topic == Topic::idle || std::ranges::contains(recent_, memory.topic)) continue;
            if (!memory.owner.empty()) {
                const auto end = speakers.begin() + std::ptrdiff_t(count);
                const auto owner = std::find_if(speakers.begin(), end, [&](const Speaker& person) {
                    return person.voice->name == memory.owner;
                });
                if (owner == end || memory.owner == leader_.name) continue;
                first = std::size_t(owner - speakers.begin());
            }
            current_.opening = memory.words;
            heard_[number % heard_.size()] = number;
            topic = memory.topic;
            break;
        }
        if (book && recall_old(*book, std::span(speakers).first(count), topic == Topic::idle)) return current_;
        const auto& speaker = speakers[first];
        const auto& listener = speakers[(first + 1 + ((serial_ - 1) / count) % (count - 1)) % count];
        if (bonds && topic == Topic::idle) {
            const auto left = std::size_t(speaker.voice - kVoices);
            const auto right = std::size_t(listener.voice - kVoices);
            const auto* link = bonds->lookup(speaker.voice->name, listener.voice->name);
            auto& visits = memories_[std::min(left, right)][std::max(left, right)];
            if (link && visits++ % 2 == 0 && (!book || book->shared(speaker.voice->name, listener.voice->name))) {
                current_ = reminisce(*link, speaker.id, listener.id, visits / 2);
                recent_ = { topic, recent_[0] };
                return current_;
            }
        }
        current_.first = speaker.id;
        current_.second = listener.id;
        const auto& voice = *listener.voice;
        switch (topic) {
        case Topic::victory: current_.reply = voice.victory; break;
        case Topic::danger: current_.reply = voice.danger; break;
        case Topic::find: current_.reply = voice.find; break;
        case Topic::feat: current_.reply = voice.feat; break;
        case Topic::idle: {
            const auto index = std::size_t(speaker.voice - kVoices);
            const auto turn = turns_[index]++ % 3;
            current_.opening = speaker.voice->idle[turn];
            current_.reply = voice.reply[turn];
            break;
        }
        }
        recent_ = { topic, recent_[0] };
        return current_;
    }

private:
    static constexpr std::size_t kCount = std::size(kVoices);
    struct Actor {
        int id = -1, lowest = 11;
        std::string area;
        bool present = false, known = false, dead = false, low = false;
        std::array<std::size_t, std::size_t(Reaction::count)> turns{};
        std::array<std::optional<std::uint32_t>, std::size_t(Reaction::count)> last{};
    };
    struct Cue {
        Reaction event = Reaction::count;
        std::size_t speaker = kCount, other = kCount;
        std::uint32_t time = 0;
    };
    std::array<Actor, kCount> actors_{};
    Actor unnamed_;
    int extra_deaths_ = 0;
    Cue pending_, playing_, memory_;
    std::string live_text_, town_text_;
    std::size_t baseline_ = 0, front_ = kCount, deaths_ = 0;
    std::uint32_t now_ = 0;
    std::optional<std::uint32_t> started_;
    bool fresh_ = true;
    bool rough_ = false, field_ = false, helper_turn_ = false, loser_turn_ = false;
    [[nodiscard]] std::size_t actor(int id) const;
    void offer(Reaction event, std::size_t speaker, std::size_t other = kCount);
    std::string tell(const Cue& cue, const Bonds& bonds);
    bool recall_old(Memories& book, std::span<const Speaker> speakers, bool idle);
    bool recall_party(std::span<const Speaker> speakers, const Bonds& bonds);
    struct Memory {
        Topic topic = Topic::idle;
        std::string_view words, owner;
    };

    static Memory recall(const JourneyEntry& event) {
        const std::string_view title = event.title;
        if (event.chapter == Chapter::bosses && event.battle.boss >= 0 && std::size_t(event.battle.boss) < kActBosses.size()) {
            constexpr std::string_view victories[]{ "Andariel fell. Still smell poison.", "Duriel fell. I'm still cold.", "Mephisto fell in his own lair.", "Diablo fell. What a roar.", "Baal fell. The real one." };
            static_assert(std::size(victories) == kActBosses.size());
            if (event.battle.result == Result::victory) return { Topic::victory, victories[event.battle.boss], {} };
            if (event.battle.result == Result::death) return { Topic::danger, "Our leader fell in a boss fight.", {} };
            if (event.battle.result == Result::retreat) return { Topic::danger, "Remember that retreat?", {} };
        }
        if (event.chapter == Chapter::moments) {
            if (title.starts_with("Close call  ")) return { Topic::danger, "We nearly lost our leader.", {} };
            if (!event.area.empty() && title.starts_with("PB  ")) return { Topic::feat, "I beat my old mark.", event.area };
            if (!event.area.empty() && title.starts_with("Led damage  ")) return { Topic::feat, "I dealt the most damage.", event.area };
        }
        if (event.chapter == Chapter::setbacks) {
            if (title == "Death") return { Topic::danger, "Our leader fell once.", {} };
            if (title == "Emergency exit") return { Topic::danger, "That was a narrow escape.", {} };
        }
        if (event.chapter == Chapter::finds) {
            const auto split = title.find(" / ");
            const auto found = title.find(" found ");
            if (split == title.npos || found == title.npos || found <= split + 3 || found + 7 >= title.size()) return {};
            const auto owner = title.substr(split + 3, found - split - 3);
            const auto kind = title.substr(0, split);
            if (kind == "Rune") return { Topic::find, "Remember that rune I found?", owner };
            if (kind == "Unique") return { Topic::find, "Remember my unique find?", owner };
            if (kind == "Set") return { Topic::find, "Remember that set piece I found?", owner };
        }
        return {};
    }

    std::array<std::array<std::size_t, std::size(kVoices)>, std::size(kVoices)> memories_{};
    CareerHero leader_;
    Exchange current_;
    std::size_t serial_ = 0;
    std::array<std::size_t, std::size(kVoices)> turns_{};
    std::array<std::size_t, 32> heard_{};
    std::array<Topic, 2> recent_{ Topic::idle, Topic::idle };
};

}  // namespace d2d::client::living
