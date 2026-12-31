// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/town_stories.hpp"

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <utility>

namespace d2d::client::living {
namespace {
struct Lines {
    std::string_view name;
    std::string_view words[std::size_t(Reaction::count)][3];
};

constexpr Lines kReactions[]{
    { "Galen", {
        { "I owe you my life.", "You upheld your oath.", "Your hand saved me." },  // saved
        { "Rise. I'll guard you.", "Back on your feet.", "Stand behind my shield." },  // rescue
        { "The Light kept me.", "I can hold the line.", "My watch goes on." },  // escape
        { "Guard the fallen.", "Honor our fallen.", "We lost one. Close ranks." },  // death
        { "Three falls. Shields up.", "Three down. Stay close.", "Three deaths. Guard us." },  // third
        { "The Light prevails!", "A lord falls to justice.", "Evil yields to honor." },  // boss
        { "A gift for our cause.", "I'll put this to good use.", "A worthy find indeed." },  // unique
        { "A piece of a noble set.", "I'll guard this set piece.", "A set worth uniting." },  // set
        { "A high rune! Guard it well.", "A rune worthy of an oath.", "This rune could shield us." },  // rune
        { "I'll lead the charge.", "My arm leads us now.", "First in damage. Onward!" },  // taking
        { "You lead. I'll guard.", "Your blows lead ours.", "Lead on. I salute you." },  // losing
        { "Safe now. Take heart.", "Rest. I'll take watch.", "Home. Lay down your arms." },  // home
    } },
    { "Rurik", {
        { "Ha! Back for more!", "You woke the bear!", "I'm up! Who's next?" },  // saved
        { "Up! More skulls await!", "Rise and roar!", "No naps on my watch!" },  // rescue
        { "Too tough to die!", "Ha! Barely a scratch!", "Still swinging!" },  // escape
        { "A warrior falls!", "Avenge the fallen!", "One fell. Roar louder!" },  // death
        { "Three falls! Hit harder!", "Three deaths. My turn!", "Three falls. No fear!" },  // third
        { "A lord beneath my boot!", "Ha! Fell like timber!", "Who's the big one now?" },  // boss
        { "Ha! Look what I found!", "Mine! Feast your eyes!", "A trophy fit for a king!" },  // unique
        { "One piece! I want the lot!", "A set fit for a warlord!", "Find me the rest of this set!" },  // set
        { "A high rune! Hear me roar!", "Ha! A rune for a king!", "This rune deserves a feast!" },  // rune
        { "I hit hardest now!", "Top that swing!", "I lead! Catch me!" },  // taking
        { "You hit harder? Ha!", "Enjoy first for now!", "I'll take it back!" },  // losing
        { "Home! Where's the ale?", "Back! What a brawl!", "Rough road. Double ale!" },  // home
    } },
    { "Nox", {
        { "My grave can wait.", "Spoiled my funeral.", "Back among the doomed." },  // saved
        { "Rise. Wrong grave.", "Death can share.", "Up. You're not ripe." },  // rescue
        { "Nearly met my trade.", "Still warm. Curious.", "I cheated the worms." },  // escape
        { "A future skeleton.", "Death keeps receipts.", "Another pulse gone." },  // death
        { "Three deaths. Tidy.", "Three for the worms.", "Third time's a wake." },  // third
        { "A fine lord of bones.", "Even lords rot.", "Grand corpse. Truly." },  // boss
        { "A find worth burying.", "I'll take it to my grave.", "A relic for my crypt." },  // unique
        { "A set. Like ribs, but useful.", "Part of a dead man's wardrobe?", "A set piece. Collect them all." },  // set
        { "A high rune. Bury it with me.", "A rune to die for.", "A high rune. How very grave." },  // rune
        { "My tally leads. Grim.", "Death leads in damage.", "My tally tops yours." },  // taking
        { "Outdone. How mortal.", "You lead. For now.", "My crown needs dusting." },  // losing
        { "Home. Count the living.", "Back to softer graves.", "Safe. Relatively." },  // home
    } },
    { "Kira", {
        { "Good timing. I'm up.", "I saw your hand.", "Thanks. Eyes forward." },  // saved
        { "Up. Watch that flank.", "Clear shot. Get up.", "Rise. I've got eyes out." },  // rescue
        { "Close. I adjusted.", "I saw the gap in time.", "Still steady. Still here." },  // escape
        { "One fell. Scan the ridge.", "A loss. Watch the rear.", "One down. Check cover." },  // death
        { "Third loss. Spread out.", "Three falls. Look sharp.", "Three deaths. Check angles." },  // third
        { "One less lord to track.", "Target down. Clear.", "Lord down. Eyes ahead." },  // boss
        { "Sharp eyes pay off.", "Look what I spotted.", "A find worth tracking." },  // unique
        { "Set piece. Watch for its match.", "I spotted part of a set.", "One piece. I'll track the rest." },  // set
        { "High rune. Good thing I looked.", "A high rune. Eyes pay off.", "I caught that rune's glint." },  // rune
        { "My aim puts me first.", "I lead. Check the marks.", "Precision takes first." },  // taking
        { "You're ahead. I noticed.", "You lead. I see why.", "New lead. Nice aim." },  // losing
        { "Back. Check the gate.", "Safe. I'll scout later.", "Home. Check the route." },  // home
    } },
    { "Rowan", {
        { "Roots hold me again.", "You drew me to spring.", "I breathe again." },  // saved
        { "Rise like the oak.", "Stand with the pack.", "Wake. The wilds call." },  // rescue
        { "My roots held fast.", "The sap still rises.", "I bend. I do not break." },  // escape
        { "The pack mourns.", "A leaf falls too soon.", "The forest feels a loss." },  // death
        { "Three falls. Draw close.", "Three lives like leaves.", "Three losses. Stay as one." },  // third
        { "A lord falls. Roots stir.", "The wild breathes freer.", "A blight cut away." },  // boss
        { "A gift from the earth.", "The trail gave me this.", "A treasure among thorns." },  // unique
        { "One strand of a greater weave.", "A set grows piece by piece.", "Even steel seeks its pack." },  // set
        { "A high rune. Old as the hills.", "A rune like a sleeping seed.", "Such power in a little stone." },  // rune
        { "I lead the hunt now.", "My blows lead the pack.", "The oak stands tallest." },  // taking
        { "You lead the hunt.", "Your claws lead now.", "The pack has a new lead." },  // losing
        { "Home. Tend the wounded.", "Back to kinder soil.", "Rest beneath these boughs." },  // home
    } },
    { "Vex", {
        { "Fine. I owe you one.", "Add it to my tab.", "You saved your asset." },  // saved
        { "Up. You'll cost us.", "Saved you. Pay later.", "Rise. Interest accrues." },  // rescue
        { "Still alive. Cheap trick.", "Risk paid off. Barely.", "Margin was a bit thin." },  // escape
        { "One down. Costly.", "Death added a fee.", "A loss on the ledger." },  // death
        { "Third loss. Expensive.", "Three deaths. Bad odds.", "Three falls. Recalculate." },  // third
        { "Lord down. Debt paid.", "One less liability.", "Lord erased. Next mark?" },  // boss
        { "Found a tidy profit.", "This one's worth keeping.", "My favorite kind of loot." },  // unique
        { "Set piece. Sold separately.", "A set. More work for me.", "Part of a set. How convenient." },  // set
        { "A high rune. Nobody blink.", "Now that's a profitable rune.", "High rune. Hands where I see them." },  // rune
        { "I lead. Do the math.", "I'm ahead. Obviously.", "My numbers win now." },  // taking
        { "You lead? Recount.", "Enjoy the margin.", "I'm behind. How novel." },  // losing
        { "Back. Audit the damage.", "Home. Cut our losses.", "Safe. At quite a price." },  // home
    } },
    { "Ember", {
        { "My spark is back!", "You rekindled me!", "I'm burning again!" },  // saved
        { "Rise, little spark!", "Up! More magic awaits!", "Back to the flame!" },  // rescue
        { "My flame nearly died!", "Still a spark in me!", "I can burn brighter!" },  // escape
        { "A flame went out.", "One spark gone dark.", "Can magic undo this loss?" },  // death
        { "Three sparks gone dark.", "Three deaths. Why three?", "Three falls. We need wards." },  // third
        { "A lord undone! How?", "What power we unleashed!", "A lord falls! More power!" },  // boss
        { "What secrets are in this?", "I must study this find!", "Ooh! Let me test this!" },  // unique
        { "A set! Do the charms interact?", "A set piece! I want the rest!", "How does this set bind its magic?" },  // set
        { "A high rune! What's inside?", "Oh, the words this rune could make!", "Let me study this high rune!" },  // rune
        { "My fire leads now!", "I'm first! More power!", "My spark outshines all!" },  // taking
        { "You lead! Teach me?", "How'd you pass me?", "You lead. More fire!" },  // losing
        { "Home. Time to study.", "Back. I need a ward.", "Safe. Mind the embers." },  // home
    } },
    { "Lyra", {
        { "I'm up. Thank you.", "You got me back.", "Steady now. I'm back." },  // saved
        { "Up. Lean on me.", "Easy. I've got you.", "Rise. Take my hand." },  // rescue
        { "I'm steady again.", "Close. I'm all right.", "I can carry on now." },  // escape
        { "One fell. Regroup.", "A loss. Check the others.", "One down. Stay calm." },  // death
        { "Three deaths. Reset.", "Three falls. New plan.", "Third loss. Take stock." },  // third
        { "Lord down. Check wounds.", "Boss down. Regroup.", "Lord down. Next route?" },  // boss
        { "I found something good.", "I'll mark this find.", "This is worth packing." },  // unique
        { "A set piece. Check our stash.", "One piece. List the others.", "Set piece. Let's keep track." },  // set
        { "High rune. Pack it carefully.", "A high rune. Keep it safe.", "Let's plan around this rune." },  // rune
        { "I lead in damage now.", "I'm ahead. Stay steady.", "First in damage. Focus." },  // taking
        { "You lead. Keep it up.", "You're ahead. Good work.", "You passed me. Bravo." },  // losing
        { "Home. Take a breath.", "Back. Check supplies.", "Safe now. Rest a moment." },  // home
    } },
};

constexpr std::size_t voice_index(std::string_view name) {
    const auto found = std::ranges::find(kVoices, name, &Voice::name);
    return std::size_t(found - kVoices);
}

constexpr bool addressed(Reaction event) {
    return event == Reaction::saved || event == Reaction::rescue || event == Reaction::taking || event == Reaction::losing;
}

static_assert(std::size(kReactions) == std::size(kVoices));
static_assert([] {
    for (std::size_t i = 0; i < std::size(kReactions); ++i) {
        if (kReactions[i].name != kVoices[i].name) return false;
        for (const auto& row : kReactions[i].words)
            for (const auto line : row) if (line.empty() || line.size() > 36) return false;
    }
    return true;
}());
}  // namespace

std::string Stories::phrase(std::string_view name, Reaction event, std::size_t turn, const Bond* link) {
    const auto index = voice_index(name);
    if (index == kCount || std::size_t(event) >= std::size_t(Reaction::count)) return {};
    std::string result(kReactions[index].words[std::size_t(event)][turn % 3]);
    if (link && addressed(event)) {
        const bool warm = link->friendship >= 25;
        const bool tease = link->rivals();
        if (warm || tease) {
            const char mark = result.back();
            result.pop_back();
            constexpr std::string_view terms[][3]{
                { ", friend", ", champion", ", dear rival" },
                { ", kin", ", pup", ", old bear" },
                { ", old soul", ", bones", ", dear pest" },
                { ", partner", ", rookie", ", old hawk" },
                { ", kin", ", cub", ", sly wolf" },
                { ", partner", ", amateur", ", dear mark" },
                { ", friend", ", cinder", ", hotshot" },
                { ", friend", ", ace", ", old rival" },
            };
            static_assert(std::size(terms) == std::size(kVoices));
            result += terms[index][warm && tease ? 2 : warm ? 0 : 1];
            result += mark;
        }
    }
    return result;
}

void Stories::restart(std::size_t baseline) {
    const bool enabled = overhead;
    *this = Stories{};
    overhead = enabled;
    baseline_ = baseline;
}

void Stories::toggle() {
    overhead = !overhead;
    pending_ = playing_ = {};
}

void Stories::begin(std::uint32_t now) {
    if (fresh_) {
        // Vary the first line between games without a random draw or a saved cursor.
        for (auto& hero : actors_) hero.turns.fill((now / 1000) % 3);
        fresh_ = false;
    }
    now_ = now;
    unnamed_.present = false;
    for (auto& hero : actors_) hero.present = false;
}

void Stories::bind(int id, std::string_view name) {
    const auto index = voice_index(name);
    if (id < 0) return;
    auto& hero = index == kCount ? unnamed_ : actors_[index];
    if (hero.present) {
        hero.id = -1;
        return;
    }
    if (hero.id != id) hero.known = hero.low = false;
    hero.id = id;
    hero.present = true;
}

std::size_t Stories::actor(int id) const {
    if (id >= 0)
        for (std::size_t i = 0; i < kCount; ++i)
            if (actors_[i].present && actors_[i].id == id) return i;
    return kCount;
}

void Stories::offer(Reaction event, std::size_t speaker, std::size_t other) {
    if (speaker >= kCount || speaker == other || (addressed(event) && other == kCount)) return;
    const auto& hero = actors_[speaker];
    if (!hero.present || hero.id < 0) return;
    if (other < kCount && (!actors_[other].present || actors_[other].id < 0)) return;
    const Cue cue{ event, speaker, other, now_ };
    if (event < Reaction::taking || memory_.speaker == kCount || now_ != memory_.time) memory_ = cue;
    if (!overhead) return;
    const auto& last = hero.last[std::size_t(event)];
    if ((last && now_ - *last < 116000) || (started_ && now_ - *started_ < 16000)) return;
    // A death, rescue or boss takes priority over a change on the meter.
    if (pending_.speaker != kCount && now_ - pending_.time <= 4000 && event >= Reaction::taking) return;
    pending_ = cue;
}

void Stories::rescue(int helper, int fallen) {
    const auto left = actor(helper), right = actor(fallen);
    if (left == kCount || right == kCount || left == right) return;
    if (helper_turn_) offer(Reaction::rescue, left, right);
    else offer(Reaction::saved, right, left);
    helper_turn_ = !helper_turn_;
}

void Stories::victory(int id) { offer(Reaction::boss, actor(id)); }
void Stories::found(std::string_view name, Reaction kind) {
    if (kind == Reaction::unique || kind == Reaction::set || kind == Reaction::rune) offer(kind, voice_index(name));
}

void Stories::status(int id, bool dead, std::int64_t life, std::int64_t maximum, bool field,
                     Memories* book, std::string_view area) {
    const auto index = actor(id);
    if (index == kCount && (!book || !unnamed_.present || unnamed_.id != id)) return;
    auto& hero = index == kCount ? unnamed_ : actors_[index];
    if (index == kCount && dead && hero.known && !hero.dead) ++extra_deaths_;
    if (index != kCount && dead && hero.known && !hero.dead) {
        ++deaths_;
        rough_ = true;
        for (std::size_t offset = 1; offset < kCount; ++offset) {
            const auto witness = (index + offset) % kCount;
            const auto& other = actors_[witness];
            if (other.present && other.id >= 0 && !other.dead) {
                offer(deaths_ == 3 ? Reaction::third : Reaction::death, witness, index);
                break;
            }
        }
    }
    hero.dead = dead;
    hero.known = true;
    if (dead || !field || life <= 0 || maximum <= 0) hero.low = false;
    else if (life <= maximum / 10) {
        const int percent = int(double(life) * 100 / double(maximum));
        if (!hero.low || percent < hero.lowest) {
            hero.lowest = percent;
            hero.area = area;
        }
        hero.low = true;
    } else if (hero.low && life >= maximum - maximum / 2) {
        hero.low = false;
        if (book) book->escape(id, hero.lowest, hero.area, Memories::today());
        if (index == kCount) return;
        rough_ = true;
        offer(Reaction::escape, index);
    }
}

void Stories::finish(bool town, std::string_view front) {
    const auto next = voice_index(front);
    if (next != front_) {
        if (pending_.event == Reaction::taking || pending_.event == Reaction::losing) pending_ = {};
        if (memory_.event == Reaction::taking || memory_.event == Reaction::losing) memory_ = {};
    }
    if (next != kCount && front_ != kCount && next != front_) {
        if (loser_turn_) offer(Reaction::losing, front_, next);
        else offer(Reaction::taking, next, front_);
        loser_turn_ = !loser_turn_;
    }
    front_ = next;
    if (!unnamed_.present) unnamed_.known = unnamed_.low = false;
    for (auto& hero : actors_) if (!hero.present) hero.known = hero.low = false;
    if (town && field_ && rough_) {
        for (std::size_t i = 0; i < kCount; ++i)
            if (actors_[i].present && actors_[i].id >= 0 && !actors_[i].dead) {
                offer(Reaction::home, i);
                break;
            }
    }
    if (town) rough_ = false;
    field_ = !town;
}

void Stories::caption(std::string_view text) {
    if (text.empty()) return;
    const auto duplicate = [&](const Cue& cue) {
        if (cue.speaker == kCount) return false;
        const bool named = text.contains(kVoices[cue.speaker].name);
        switch (cue.event) {
        case Reaction::taking:
        case Reaction::losing: return named && text.contains("passed") && text.contains("damage");
        case Reaction::unique:
        case Reaction::set:
        case Reaction::rune: return named && text.contains("found");
        case Reaction::escape: return (named && text.contains("back from")) || text.starts_with("Life recovered");
        case Reaction::saved:
        case Reaction::rescue: return text.contains("Rescu") || text.contains("Reviv");
        default: return false;
        }
    };
    if (duplicate(memory_)) memory_ = {};
    if (duplicate(pending_)) pending_ = {};
    if (duplicate(playing_)) playing_ = {};
}

std::string Stories::tell(const Cue& cue, const Bonds& bonds) {
    const auto name = kVoices[cue.speaker].name;
    const auto* link = cue.other < kCount ? bonds.lookup(name, kVoices[cue.other].name) : nullptr;
    return phrase(name, cue.event, actors_[cue.speaker].turns[std::size_t(cue.event)]++, link);
}

Exchange Stories::show(std::uint32_t now, bool busy, const Bonds& bonds, bool strip) {
    if (!overhead || busy || !started_ || now - *started_ >= 3000) playing_ = {};
    if (pending_.speaker != kCount) {
        const auto& speaker = actors_[pending_.speaker];
        if (now - pending_.time > 4000 || !speaker.present || speaker.dead || speaker.id < 0) pending_ = {};
    }
    if (!overhead || busy) return {};
    // The caption strip samples the damage leader once a second.
    if (strip && (pending_.event == Reaction::taking || pending_.event == Reaction::losing)
        && now - pending_.time < 1000) return {};
    if (pending_.speaker != kCount && (!started_ || now - *started_ >= 20000)) {
        auto& hero = actors_[pending_.speaker];
        auto& last = hero.last[std::size_t(pending_.event)];
        if (hero.present && hero.id >= 0 && !hero.dead && (!last || now - *last >= 120000)) {
            playing_ = std::exchange(pending_, Cue{});
            last = started_ = now;
            live_text_ = tell(playing_, bonds);
            if (memory_.time == playing_.time && memory_.speaker == playing_.speaker) memory_ = {};
        }
    }
    if (playing_.speaker == kCount) return {};
    const auto& hero = actors_[playing_.speaker];
    if (!hero.present || hero.dead || hero.id < 0) {
        playing_ = {};
        return {};
    }
    return { hero.id, -1, live_text_, {} };
}

bool Stories::recall_party(std::span<const Speaker> speakers, const Bonds& bonds) {
    if (memory_.speaker == kCount) return false;
    const auto first = std::ranges::find(speakers, &kVoices[memory_.speaker], &Speaker::voice);
    if (first == speakers.end()) return false;
    const auto second = std::ranges::find_if(speakers, [&](const Speaker& person) {
        return person.id != first->id && (!addressed(memory_.event) || person.voice == &kVoices[memory_.other]);
    });
    if (second == speakers.end()) return false;
    town_text_ = tell(memory_, bonds);
    const auto& voice = *second->voice;
    if (addressed(memory_.event)) {
        // Both roles were recorded. Keep the two views in one stable buffer
        // until the next exchange, independent of any live overhead line.
        const Reaction answer = memory_.event == Reaction::saved ? Reaction::rescue
                              : memory_.event == Reaction::rescue ? Reaction::saved
                              : memory_.event == Reaction::taking ? Reaction::losing : Reaction::taking;
        const auto split = town_text_.size();
        town_text_ += tell({ answer, memory_.other, memory_.speaker, memory_.time }, bonds);
        const std::string_view words = town_text_;
        current_ = { first->id, second->id, words.substr(0, split), words.substr(split) };
    } else {
        const bool loot = memory_.event >= Reaction::unique && memory_.event <= Reaction::rune;
        const std::string_view reply = memory_.event == Reaction::boss ? voice.victory : loot ? voice.find : voice.danger;
        current_ = { first->id, second->id, town_text_, reply };
    }
    if (pending_.speaker == memory_.speaker && pending_.time == memory_.time) pending_ = {};
    memory_ = {};
    return true;
}

}  // namespace d2d::client::living
