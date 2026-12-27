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

Profiles include exclusive shares of total elapsed time in percent. Comparison share changes are percentage points. The slowest-tick list adds the largest category and its time. A legacy recording remains readable. Comparing an old recording with a new one excludes the redefined other bucket and all new categories from the deltas. Re-record both versions for a complete comparison.

Use a finished run directory. When lab.py has created reproduce.json but has not finished performance.json, the event end marker is missing, or the CSV ends mid-line, the reader reports incomplete data. For a standalone CSV copied without metadata, a prefix ending at a complete row cannot be distinguished from a finished recording.
