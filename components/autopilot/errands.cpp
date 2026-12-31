// SPDX-License-Identifier: GPL-3.0-or-later
#include "errands.hpp"

#include "autopilot.hpp"
#include "route.hpp"

#include <level.hpp>
#include <level_ids.hpp>
#include <monster_ids.hpp>
#include <object_ids.hpp>
#include <quests.hpp>
#include <quests_act3.hpp>
#include <quests_act4.hpp>
#include <quests_act5.hpp>

#include <algorithm>
#include <array>
#include <optional>

namespace d2d::autopilot {

namespace {

using d2d::game::World;
using Kind = Errand::Kind;
namespace ids = d2d::rules::level_ids;
namespace who = d2d::rules::monster_ids;
namespace operate_fn = d2d::rules::operate_fn;
namespace rules = d2d::rules;

// Builds the act's errands in order and keeps the first one left to do.
class Story {
public:
    Story(const World& world, const std::function<bool(const Errand&)>& skip)
        : world_(world), skip_(skip), bits_(world.lead().character.header.quests[std::size_t(std::clamp(world.lead().character.header.active_difficulty(), 0, 2))]),
          difficulty_(std::clamp(world.lead().character.header.active_difficulty(), 0, 2)), level_(int(world.lead().character.stats.get(d2d::d2s::kLevel))) {}

    [[nodiscard]] Errand next(int act) {
        // A completed save may reopen in an earlier town. No need to ride each caravan again.
        if (world_.lead().character.expansion && done(rules::EveQuest::kQuest)) {
            if (difficulty_ < 2) return { .kind = Kind::next_difficulty, .label = "The next difficulty" };
            return { .kind = Kind::finished, .label = "Story done" };
        }
        assemble();
        switch (act) {
        case 0: act1(); break;
        case 1: act2(); break;
        case 2: act3(); break;
        case 3: act4(); break;
        default: act5(); break;
        }
        return found_.value_or(Errand{ .kind = Kind::finished, .label = "Story done" });
    }

    void diablo() {
        seals();
        add({ .kind = Kind::kill, .label = "Diablo", .quest = rules::TerrorQuest::kQuest, .level = ids::kChaosSanctuary, .object = rules::TerrorQuest::kStartPoint,
              .monster = rules::TerrorQuest::kDiablo });
    }
    void baal() {
        if (!world_.eve.baal_in && !(world_.level && world_.level->id == rules::EveQuest::kChamber))
            add({ .kind = Kind::kill, .label = "The Throne of Destruction", .quest = rules::EveQuest::kQuest, .level = ids::kThroneOfDestruction, .monster = rules::EveQuest::kBaalThrone });
        add({ .kind = Kind::kill, .label = "Baal", .quest = rules::EveQuest::kQuest, .level = rules::EveQuest::kChamber, .monster = rules::EveQuest::kBaal });
    }
    [[nodiscard]] Errand first() const { return found_.value_or(Errand{}); }

private:
    [[nodiscard]] bool bit(int quest, int flag) const { return rules::quest::bit(bits_, quest, flag); }
    [[nodiscard]] bool done(int quest) const { return bit(quest, 0); }
    [[nodiscard]] bool has(std::string_view code) const { return carries(world_, code); }
    [[nodiscard]] bool due(int character_level) const { return level_ >= character_level; }

    // A hero alone in Hell does none of the quests nobody needs there: a skill point or a guard is little at level 75.
    // Radament cost a Sorceress a quarter of her time, Blood Raven an Amazon a third, Izual up to 90 minutes a game. In
    // 18 pairs of games (2026-12-28) those who passed these three by got further in 13 and less far in none; passing the
    // other four by too, an Amazon and a Barbarian got further than that in 5 pairs of 6. What's won already is fetched. Not the Hellforge: its runes are worth the walk.
    [[nodiscard]] bool passes_by(int quest) const { return difficulty_ == 2 && world_.players.size() < 2 && !bit(quest, 1); }

    void add(const Errand& errand) {
        if (found_ || (errand.optional && skip_(errand))) return;
        found_ = errand;
    }
    void talk(std::string_view label, int quest, int level, int npc, bool optional = false) {
        add({ .kind = Kind::talk, .label = label, .quest = quest, .level = level, .npc = npc, .optional = optional });
    }
    [[nodiscard]] bool lies(std::string_view code, int level) const {
        return world_.level && world_.level->id == level && std::ranges::any_of(world_.loot.ground, [&](const auto& lying) { return lying.item.code == code; });
    }
    // What a chest or a boss gave lies on the floor: pick it up, else make it drop.
    void bring(std::string_view label, int quest, int level, int object, int operate, std::string_view code, bool optional = false) {
        if (lies(code, level))
            add({ .kind = Kind::pick, .label = label, .quest = quest, .level = level, .code = code, .optional = optional });
        else add({ .kind = Kind::operate, .label = label, .quest = quest, .level = level, .object = object, .operate = operate, .code = code, .optional = optional });
    }
    // Enough levels for the act's boss: it isn't a race.
    void ready(int act) {
        const int wanted = readiness_level(difficulty_, act, world_.players.size() < 2);
        if (!due(wanted)) add({ .kind = Kind::level_up, .label = "Level up", .level = 0, .count = wanted });
    }

