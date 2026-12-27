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
