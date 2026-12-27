# Tick timing

Base companion-and-autopilot 325853d672fc0950ac005390a3689c48f643b347. Patch 02 is standalone. To record live Debug Lab games add the separate 02b hooks and the original Debug Lab 01-flight-recorder and 02-reports-and-replay. The test picker and Linux checkpoint patch are unnecessary. No dependency installation or network access is used by these tools.

Use Python 3.10+ and the project's usual Windows C++23 toolchain. From a Visual Studio developer shell test the timer alone with

```powershell
python tools/timing/test_report.py
cl /std:c++latest /EHsc /O2 tools/timing/fixture.cpp /Fe:timer_fixture.exe
.\timer_fixture.exe sample-a
.\timer_fixture.exe sample-b
python tools/timing/report.py sample-a sample-b --top 5
```

Use fresh destinations. The fixture intentionally sleeps inside nested timers. Its timings measure the fixture only.

## Reports

Pass either a single case/build directory or ticks.csv. Add a second path for candidate minus reference. --json includes per-game and overall statistics plus the category deltas. Raw times in ticks.csv are nanoseconds. Game numbers in CSV begin at zero. The level column is the lead's character level and area is the map level ID. Monsters counts all entries in world.fight.monsters, including dead entries, before the decision. Slowest rows include this context. The mean and nearest-rank p95 include zero-cost ticks for each category. A zero baseline has no percentage. Comparing different tick counts can distort totals. Raw CSV alone cannot verify identical seeds or detect missing final ticks. Keep the Lab metadata to enable validation.

Use identical build flags, cases, focus, data and machine conditions. Repeat comparisons. Timer overhead, test bookkeeping, console output and scheduling noise affect the result. Times are wall time on the simulation thread. Other covers everything outside the named scopes inside the tick, including restarts and test tracing. Recorder serialization and the timing CSV write are excluded. Child scopes take priority so e.g. monster pathfinding is charged once. No gameplay optimizations are made.

Profiles include exclusive shares of total elapsed time in percent. Comparison share changes are percentage points. The slowest-tick list adds the largest category and its time. A legacy recording remains readable. Comparisons keep only fields with matching definitions. Re-record both versions for a complete comparison.

Use a finished run directory. When lab.py has created reproduce.json but has not finished performance.json, the event end marker is missing, or the CSV ends mid-line, the reader reports incomplete data. For a standalone CSV copied without metadata, a prefix ending at a complete row cannot be distinguished from a finished recording.

## World phases and monster counts

Rebuild debug_profile with the world hooks and record fresh runs. Use the existing report command or add population grouping.

```powershell
python tools/timing/report.py trial-world/vex-highlands/candidate --population 25
python tools/timing/report.py trial-world/nox-sanctuary/candidate --population 25 --json
```

world_tick now contains only the residual. The report recombines it with the 20 new exclusive phases for the world mean and ranks the two largest named phases by cumulative time. The main table uses whole-tick shares. The descriptions give shares within world work. An unmeasured residual can still be larger than a named phase. Mixed comparisons skip any redefined fields.

Living means Monster::alive() at the start of the decision. Dead counts every remaining entry, including gone entries. The two add up to monsters. These are the lead's current list, excluding separate pet, mercenary and stored level lists. A tick that crosses levels or processes split parties can do work on other levels. death_rings can visit stored monsters too.

--population 25 groups ticks by starting area and bands of 25 living and 25 dead. Use 1 for exact counts. Compare rows within a single area and living range, checking sample sizes and repeating across games. Text shows the world mean and the two hottest named phases. JSON includes every phase mean per group. An association with dead counts can also reflect progress through an area, movement, combat or scheduling. It cannot prove cause.