    void act1() {
        const int town = ids::kRogueEncampment;
        if (!done(rules::DenQuest::kQuest) && !passes_by(rules::DenQuest::kQuest)) {
            const bool cleared = bit(rules::DenQuest::kQuest, 1);
            const bool given = cleared || bit(rules::DenQuest::kQuest, 2) || bit(rules::DenQuest::kQuest, 3) || bit(rules::DenQuest::kQuest, 4);
            if (!given || cleared) talk("Den of Evil: Akara", rules::DenQuest::kQuest, town, who::kAkara, true);
            else add({ .kind = Kind::clear, .label = "Den of Evil", .quest = rules::DenQuest::kQuest, .level = ids::kDenOfEvil, .optional = true });
        }
        if (!done(rules::BurialQuest::kQuest) && !passes_by(rules::BurialQuest::kQuest) && (due(6) || bit(rules::BurialQuest::kQuest, 1))) {
            const bool dead = bit(rules::BurialQuest::kQuest, 1);
            const bool given = dead || bit(rules::BurialQuest::kQuest, 2) || bit(rules::BurialQuest::kQuest, 3) || bit(rules::BurialQuest::kQuest, 4);
            if (!given || dead) talk("Burial Grounds: Kashya", rules::BurialQuest::kQuest, town, who::kKashya, true);
            else add({ .kind = Kind::kill, .label = "Blood Raven", .quest = rules::BurialQuest::kQuest, .level = ids::kBurialGrounds, .monster = who::kBloodRaven, .optional = true });
        }
        cain();
        // Alone: runes for a Stealth or a Steel, and levels he'd need for Andariel anyway. A party fetches them later (Brain::rune_run).
        constexpr int kCountessLevel = 10;
        if (world_.players.size() < 2 && !done(rules::TowerQuest::kQuest) && !passes_by(rules::TowerQuest::kQuest) && due(kCountessLevel)) {
            auto countess = farm_errand(world_, "countess", {}, {});
            countess.quest = rules::TowerQuest::kQuest;
            countess.optional = true;
            if (countess.kind == Kind::kill) add(countess);
        }
        if (!done(rules::AndyQuest::kQuest) && !bit(rules::AndyQuest::kQuest, 1)) {
            ready(0);
            add({ .kind = Kind::kill, .label = "Andariel", .quest = rules::AndyQuest::kQuest, .level = ids::kCatacombsLevel4, .monster = who::kAndariel });
        }
        if (!done(rules::AndyQuest::kQuest)) talk("Andariel: Warriv", rules::AndyQuest::kQuest, town, who::kWarriv);
        add({ .kind = Kind::caravan, .label = "East to Lut Gholein", .level = town, .npc = who::kWarriv });
    }

    // The scroll, the stones, the cage.
    void cain() {
        const int quest = rules::CainQuest::kQuest, town = ids::kRogueEncampment;
        // Freed, he walks to a portal of his own, and only once he's through is he in the camp.
        if (world_.level && world_.level->id == ids::kTristram && world_.cain_walk.npc >= 0)
            add({ .kind = Kind::wait, .label = "Cain's way home", .quest = quest, .level = ids::kTristram, .object = rules::object_ids::kGibbet, .optional = true });
        if (done(quest) || bit(quest, 14) || !due(8) || world_.cain.state == 7 || passes_by(quest)) return;
        if (bit(quest, 1)) { talk("Cain: Akara", quest, town, who::kAkara, true); return; }
        if (has("bks")) { talk("Scroll of Inifuss: Akara", quest, town, who::kAkara, true); return; }
        const auto& stones = world_.cain;
        if (world_.portal[2].level) {
            add({ .kind = Kind::operate, .label = "Cain's cage", .quest = quest, .level = ids::kTristram, .object = rules::object_ids::kGibbet, .optional = true });
            return;
        }
        // The last stone takes the scroll, and the way opens a little later: without it they set off for the tree again.
        if (has("bkd") || stones.stones_done) {
            // The stone the order names next; the first touch draws the order.
            const int stone = stones.ordered && stones.touched < int(stones.order.size()) ? stones.order[std::size_t(stones.touched)] : rules::object_ids::kStoneAlpha;
            add({ .kind = stones.stones_done ? Kind::wait : Kind::operate, .label = "Cairn Stones", .quest = quest, .level = ids::kStonyField, .object = stone, .optional = true });
            return;
        }
        if (!bit(quest, 2) && !bit(quest, 3)) { talk("Cain: Akara", quest, town, who::kAkara, true); return; }
        bring("Tree of Inifuss", quest, ids::kDarkWood, 30, operate_fn::kInifussTree, "bks", true);
    }

