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
    Sim sim;
    sim.players.push_back(std::make_unique<Pilot>());
    auto& pilot=*sim.players.front();
    pilot.character.name="Fixture";
    pilot.character.stats.values[d2s::kLife]=25600;
    pilot.character.stats.values[d2s::kMaxLife]=25600;
    pilot.character.stats.values[d2s::kLevel]=33;
    pilot.pets.emplace_back();
    pilot.pets.front().monster.id = 101;
    pilot.pets.front().monster.unit = { 1.f, -6.f };
    sim.fight.monsters.emplace_back();
    sim.fight.monsters.front().unit = { 18.f, -2.f };
    autopilot::Decision decision;
    decision.status.objective="Synthetic cage encounter";
    decision.status.phase=autopilot::Phase::combat;
    test::lab::Recorder recorder("fixture",4660);
    std::vector<game::Order> orders{{1,game::cmd::UseSkill{.skill=21,.unit=30}}};
    for (int i=0;i<1900;++i) {
        pilot.player.x=8.f + 5.f * std::sin(float(i)/40.f);
        if(i==1550) { sim.fight.monsters.front().hit_points=0; ++sim.rescue.freed; }
        if(i==1560 && argc > 1) ++sim.rescue.dead;
        decision.action=i==1700?autopilot::ClientAction::save_and_restart:autopilot::ClientAction::none;
        if(i==1701){sim.rescue={}; sim.area.id=109;}
        recorder.observe(sim,i,decision,orders);
    }
    recorder.finish();
}
