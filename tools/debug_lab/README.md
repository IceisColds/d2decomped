# Autopilot Debug Lab

Local, opt-in instrumentation for D2Decomp's solo, offline party and Act V tests. All source additions live in tools/debug_lab. Normal builds ignore them. No game or test file needs editing. This tool does not send data anywhere.

## Build in a separate directory

Apply both numbered patches in order to a working copy. From its root, use your usual compiler, dependency and build options plus the project include below. Requires the project's CMake 3.28+, C++23 toolchain and Python 3.10+. The analysis and playback tools use only the Python standard library and a browser.

```sh
cmake -S . -B build-lab -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PROJECT_D2Decomp_INCLUDE="$PWD/tools/debug_lab/enable.cmake"
cmake --build build-lab --config Release --target debug_lab
python3 tools/debug_lab/lab.py selftest --bin build-lab/debug-lab/bin --out synthetic-check
```

The self-test uses a synthetic world with two games, a stuck attack and one injected prisoner loss. No MPQs are needed for the fixture. Its first differing observation should be tick 1560. To build just the fixture, select target lab_fixture.

The CMake hook creates instrumented copies in build-lab/debug-lab. It fails if the expected loop or restart hooks are ambiguous. Check the generated copies after changing test control flow. The three executables are excluded from normal builds and CTest. Without D2D_LAB_DIR, they emit no telemetry. To remove the CMake hook from the dedicated directory, reconfigure with -U CMAKE_PROJECT_D2Decomp_INCLUDE.

## Run a matrix

Use local D2_MPQ_DIR and D2_PATCH_INSTALLER settings from your existing test runs. Act V requires patched data. Use a fresh output directory each time. The runner isolates D2D_USER_DIR per case and build. It does not load your personal saves or configuration into that directory.

```sh
python3 tools/debug_lab/lab.py run --bin build-lab/debug-lab/bin --out smoke-01
python3 tools/debug_lab/lab.py run --bin build-lab/debug-lab/bin \
  --against ../baseline/build-lab/debug-lab/bin \
  --matrix tools/debug_lab/quest_cases.json --out paired-01 --timeout 14400
```

Build both working copies with the same lab version, flags, data and environment. Baseline and candidate run sequentially using identical case arguments. Console output is captured per process. Timeouts are in wall seconds per process. Exit 0 means no execution or paired regression failure, 1 means potential paired regressions, 2 means an incomplete pair or a failed, missing, timed-out or skipped test. A review status still calls for reading the findings. Harness exit 77 is always a skip.

The bundled matrices are examples. Solo class, minutes and seed are required. Solo also supports the test's level, difficulty, act, at, gold, build, farm, done_from, done_to and commands options. Explicit solo arguments run the diagnostic path, which bypasses the short default smoke assertions. Run the ordinary tests separately. Party accepts no arguments, --extended, --act1 or --campaign. Act V takes 1–24 hours. Party and Act V use their existing fixed seeds and rosters. Area starts in quest_cases.json are probes with starter gear, not reproductions of Claude's saved characters or guaranteed quest setups.

## Triage

Start with SUMMARY.md. For paired runs open CASE/PAIR.md. Check regressions.json for per-game counts, candidate minus baseline deltas, the first differing sample and the first changed checkpoint. Game rows pair by ordinal. After a different restart, compare objectives and routes before interpreting later games. A shorter time can mean earlier failure. Performance includes game loading and recorder overhead. Binary fingerprints are in run.json.

Each case/build folder contains these files.

- SUMMARY.md and games.json cover each game's start/end ticks, route, level, difficulty, deaths, emergency exits, rescue counters and seals. Raw game IDs are zero-based. Display numbers start at one.
- failures.json contains evidence and investigation prompts. A protected sale order may be rejected by the game. Inactive gear may be broken. Separation can be an intentional town trip. Repeated casts can reflect immunity or regeneration. A door breaking can be the correct rescue step.
- snapshots/TICK.json captures incidents, requested focus ticks and combat samples up to ten simulated seconds apart. Gear comes from the latest sampled loadout. Positions and orders are observed after the brain decides and before the simulation step. A changed state is usually observed on the following tick.
- events.jsonl contains the run header, one-second samples, objective and area transitions, alerts, restart decisions and an end marker. detail.jsonl adds tick-resolution windows. The in-memory buffer holds 1500 frames including the trigger, about 60 seconds at 25 Hz. Native triggers and --focus save that window plus up to ten seconds after it. The final minute is also saved on normal completion. Python-only alerts may need a focused rerun. A crash can lose the unflushed tail. Progress records flush at least every ten simulated seconds.
- checkpoints.json stores observation digests at area changes, game transitions and minute boundaries. These are comparison markers. They do not restore RNG, AI timers or process memory.
- replay.html is a self-contained position viewer. Open it locally. Arrow buttons advance one recorded frame. Sparse intervals display the skipped tick count. The map displays observed positions without terrain or collision geometry.

To investigate a finding, replace CASE and TICK in the following examples. Run the view command to rebuild the viewer around a different recorded tick. The focused rerun starts from the original seed and retains full detail around TICK.

```sh
python3 tools/debug_lab/lab.py view paired-01/CASE/candidate TICK
python3 tools/debug_lab/lab.py run --bin build-lab/debug-lab/bin \
  --matrix paired-01/CASE/candidate/reproduce.json --focus TICK --out focused-01
python3 tools/debug_lab/lab.py report focused-01/CASE/candidate
```

## Interpreting traces

Cage rows contain kind, unit ID, x, y and raw HP. Pet rows contain owner, pet ID, skill, target, shots and x/y. Missile rows contain player credit, pet ID, last hit and x/y for up to 64 friendly nonvisual missiles in the Frigid Highlands. Compare IDs and timestamps across several frames. Proximity alone cannot identify a killing blow. Enemy samples include up to 48 living hostiles within 24 cells, as ID, type, x, y and raw HP. Gear rows contain player, slot, item ID, code and active flag. Hero HP and mana are whole points. Unnamed commands are numeric variant indices specific to that build.

Native alerts include caged deaths, hand-added sale attempts, inactive equipment, travel within two cells for 30 seconds, repeated attacks on an unchanged target, and a three-minute objective stall. The analyzer also checks route repetition, three leader deaths in two minutes, and separation by area or over 45 cells for 30 seconds. These thresholds are heuristics. They can miss short events and cannot establish a definitive root cause. Retain the raw files locally. Console output and reports may include local paths and character names.