    void act2() {
        const int town = ids::kLutGholein;
        if (!done(rules::ActTwoOpening::kQuest)) talk("Jerhyn", rules::ActTwoOpening::kQuest, town, who::kJerhyn, true);
        if (!done(rules::RadamentQuest::kQuest) && !passes_by(rules::RadamentQuest::kQuest)) {
            const int quest = rules::RadamentQuest::kQuest;
            if (has("ass")) add({ .kind = Kind::use, .label = "Book of Skill", .quest = quest, .code = "ass", .optional = true });
            if (bit(quest, 1)) {
                if (world_.level && world_.level->id == ids::kSewersLevel3 && std::ranges::any_of(world_.loot.ground, [](const auto& lying) { return lying.item.code == "ass"; }))
                    add({ .kind = Kind::pick, .label = "Book of Skill", .quest = quest, .level = ids::kSewersLevel3, .code = "ass", .optional = true });
                talk("Radament: Atma", quest, town, who::kAtma, true);
            } else if (bit(quest, 2) || bit(quest, 3) || bit(quest, 4))
                add({ .kind = Kind::kill, .label = "Radament", .quest = quest, .level = ids::kSewersLevel3, .monster = who::kRadament, .optional = true });
            else talk("Radament: Atma", quest, town, who::kAtma, true);
        }
        if (has("ass")) add({ .kind = Kind::use, .label = "Book of Skill", .code = "ass", .optional = true });
        staff();
        const int tombs = rules::SevenTombsQuest::kQuest;
        const bool staff_in = done(rules::HoradricStaffQuest::kQuest) || world_.tombs.staff_placed || world_.tombs.lair_open;
        if (!done(tombs)) {
            // The staff placed in an earlier game too: its tomb opens again by itself, but not the way there.
            const bool to_duriel = world_.tombs.state < 3 && !bit(tombs, 3) && world_.portal[6].level == nullptr;
            if (!staff_in || to_duriel) sanctuary();
            if (!staff_in) add({ .kind = Kind::orifice, .label = "The Horadric Staff's orifice", .quest = tombs, .level = world_.tombs.true_tomb, .object = 152, .operate = operate_fn::kOrifice, .code = "hst" });
            if (world_.tombs.state < 3 && !bit(tombs, 3)) {
                ready(1);
                if (world_.portal[6].level == nullptr && world_.level && world_.level->id != ids::kDurielsLair)
                    add({ .kind = Kind::wait, .label = "The way down to Duriel", .quest = tombs, .level = world_.tombs.true_tomb, .object = 152, .operate = operate_fn::kOrifice });
                add({ .kind = Kind::kill, .label = "Duriel", .quest = tombs, .level = ids::kDurielsLair, .monster = who::kDuriel });
            }
            if (!bit(tombs, 3) && world_.tombs.state == 3) talk("Duriel: Tyrael", tombs, ids::kDurielsLair, who::kTyrael);
            if (!bit(tombs, 4)) talk("Duriel: Jerhyn", tombs, town, who::kJerhyn);
            talk("Duriel: Meshif", tombs, town, who::kMeshif);
        }
        add({ .kind = Kind::caravan, .label = "Sail to Kurast", .level = town, .npc = who::kMeshif });
    }

    // With every part in hand it's made at once, whatever else the act still has to do.
    void assemble() {
        if (!has("box")) return;
        if (!done(rules::HoradricStaffQuest::kQuest) && has("msf") && has("vip") && !has("hst")) add({ .kind = Kind::cube, .label = "Horadric Staff", .quest = rules::HoradricStaffQuest::kQuest, .code = "hst" });
        if (!done(rules::BlackenedTempleQuest::kQuest) && has("qf1") && has("qey") && has("qbr") && has("qhr") && !has("qf2")) add({ .kind = Kind::cube, .label = "Khalim's Will", .quest = rules::KhalimQuest::kQuest, .code = "qf2" });
    }

    // The Cube, the shaft, the amulet: the Horadric Staff.
    void staff() {
        const int quest = rules::HoradricStaffQuest::kQuest;
        if (done(quest) || world_.tombs.staff_placed || world_.tombs.lair_open || has("hst")) return;
        if (!has("box")) bring("Horadric Cube", quest, ids::kHallsOfTheDeadLevel3, 354, operate_fn::kCubeChest, "box");
        if (!has("msf")) bring("Staff of Kings", quest, ids::kMaggotLairLevel3, 356, operate_fn::kShaftChest, "msf");
        if (!has("vip")) bring("Viper Amulet", quest, ids::kClawViperTempleLevel2, rules::TaintedSunQuest::kAltar, operate_fn::kSunAltar, "vip");
        add({ .kind = Kind::cube, .label = "Horadric Staff", .quest = quest, .code = "hst" });
    }

