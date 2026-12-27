# Profiling hooks · patch 02b

Needs patch 02 tick timing and the original Debug Lab 01-flight-recorder and 02-reports-and-replay at companion-and-autopilot 325853d67. No other patches needed. Use a dedicated local build with all usual dependencies already available. Do not set a second project hook in the same build.

```powershell
$hook = (Resolve-Path tools/timing/profile.cmake).Path
cmake -S . -B build-timing "-DCMAKE_PROJECT_D2Decomp_INCLUDE=$hook" -DCMAKE_BUILD_TYPE=Release -DFETCHCONTENT_FULLY_DISCONNECTED=ON
cmake --build build-timing --config Release --target debug_profile
python tools/debug_lab/lab.py run --bin build-timing/tick-profile/bin --matrix tools/debug_lab/quest_cases.json --out trial-a
python tools/timing/report.py trial-a/vex-highlands/candidate
```

For a second build pass its bin directory through lab.py run --against. Then use report.py with the baseline and candidate directories for the same case. Only profile_solo, profile_party and profile_act5 link the instrumented static libraries. The build tree receives generated copies. No edits or timer branches exist in ordinary game or test code. Changing a hook signature stops configuration for review.

## Every insertion

The generator in tools/timing/profile_hooks.py adds exclusive function-entry scopes at these definitions in generated copies of components sources.

|Category|Original path|Functions|
|---|---|---|
|Pathfinding|autopilot/route.cpp|PathFinder::search, next_hop_to|
|Pathfinding|game/ai.cpp|path_to|
|Targets|autopilot/fighter.cpp|Fighter::choose|
|Gear|autopilot/gear.cpp|three-argument gear_score|
|Monster AI|game/ai.cpp|monster_update|
|Missiles|game/fight/missiles.cpp|Fight::fire, Fight::missile_tick|
|Loot|autopilot/brain.cpp|Brain::loot|
|Loot|autopilot/gear.cpp|fate_of, worth_picking|

For tests/game/test_autopilot_play.cpp, test_offline_party.cpp and test_offline_act5.cpp the generated harness opens the timing log beside the Lab recorder. It starts one scope immediately before the main decision, stops at loop scope exit, pauses around both lab.observe calls, marks the leaving decision for game numbering and flushes before lab.finish. Secondary party assertions after the main loop are outside the profile. Named categories cover the listed paths only. Other code remains in the residual bucket.

## Additional exclusive scopes for the Windows follow-up

|CSV column|Generated copy of|Measured region|
|---|---|---|
|world_tick|game/world/tick.cpp|World::tick remaining work|
|snapshot|autopilot/snapshot.cpp|snapshot_from|
|brain|autopilot/brain.cpp|Brain::tick remaining work|
|party|autopilot/assist.cpp|Brain::tick_party and Brain::assist remaining work|
|level_load|game/gamedata/gamedata.cpp|GameData::want_level submission after cache checks, finish_job and install_level|
|level_load|game/gamedata/gamedata_load.cpp|set_map_seed|

Only the innermost active region gets the time. For example, monster_update within World::tick is charged to monster_ai until a narrower scope takes over. Level loading measures synchronous work, submission and waiting on the simulation thread. Asynchronous worker CPU time is outside the measurement. Ordinary cached level lookups have no new instrumentation. Reconfigure the dedicated build and rebuild debug_profile before recording these fields.

## World breakdown

The three generated test harnesses count living entries in world.fight.monsters immediately before creating Tick. The counter scan is outside elapsed time and can warm the cache. These scopes only split existing world work. Nested timers temporarily take priority and restore the previous phase at scope exit. A phase change takes effect immediately before its anchor statement. See PHASES in profile_hooks.py for the exact ordered anchors. Missing, reordered or duplicate anchors stop generation.

### Generated game/world/tick.cpp

- World::tick times the sweep_rooms lambda as room_sweep. World::hand_out_announced and World::hand_statuses use messages.
- World::tick_level begins in world_tick. The drop crowd, update_fighters, spring_traps and movement crowd start crowd, fighters, objects and crowd respectively. The in_moor declaration restores world_tick.
- drop_wirt_gold starts players. Each player's walk_crowd uses crowd until command collection returns to players. The walking and turning branch uses collision through the end of that block. The level-change check continues players.
- ActAlert starts npcs. before_fight restores world_tick around Fight::world. companion_turn starts players, fissure_frame starts objects and den_count starts players.
- The kill loop starts quests. Quakes and cloak_dips use messages. The act update block returns to quests.
- cross_level starts rooms, init_new_objects starts objects, ground_rooms_up resumes rooms, apply_regen starts states and raise_step restores world_tick.

### Generated game/fight/tick.cpp

- Fight::restamp, crowd, crowd_around, rooms_up and monster_auras have entry scopes for restamp, crowd, crowd, rooms and auras.
- Fight::world begins with crowd_track for CrowdTrack::note and pointer bookkeeping. The live lambda also times its validation and any CrowdTrack::again work there.
- spawning.each_unit starts death_rings through ring_deaths. The curse check starts states. The restamp call has its own timer and returns to foes for side and target construction.
- The born vector starts monster_loop. The existing monster_update and pathfinding scopes remain exclusive. The monster_blows lambda starts combat. monster_dots and each side's monster_states start states. aura_pulse starts auras including the resistance pass.
- The first pet slot loop starts pets. player_shots and missile_tick start missile_step. The original missiles timer still owns missile_tick and fire. monster_foes(true) uses foes until the mana refresh. The flying sound loop through monster_sounds uses messages. Moving pending shots resumes missile_step.
- hurt_side starts combat. The second pet slot loop and pets_regen use a local pets scope. Reanimation through final pet and mercenary turns uses pets.

The collision phase covers player movement including walk planning and follow_path. AI and projectile collision checks stay in their respective phases. Messages covers the named delivery and effect passes. Individual event writes inside other loops stay with their caller.
