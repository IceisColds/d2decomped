// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic recorder test, independent of MPQ assets. A second argument injects a loss.
#include "recorder.hpp"
#include <memory>
using namespace d2d;
struct Level { int id = 111; struct Npc { int operate_fn; }; std::vector<Npc> npcs; };
struct Point { float x = 0, y = 0; };
struct Mob { int id=30, type=0, align=0, hit_points=50; Point unit; bool alive() const { return hit_points > 0; } };
struct Pet { Mob monster; int skill=21,target=30,shots=5; };
struct Pilot { game::Character character; int id = 1; Point player; Level* on_level=nullptr; bool ghost=false; std::vector<Pet> pets; };
struct Sim {
    Level area;
    Level* level=&area;
    std::vector<std::unique_ptr<Pilot>> players;
    const Pilot& lead() const {return *players.front();}
    rules::TerrorQuest terror;
    rules::RescueQuest rescue;
    struct {std::vector<Mob> monsters; std::vector<game::Missile> missiles;} fight;
    struct Data {struct { struct Row {int base=rules::RescueQuest::kDoor;}; std::vector<Row> types{{}}; } monsters; } data;
    Data* game_data=&data;
    struct { bool has(const d2s::Item&) const {return true;} } by_hand;
};
int main(int argc, char**) {
    Sim s;
    s.players.push_back(std::make_unique<Pilot>());
    auto& p=*s.players.front();
    p.character.name="Fixture";
    p.character.stats.values[d2s::kLife]=25600;
    p.character.stats.values[d2s::kMaxLife]=25600;
    p.character.stats.values[d2s::kLevel]=33;
    p.pets.emplace_back();
    p.pets.front().monster.id = 101;
    p.pets.front().monster.unit = { 1.f, -6.f };
    s.fight.monsters.emplace_back();
    s.fight.monsters.front().unit = { 18.f, -2.f };
    autopilot::Decision d;
    d.status.objective="Synthetic cage encounter";
    d.status.phase=autopilot::Phase::combat;
    test::lab::Recorder r("fixture",4660);
    std::vector<game::Order> orders{{1,game::cmd::UseSkill{.skill=21,.unit=30}}};
    for (int i=0;i<1900;++i) {
        p.player.x=8.f + 5.f * std::sin(float(i)/40.f);
        if(i==1550) { s.fight.monsters.front().hit_points=0; ++s.rescue.freed; }
        if(i==1560 && argc > 1) ++s.rescue.dead;
        d.action=i==1700?autopilot::ClientAction::save_and_restart:autopilot::ClientAction::none;
        if(i==1701){s.rescue={}; s.area.id=109;}
        r.observe(s,i,d,orders);
    }
    r.finish();
}