    // Drognan, Jerhyn, the palace, the Summoner, the journal.
    void sanctuary() {
        const int quest = rules::ArcaneQuest::kQuest, town = ids::kLutGholein;
        // The journal opens the way to the Canyon anew in every game, till its waypoint's lit.
        const int here = world_.level ? world_.level->id : 0;
        const bool beyond = here == ids::kCanyonOfTheMagi || (here >= 66 && here <= ids::kDurielsLair);
        if (beyond || world_.portal[4].level || waypoint_lit(world_, ids::kCanyonOfTheMagi)) return;
        const bool in_palace = world_.level && world_.level->id >= ids::kHaremLevel1 && world_.level->id <= ids::kPalaceCellarLevel3;
        const bool in_sanctuary = world_.level && world_.level->id == ids::kArcaneSanctuary;
        if (!in_palace && !in_sanctuary && !done(quest) && !waypoint_lit(world_, ids::kArcaneSanctuary)) {
            if (world_.arcane.state < 2) talk("Arcane Sanctuary: Drognan", quest, town, who::kDrognan);
            if (world_.arcane.state < 3) talk("Arcane Sanctuary: Jerhyn", quest, town, who::kJerhyn);
        }
        if (world_.summoner.state < 2 && !bit(rules::SummonerQuest::kQuest, 1) && !done(rules::SummonerQuest::kQuest))
            add({ .kind = Kind::kill, .label = "The Summoner", .quest = rules::SummonerQuest::kQuest, .level = ids::kArcaneSanctuary, .monster = who::kSummoner });
        add({ .kind = Kind::operate, .label = "Horazon's Journal", .quest = quest, .level = ids::kArcaneSanctuary, .object = 357, .operate = operate_fn::kJournal });
    }

    void act3() {
        const int town = ids::kKurastDocks;
        const int lam = rules::LamEsenQuest::kQuest;
        if (has("xyz")) add({ .kind = Kind::use, .label = "Potion of Life", .code = "xyz", .optional = true });
        bird();
        if (!done(lam) && (has("bbb") || !passes_by(lam)) && due(difficulty_ == 0 ? 22 : 0) && waypoint_lit(world_, 80)) {
            if (has("bbb")) talk("Lam Esen's Tome: Alkor", lam, town, who::kAlkor, true);
            else bring("Lam Esen's Tome", lam, 94, 193, operate_fn::kLamTome, "bbb", true);
        }
        const int temple = rules::BlackenedTempleQuest::kQuest, guardian = rules::GuardianQuest::kQuest;
        const bool mephisto_dead = world_.guardian.dead || done(guardian) || bit(guardian, 11);
        if (!mephisto_dead) {
            if (!done(temple) && !world_.temple.orb_broken) khalim();
            ready(2);
            add({ .kind = Kind::kill, .label = "Mephisto", .quest = guardian, .level = 102, .monster = who::kMephisto });
        }
        add({ .kind = Kind::reach, .label = "Through the hellgate", .quest = guardian, .level = ids::kPandemoniumFortress });
    }

    void bird() {
        const int quest = rules::GoldenBirdQuest::kQuest, town = ids::kKurastDocks;
        if (done(quest)) return;
        if (has("j34")) talk(bit(quest, 2) ? "Jade Figurine: Meshif" : "Jade Figurine: Cain", quest, town, bit(quest, 2) ? who::kMeshifAct3 : who::kCainAct3, true);
        if (has("g34")) talk(bit(quest, 4) ? "Golden Bird: Alkor" : "Golden Bird: Cain", quest, town, bit(quest, 4) ? who::kAlkor : who::kCainAct3, true);
        if (bit(quest, 1)) talk("Golden Bird: Alkor", quest, town, who::kAlkor, true);
    }

    // The eye, the brain, the heart and the flail: the Compelling Orb.
    void khalim() {
        const int quest = rules::KhalimQuest::kQuest;
        if (!has("qf2")) {
            if (!has("qey")) bring("Khalim's Eye", quest, 85, 407, operate_fn::kKhalimEye, "qey");
            if (!has("qbr")) bring("Khalim's Brain", quest, 91, 406, operate_fn::kKhalimBrain, "qbr");
            if (!has("qhr")) {
                const bool below = world_.level && world_.level->id == 93;
                if (!below && !world_.khalim.stairs_open)
                    add({ .kind = Kind::operate, .label = "The sewers' lever", .quest = quest, .level = ids::kKurastSewersLevel1, .object = 367, .operate = operate_fn::kSewerLever });
                bring("Khalim's Heart", quest, 93, 405, operate_fn::kKhalimHeart, "qhr");
            }
            if (!has("qf1")) {
                if (world_.level && world_.level->id == ids::kTravincal && std::ranges::any_of(world_.loot.ground, [](const auto& lying) { return lying.item.code == "qf1"; }))
                    add({ .kind = Kind::pick, .label = "Khalim's Flail", .quest = quest, .level = ids::kTravincal, .code = "qf1" });
                add({ .kind = Kind::kill, .label = "The High Council", .quest = rules::BlackenedTempleQuest::kQuest, .level = ids::kTravincal, .monster = kSuperUnique + rules::BlackenedTempleQuest::kCouncil[0] });
            }
            if (!has("box")) bring("Horadric Cube", quest, ids::kHallsOfTheDeadLevel3, 354, operate_fn::kCubeChest, "box");
            add({ .kind = Kind::cube, .label = "Khalim's Will", .quest = quest, .code = "qf2" });
        }
        add({ .kind = Kind::orb, .label = "The Compelling Orb", .quest = rules::BlackenedTempleQuest::kQuest, .level = ids::kTravincal, .object = 404, .operate = operate_fn::kCompellingOrb, .code = "qf2" });
    }

