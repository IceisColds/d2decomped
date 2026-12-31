// SPDX-License-Identifier: GPL-3.0-or-later
#include "autopilot/town_stories.hpp"

#include "autopilot/memories.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <span>
#include <string_view>

namespace d2d::client::living {
namespace {
struct Anecdotes {
    std::string_view name;
    std::string_view lines[std::size_t(MemoryKind::count)][3];
};

constexpr Anecdotes kAnecdotes[]{
    { "Galen", {
        { "I recall a fallen lord.", "I once faced a lord and prevailed.", "A victory worth honoring." },
        { "The Light once held me by a thread.", "I nearly fell, yet stood again.", "I'm grateful you still stand." },
        { "You raised me. I remember.", "I still owe you for that rescue.", "I'd never leave you fallen." },
        { "I recall a treasure in my care.", "I once found a gift for our cause.", "May it serve a worthy cause." },
        { "I recall a day of many losses.", "We fell too often that day.", "Honor those who fell." },
        { "Our bond was forged on the road.", "I recall when we grew closer.", "You have my shield." },
        { "I recall our old contest.", "Our rivalry keeps me vigilant.", "A fair contest makes us stronger." },
    } },
    { "Rurik", {
        { "Ha! I once took down a lord!", "That lord went down hard!", "Now that's a tale for the feast!" },
        { "I nearly died once. Nearly!", "Death tried me. I hit back!", "Ha! Too stubborn to die!" },
        { "You hauled me back into the fight!", "I remember you getting me up!", "Couldn't let you miss the fun!" },
        { "I once found a king's prize!", "Remembering my loot makes me grin.", "Bet it was worth a roar!" },
        { "What a beating we took that day.", "Even I remember those losses.", "Next time we hit harder." },
        { "You and I grew strong together!", "Our bond was hard won!", "Strong as iron, the two of us!" },
        { "Remember when we became rivals?", "I still laugh at our contests!", "Ha! One more round!" },
    } },
    { "Nox", {
        { "A lord died. I kept the memory.", "A fallen lord. Such lovely bones.", "Even lords make fine compost." },
        { "The worms nearly got me once.", "I postponed my burial that day.", "Death hates cancellations." },
        { "You spoiled my funeral once.", "I remember your timely exhumation.", "You looked too lively for burial." },
        { "I found a treasure worth haunting.", "I recall a rather fine relic.", "Something for the afterlife?" },
        { "I remember our busiest graveyard.", "We kept death busy that day.", "The graves had quite a harvest." },
        { "We grew close. How unsettling.", "I recall our bond taking root.", "Till death. Possibly longer." },
        { "Our rivalry outlived my patience.", "I recall our grim contest.", "I'll race you to the grave." },
    } },
    { "Kira", {
        { "I remember a lord going down.", "I can still picture that boss kill.", "I respect a clean finish." },
        { "I once came within a hair of death.", "I almost fell. I found my footing.", "A narrow gap is still a way out." },
        { "You got me up. I noticed.", "I remember who gave me a hand.", "I saw you needed cover." },
        { "I spotted a prize once. A good one.", "I remember that find in detail.", "You have a sharp eye." },
        { "I counted too many falls that day.", "I remember a day of heavy losses.", "A good reason to watch our flanks." },
        { "I know when our bond grew stronger.", "I recall learning to trust you.", "I trust you on my flank." },
        { "I recall when you became my rival.", "I've kept an eye on our rivalry.", "Let's see who hits the mark." },
    } },
    { "Rowan", {
        { "I recall a lord falling like ash.", "I remember felling a great blight.", "The wilds breathe easier for it." },
        { "I nearly withered once.", "I remember clinging to life.", "Even a frail root can hold." },
        { "You helped me rise again.", "I remember your hand in the dark.", "The pack guards its own." },
        { "I recall a gift along the trail.", "I once found a rare seed of power.", "The earth yields strange gifts." },
        { "I recall the pack's many losses.", "So many fell that bitter day.", "The forest grieves with us." },
        { "I recall our roots growing close.", "I recall our paths growing closer.", "Two roots hold better than one." },
        { "Our rivalry grew like wild thorns.", "I recall our old contest.", "Even wolves race for the lead." },
    } },
    { "Vex", {
        { "I once crossed a lord off my list.", "I remember that boss. Paid in full.", "Clean work. One less liability." },
        { "I once survived on a thin margin.", "I beat some awful odds that day.", "Good. Replacing you costs extra." },
        { "You saved me. Tab noted.", "I remember owing you my life.", "Lucky you. I waived the fee." },
        { "I remember a very tidy find.", "Once, the loot was worth the risk.", "Always nice when a risk pays." },
        { "Our worst day cost us dearly.", "I still count those losses.", "Expensive lesson. Learn it once." },
        { "I remember letting my guard down.", "We grew close. Against the odds.", "Don't make me regret it." },
        { "I remember our first real rivalry.", "I kept score when we became rivals.", "Good. I enjoy a moving target." },
    } },
    { "Ember", {
        { "I still picture that lord falling!", "I remember that boss victory!", "What power must that have taken?" },
        { "My spark nearly died that day.", "I remember how faint my flame got.", "A spark is enough to start again!" },
        { "You brought my spark back!", "I remember you rekindling me.", "I couldn't let that fire go out." },
        { "I still wonder about that treasure.", "I remember finding such a prize!", "What secrets did it hold?" },
        { "I remember too many sparks fading.", "We lost so much light that day.", "We need stronger wards." },
        { "I remember our bond igniting!", "Our bond grew like a flame.", "Let's keep it burning!" },
        { "I remember our rivalry sparking!", "I recall when we became rivals.", "A little heat is good for us!" },
    } },
    { "Lyra", {
        { "I remember a win over a lord.", "I can still see that boss fall.", "One more road opened." },
        { "I nearly fell once. I got back up.", "I recall how close I came to dying.", "I'm glad you pulled through." },
        { "You got me up. I haven't forgotten.", "I still remember you saving me.", "I'd do it again. Count on it." },
        { "I remember a find worth keeping.", "I once brought back quite a prize.", "Good eye. Every find helps." },
        { "I remember that day of losses.", "I still think of how often we fell.", "We can learn from that day." },
        { "I remember our bond growing.", "I recall when we grew closer.", "We can count on each other." },
        { "I recall how our rivalry began.", "I remember us becoming rivals.", "Let's keep it friendly." },
    } },
};

static_assert(std::size(kAnecdotes) == std::size(kVoices));
static_assert([] {
    for (std::size_t i = 0; i < std::size(kVoices); ++i)
        if (kAnecdotes[i].name != kVoices[i].name) return false;
    return true;
}());
}  // namespace

std::string_view Stories::memory_line(std::string_view name, MemoryKind kind, std::size_t part) {
    const auto found = std::ranges::find(kAnecdotes, name, &Anecdotes::name);
    if (found == std::end(kAnecdotes) || std::size_t(kind) >= std::size_t(MemoryKind::count) || part > 2) return {};
    return found->lines[std::size_t(kind)][part];
}

bool Stories::recall_old(Memories& book, std::span<const Speaker> speakers, bool idle) {
    std::array<std::string_view, kCount> names{};
    for (std::size_t i = 0; i < speakers.size(); ++i) names[i] = speakers[i].voice->name;
    const auto memory = book.talk(std::span(names).first(speakers.size()), Memories::today(), idle);
    if (memory.kind == MemoryKind::count) return false;
    const auto name = [](const Speaker& person) { return person.voice->name; };
    const auto first = std::ranges::find(speakers, memory.speaker, name);
    const auto second = std::ranges::find(speakers, memory.listener, name);
    if (first == speakers.end() || second == speakers.end() || first->id == second->id) return false;
    const auto opening = memory_line(memory.speaker, memory.kind, memory.turn);
    const bool personal = memory.kind == MemoryKind::rescue || memory.kind == MemoryKind::friendship
                       || memory.kind == MemoryKind::rivalry;
    town_text_.clear();
    if (personal && memory.listener.size() + 2 + opening.size() <= 36) {
        town_text_ = memory.listener;
        town_text_ += "! ";
    }
    town_text_ += opening;
    current_ = { first->id, second->id, town_text_, memory_line(memory.listener, memory.kind, 2) };
    return true;
}
}  // namespace d2d::client::living