    void act4() {
        const int town = ids::kPandemoniumFortress;
        const int izual = rules::IzualQuest::kQuest, terror = rules::TerrorQuest::kQuest, forge = rules::HellforgeQuest::kQuest;
        const bool expansion = world_.lead().character.header.expansion();
        if (!done(rules::Act4Opening::kQuest)) talk("Tyrael", rules::Act4Opening::kQuest, town, rules::Act4Opening::kTyrael, true);
        if (!done(izual) && !passes_by(izual)) {
            if (bit(izual, 1)) {
                if (!bit(izual, 5) && world_.level && world_.level->id == ids::kPlainsOfDespair) talk("Izual's ghost", izual, ids::kPlainsOfDespair, rules::IzualQuest::kGhost, true);
                talk("Izual: Tyrael", izual, town, rules::Act4Opening::kTyrael, true);
            } else if (!bit(izual, 2) && !bit(izual, 3) && !bit(izual, 4)) talk("Izual: Tyrael", izual, town, rules::Act4Opening::kTyrael, true);
            else add({ .kind = Kind::kill, .label = "Izual", .quest = izual, .level = ids::kPlainsOfDespair, .monster = rules::IzualQuest::kIzual, .optional = true });
        }
        if (!done(forge)) {
            if (bit(forge, 1)) talk("Hellforge: Cain", forge, town, rules::HellforgeQuest::kCain, true);
            else if (!has("mss") && world_.hellforge.forge_mode == 0) talk("Hellforge: Cain", forge, town, rules::HellforgeQuest::kCain, true);
            else add({ .kind = Kind::forge, .label = "The Hellforge", .quest = forge, .level = ids::kRiverOfFlame, .object = 376, .operate = operate_fn::kHellforge,
                       .monster = rules::HellforgeQuest::kHephasto, .code = "hfh", .optional = true });
        }
        const bool dead = done(terror) || world_.terror.dead;
        if (!dead) {
            ready(3);
            diablo();
        }
        if (!expansion) { add({ .kind = Kind::next_difficulty, .label = "The next difficulty" }); return; }
        if (!world_.level || world_.level->id != town || std::ranges::find(world_.level->npcs, operate_fn::kLastPortal, &d2d::game::Npc::operate_fn) == world_.level->npcs.end())
            talk("Diablo: Tyrael", terror, town, rules::TerrorQuest::kTyrael);
        add({ .kind = Kind::operate, .label = "Tyrael's portal to Harrogath", .quest = terror, .level = town, .object = rules::object_ids::kLastPortal, .operate = operate_fn::kLastPortal });
    }

    void seals() {
        // objects 392..396: the Infector's two, De Seis', the Vizier's two.
        static constexpr std::array<int, 5> kSeals{ 392, 393, 394, 395, 396 };
        if (!world_.level || world_.level->id != ids::kChaosSanctuary) {
            if (!world_.terror.released) add({ .kind = Kind::reach, .label = "Chaos Sanctuary", .quest = rules::TerrorQuest::kQuest, .level = ids::kChaosSanctuary });
            return;
        }
        for (std::size_t seal = 0; seal < kSeals.size(); ++seal)
            if (!world_.terror.seals[seal])
                add({ .kind = Kind::operate, .label = "Diablo's seals", .quest = rules::TerrorQuest::kQuest, .level = ids::kChaosSanctuary, .object = kSeals[seal] });
        if (world_.terror.released) return;
        // One in sight is gone for by name: the fighter leaves alone for minutes what it lost sight of, and a
        // party walked round a Grand Vizier healed to full till a new game shut the seals again.
        for (const int guardian : rules::TerrorQuest::kSealBosses)
            if (std::ranges::any_of(world_.fight.monsters, [&](const d2d::game::Monster& monster) { return monster.alive() && monster.super == guardian; }))
                add({ .kind = Kind::kill, .label = "The seals' guardians", .quest = rules::TerrorQuest::kQuest, .level = ids::kChaosSanctuary, .monster = kSuperUnique + guardian });
        if (world_.terror.bosses_dead < 3)
            add({ .kind = Kind::clear, .label = "The seals' guardians", .quest = rules::TerrorQuest::kQuest, .level = ids::kChaosSanctuary });
    }

    void act5() {
        const int town = ids::kHarrogath;
        const int siege = rules::SiegeQuest::kQuest, rescue = rules::RescueQuest::kQuest, prison = rules::PrisonQuest::kQuest;
        const int betrayal = rules::BetrayalQuest::kQuest, rite = rules::RiteQuest::kQuest, eve = rules::EveQuest::kQuest;
        if (has("tr2")) add({ .kind = Kind::use, .label = "Scroll of Resistance", .code = "tr2", .optional = true });
        else if (lies("tr2", town) && bit(prison, 8) && !bit(prison, 7))                 // hers, not yet read: fallen from full bags
            add({ .kind = Kind::pick, .label = "Scroll of Resistance", .quest = prison, .level = town, .code = "tr2", .optional = true });
        // a5q1 -> a5q2 -> a5q3 -> a5q4 -> a5q5: the Rite stays shut till Rescue is
        // rewarded, Prison is thawed, and Nihlathak is dead (World::act5_chain).
        if (!done(siege) && !bit(siege, 5)) {
            if (bit(siege, 1)) talk("Shenk: Larzuk", siege, town, rules::SiegeQuest::kLarzuk);
            else if (!bit(siege, 2) && !bit(siege, 3) && !bit(siege, 4)) {
                if (world_.siege.state == 0) talk("Malah", siege, town, rules::Act5Opening::kMalah);
                talk("Shenk: Larzuk", siege, town, rules::SiegeQuest::kLarzuk);
            } else add({ .kind = Kind::kill, .label = "Shenk", .quest = siege, .level = ids::kBloodyFoothills, .monster = kSuperUnique + rules::SiegeQuest::kShenk });
        }
        if (!done(rescue)) {
            if (bit(rescue, 1)) talk("Rescue: Qual-Kehk", rescue, town, rules::RescueQuest::kQualKehk);
            else {
                if (!bit(rescue, 2) && !bit(rescue, 3) && world_.rescue.state < 2)
                    talk("Rescue: Qual-Kehk", rescue, town, rules::RescueQuest::kQualKehk);
                const int here = world_.level ? world_.level->id : 0;
                const bool door_here = world_.game_data && std::ranges::any_of(world_.fight.monsters, [&](const d2d::game::Monster& monster) {
                    return monster.alive() && monster.type >= 0 && std::size_t(monster.type) < world_.game_data->monsters.types.size()
                        && world_.game_data->monsters.types[std::size_t(monster.type)].base == rules::RescueQuest::kDoor;
                });
                if (door_here)
                    add({ .kind = Kind::kill, .label = "Prison doors", .quest = rescue, .level = here, .monster = rules::RescueQuest::kDoor });
                else if (here == ids::kFrigidHighlands || here == ids::kArreatPlateau) {
                    add({ .kind = Kind::clear, .label = here == ids::kFrigidHighlands ? "Frigid Highlands cages" : "Arreat Plateau cages", .quest = rescue, .level = here });
                    add({ .kind = Kind::clear, .label = here == ids::kFrigidHighlands ? "Arreat Plateau cages" : "Frigid Highlands cages", .quest = rescue,
                          .level = here == ids::kFrigidHighlands ? ids::kArreatPlateau : ids::kFrigidHighlands });
                } else {
                    add({ .kind = Kind::clear, .label = "Frigid Highlands cages", .quest = rescue, .level = ids::kFrigidHighlands });
                    add({ .kind = Kind::clear, .label = "Arreat Plateau cages", .quest = rescue, .level = ids::kArreatPlateau });
                }
            }
        }
        // After a restart, join leaves prison.state at 0 even when bit 0 is
        // already set (the thaw cleared bit 1). Trust the saved bits.
        if (!done(prison) && !bit(prison, 1) && world_.prison.state < 5) {
            if (has(rules::PrisonQuest::kPotionCode))
                add({ .kind = Kind::operate, .label = "Frozen Anya", .quest = prison, .level = ids::kFrozenRiver, .object = rules::PrisonQuest::kFana, .operate = operate_fn::kFrozenAnya });
            else if (world_.prison.state < 4) {
                if (!bit(prison, 2) && !bit(prison, 3)) talk("Anya: Malah", prison, town, rules::PrisonQuest::kMalah);
                add({ .kind = Kind::operate, .label = "Frozen Anya", .quest = prison, .level = ids::kFrozenRiver, .object = rules::PrisonQuest::kFana, .operate = operate_fn::kFrozenAnya });
            } else if (lies(rules::PrisonQuest::kPotionCode, town))     // full bags: it fell at the leader's feet, and she gives one a game
                add({ .kind = Kind::pick, .label = "Thawing potion", .quest = prison, .level = town, .code = rules::PrisonQuest::kPotionCode });
            else talk("Thawing potion: Malah", prison, town, rules::PrisonQuest::kMalah);
        } else if (!done(prison)) {
            talk(bit(prison, 8) ? "Anya" : "Anya: Malah", prison, town, bit(prison, 8) ? rules::PrisonQuest::kAnya : rules::PrisonQuest::kMalah, true);
        }
        const bool nihlathak_dead = world_.betrayal.state >= 4 || bit(betrayal, 1) || bit(betrayal, 13) || done(betrayal);
        // The altar answers with him alive too (RiteQuest::altar). From Nightmare on he's passed by: a Paladin alone spent
        // 50 to 100 minutes and all his gold on him in each of three games, and a party five minutes or more.
        const bool passed_by = difficulty_ > 0;
        if ((bit(prison, 0) || bit(prison, 1)) && !nihlathak_dead && !passed_by) {
            const int here = world_.level ? world_.level->id : 0;
            const bool in_halls = here >= ids::kNihlathaksTemple && here <= ids::kHallsOfVaught;
            if (!in_halls && !world_.portal[World::kTemplePortal].level)
                talk("Betrayal: Anya", betrayal, town, rules::BetrayalQuest::kAnya);
            add({ .kind = Kind::kill, .label = "Nihlathak", .quest = betrayal, .level = ids::kHallsOfVaught,
                  .monster = kSuperUnique + rules::PrisonQuest::kNihlathakBoss });
        } else if (bit(betrayal, 1) && !bit(betrayal, 4) && !done(betrayal)) {
            talk("Anya's reward", betrayal, town, rules::BetrayalQuest::kAnya, true);
        }
        const bool baal_dead = done(eve);
        if (!baal_dead) {
            if (!done(rite)) {
                if (world_.rite.state >= 1 || nihlathak_dead || passed_by) {
                    static constexpr std::array<int, 3> kRiteLevel{ 20, 40, 60 };   // quests_act5.hpp RiteQuest
                    if (!due(kRiteLevel[std::size_t(difficulty_)])) add({ .kind = Kind::level_up, .label = "Level up", .count = kRiteLevel[std::size_t(difficulty_)] });
                    if (!bit(rite, 2) && !bit(rite, 3) && world_.rite.state < 2 && (nihlathak_dead || world_.rite.state == 1)) talk("Rite of Passage: Qual-Kehk", rite, town, rules::RiteQuest::kQualKehk);
                    if (world_.rite.altar_mode == 0 && !world_.rite.fighting)
                        add({ .kind = Kind::operate, .label = "The Ancients' altar", .quest = rite, .level = ids::kArreatSummit, .object = rules::RiteQuest::kAltar, .operate = operate_fn::kAncientsAltar });
                    add({ .kind = Kind::kill, .label = "The Ancients", .quest = rite, .level = ids::kArreatSummit, .object = rules::RiteQuest::kAltar, .operate = operate_fn::kAncientsAltar, .monster = rules::RiteQuest::kAncients[0] });
                }
            } else {
                ready(4);
                baal();
            }
        }
        if (baal_dead && difficulty_ < 2) add({ .kind = Kind::next_difficulty, .label = "The next difficulty" });
    }

    const World& world_;
    const std::function<bool(const Errand&)>& skip_;
    const rules::QuestBits& bits_;
    int difficulty_ = 0, level_ = 1;
    std::optional<Errand> found_;
};

// Levels to gain experience on, in the order they get harder, and the
// character level each starts to suit in each difficulty.
// Normal's two levels sooner than at first: over nine games of single heroes level 12 came at 76 minutes, not 91, and
// Act 2 at 95, not 115 (2026-12-25), though they fled more, 58 times to 37. Below that the monsters give too little.
struct GrindSpot { int level; std::array<int, 3> from; };
constexpr GrindSpot kGrind[] = {
    { ids::kBloodMoor, { 1, 34, 62 } }, { ids::kColdPlains, { 3, 35, 63 } }, { ids::kBurialGrounds, { 5, 36, 63 } }, { ids::kStonyField, { 5, 37, 64 } },
    { ids::kUndergroundPassageLevel1, { 5, 37, 64 } }, { ids::kDarkWood, { 6, 38, 65 } }, { ids::kBlackMarsh, { 7, 38, 65 } }, { ids::kTamoeHighland, { 8, 39, 66 } },
    { ids::kOuterCloister, { 9, 39, 66 } }, { ids::kBarracks, { 9, 40, 67 } }, { ids::kJailLevel1, { 10, 40, 67 } }, { ids::kJailLevel2, { 10, 41, 68 } },
    { ids::kCatacombsLevel1, { 11, 41, 68 } }, { ids::kCatacombsLevel2, { 12, 42, 69 } },
    { ids::kRockyWaste, { 12, 42, 69 } }, { 42, { 13, 43, 70 } }, { 43, { 14, 44, 70 } }, { ids::kLostCity, { 15, 45, 71 } }, { ids::kValleyOfSnakes, { 15, 45, 71 } },
    { ids::kClawViperTempleLevel1, { 16, 46, 72 } }, { ids::kAncientTunnels, { 16, 46, 72 } }, { ids::kCanyonOfTheMagi, { 16, 47, 73 } },
    { 76, { 18, 48, 73 } }, { 77, { 19, 49, 74 } }, { 78, { 19, 49, 74 } }, { 79, { 20, 50, 75 } }, { 80, { 20, 50, 75 } }, { 81, { 20, 51, 76 } }, { ids::kTravincal, { 21, 52, 77 } },
    { 100, { 21, 53, 77 } }, { 101, { 22, 54, 78 } },
    { 104, { 22, 54, 78 } }, { ids::kPlainsOfDespair, { 23, 55, 79 } }, { 106, { 24, 56, 80 } }, { ids::kRiverOfFlame, { 25, 57, 81 } },
    { ids::kBloodyFoothills, { 25, 57, 81 } }, { ids::kFrigidHighlands, { 26, 58, 82 } }, { 112, { 27, 59, 82 } }, { 113, { 27, 59, 82 } }, { 115, { 28, 60, 83 } },
    { 117, { 28, 60, 83 } }, { 118, { 29, 61, 84 } }, { 128, { 30, 62, 85 } }, { 129, { 31, 63, 85 } }, { 130, { 32, 64, 86 } },
};

}  // namespace

bool carries(const World& world, std::string_view code) {
    const auto& lead = world.lead();
    return std::ranges::contains(lead.character.items, code, &d2d::d2s::Item::code) || (lead.held && lead.held->code == code);
}

Errand next_errand(const World& world, const std::function<bool(const Errand&)>& skip) {
    if (!world.level) return {};
    return Story(world, skip).next(story_act(world));
}

int story_act(const World& world) {
    int act = world.level ? ids::act_of(world.level->id) : 0;
    for (int later = act + 1; later < int(ids::kActTowns.size()); ++later)
        if (waypoint_lit(world, ids::kActTowns[std::size_t(later)])) act = later;      // lit on arrival
    return act;
}

namespace {

bool never(const Errand& errand) {
    static_cast<void>(errand);
    return false;
}

}  // namespace

Errand diablo_errand(const World& world) {
    const std::function<bool(const Errand&)> skip = never;
    Story story(world, skip);
    story.diablo();
    return story.first();
}

Errand baal_errand(const World& world) {
    const std::function<bool(const Errand&)> skip = never;
    Story story(world, skip);
    story.baal();
    return story.first();
}

// The Rite's own `fighting` stays set once they're dead (RiteQuest::stairs_pass): with that alone nobody went for potions
// from there to Baal. The Summit has no portal home even then.
bool no_way_home(const World& world) {
    return world.rite.fighting && (!world.rite.done || (world.level && world.level->id == ids::kArreatSummit));
}

// The door opens once the Ancients are beaten. A Paladin sent into the Keep to train for them went to the Summit's
// shut door for the better part of an hour, one new game after another.
bool keep_shut(const World& world, int level) {
    if (level < ids::kWorldstoneKeepLevel1 || level > ids::kWorldstoneKeepLevel3 || world.rite.done) return false;
    const auto& header = world.lead().character.header;
    return !rules::quest::bit(header.quests[std::size_t(header.active_difficulty())], rules::RiteQuest::kQuest, 0);
}

// Half an hour, but for a hero alone in Hell eight minutes. At level 80 half an hour seldom gives a level: a Paladin
// trained two hours of three. 13 heroes, 24 games of three hours each way: with eight minutes 12 deaths, not 23, and 6%
// more experience. With no training some went an act further and others fell back: 4% less.
int training_ticks(int difficulty, bool alone) {
    constexpr int kMinute = 60 * 25;
    return alone && difficulty >= 2 ? 8 * kMinute : 30 * kMinute;
}

int readiness_level(int difficulty, int act, bool alone) {
    // The level each act's boss waits for: about the level of its monsters. Nightmare's sooner, for a
    // party too: it went over from Normal at 35 and trained an hour in the first fields for 40, at 160,000 to 740,000
    // experience a minute where the story gave 700,000 to 1,400,000.
    // Normal's Mephisto waited for 23: an Assassin alone who had beaten the council at 21 trained in the jungle for 25
    // minutes and more. At 21 she beat him in all of eight games, and was in Act 4 where none that waited was.
    // Its Diablo for 26: at 24 she beat him alone on four maps of six within 65 minutes of Act 4, where of four that
    // waited none did.
    static constexpr int kReady[3][5] = { { 12, 18, 21, 24, 32 }, { 36, 41, 44, 46, 52 }, { 70, 75, 78, 81, 85 } };
    // Alone the story pays two to three times what training does at nearly every level. 14 heroes from Act 4 on in Normal
    // for 250 minutes: 11 in Nightmare, not 7, 7 deaths, not 10. 14 in Nightmare for 200 minutes: a third more experience.
    static constexpr int kAlone[5] = { 12, 18, 21, 22, 28 };
    // Four parties past Hell's Ancients at 82 and 83 trained for 85 without reaching it in 100 minutes. Sent on at once all
    // four had killed Baal within 28.
    // A Necromancer alone at 80 waited two hours and more for 81. Sent on, he had beaten Hell's Diablo and was in Act 5 in
    // three games of three within three hours; of three that waited none had. Baal at 82 alone is a party's number, not tried.
    // A party's Diablo at 78, not 81: of twelve games from Acts 3 and 4, eleven were out on Act 5's foothills within 41
    // minutes, where of twelve that trained four were within 133.
    if (difficulty >= 2 && act >= 3) return act == 3 ? 78 : 82;
    if (alone && difficulty <= 0) return kAlone[std::clamp(act, 0, 4)];
    return kReady[std::clamp(difficulty, 0, 2)][std::clamp(act, 0, 4)];
}

int grind_level(int difficulty, int act, int level, const std::function<bool(int)>& cleared) {
    if (difficulty == 0 && act == 0 && level >= 3 && level < 5 && !cleared(ids::kCaveLevel1)) return ids::kCaveLevel1;
    int easiest = 0, best = 0;
    for (const auto& spot : kGrind) {
        const int spot_act = ids::act_of(spot.level);
        if (spot_act > act || cleared(spot.level)) continue;
        if (easiest == 0 || ids::act_of(easiest) < spot_act) easiest = spot.level;
        if (spot.from[std::size_t(std::clamp(difficulty, 0, 2))] <= level) best = spot.level;
    }
    return best != 0 ? best : easiest;
}

}  // namespace d2d::autopilot
