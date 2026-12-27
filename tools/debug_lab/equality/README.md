# Debug Lab equality check

Use the same checker version, data, flags, saves and seed in both builds. The opt-in debug_verify target builds generated test copies against the normal autopilot and game libraries. No gameplay file is instrumented. Ordinary targets have zero overhead. This uses Python 3.10+ and the project's C++23 toolchain.

## Build on Windows

In each checkout from a developer PowerShell, use an independent build folder with the project's normal dependencies available locally. The example assumes the baseline checkout is named before alongside the candidate.

```powershell
$hook = (Resolve-Path tools/debug_lab/equality/verify.cmake).Path
cmake -S . -B build-verify "-DCMAKE_PROJECT_D2Decomp_INCLUDE=$hook" -DCMAKE_BUILD_TYPE=Release -DFETCHCONTENT_FULLY_DISCONNECTED=ON
cmake --build build-verify --config Release --target debug_verify verify_fixture
$env:VERIFY_FIXTURE = (Resolve-Path build-verify/verify/bin/verify_fixture.exe).Path
python -B tools/debug_lab/equality/test_compare.py
python -m ruff check --select F,E9,B,BLE001,PLW1510,S602,S604 tools/debug_lab/equality
```

For subsequent changes rebuild only verify_solo, verify_party, verify_act5 or verify_save as appropriate. verify_save is available when tools/save_trials/probe.cpp exists at configure time. All generated copies come from the checkout being built. The save probe retains that checkout's ladder settings and seed changes. Keep the probe version identical in both builds.

## Compare a real save

Set D2_MPQ_DIR and any D2_PATCH_INSTALLER as for save_trials. From the candidate checkout run the following with a fresh output folder.

```powershell
$old = "../before/build-verify/verify/bin"
$new = "build-verify/verify/bin"
$check = "tools/debug_lab/equality/compare.py"
python $check save $old $new "C:/Saves/Vex.d2s" --name vex-highlands --seed 4660 --minutes 15 --out pair-01
```

The script reads the save once, gives each executable its own temporary start.d2s and empty user directory, records the starting SHA-256, then compares the traces. Only the selected save is staged. Keep console logs and reports private. They can contain character information.

## Compare Debug Lab cases

These scenarios use the Lab harnesses' generated characters. They do not load the personal save above.

```powershell
python tools/debug_lab/lab.py run --bin $new --against $old --matrix tools/debug_lab/quest_cases.json --out lab-01 --timeout 14400
python $check check lab-01/vex-highlands/baseline lab-01/vex-highlands/candidate
python $check check lab-01/nox-sanctuary/baseline lab-01/nox-sanctuary/candidate
python $check check lab-01/act5-party/baseline lab-01/act5-party/candidate
```

Use check on pair-01/baseline and pair-01/candidate to repeat a save comparison without playing again. Exit 0 indicates all eight recorded groups match. Exit 1 identifies the first difference. Exit 2 indicates invalid inputs, mismatched case metadata, missing files or an unsuccessful run. Compare completed runs. The comparison streams rows and stops at the first differing tick.

## Locate a field

For example, if the first difference is tick 8137, set the following before rerunning both executables into a new output folder.

```powershell
$env:D2D_VERIFY_TICK = "8137"
python $check save $old $new "C:/Saves/Vex.d2s" --name vex-highlands --seed 4660 --minutes 15 --out pair-detail
Remove-Item Env:D2D_VERIFY_TICK
```

The same variable works with lab.py. The extra file detail-8137.tsv contains cumulative hashes per field or field group for that one tick. The comparator prints the first differing label and unit or key when available. A missile key is its type, a room key can be its level, and -1 denotes no assigned key. Check that the first divergence and hashes reproduce before attributing a difference to a code change.

## Boundaries and coverage

The generated copies of test_autopilot_play, test_offline_party and test_offline_act5 start a trace beside the existing recorder. The generated save probe starts it before the main loop. Each records immediately after world.tick with the actual submitted orders. An exit decision has no world tick and is recorded just before leaving, assigned to the outgoing game. The next decision increments the game. Games are displayed from 1, CSV game numbers and global ticks from 0. The trace closes at the end of the main loop, excluding later party assertions. state.part becomes state.csv on successful close.

The traversal extends tests/game/test_world_determinism.cpp. The hash mixes whole words for speed. Fixed-point positions use raw integers, floating values use exact bits, and strings and variable sequences carry lengths. No addresses or structure padding are hashed. Level maps are read in level ID order. See state.hpp for the exact field list.

| Group | Coverage |
|---|---|
| players | Party order, coordinates, paths, stats, skills, inventory, selected combat values and timed self states |
| monsters | All active and stored entries in vector order, IDs, movement, modes, health and fractions, targeting, effects, death and corpse flags |
| pets_mercs | Ownership, ordered pet and hireling monster state, targets, cast and aura information, mercenary gear |
| missiles | Active, pending and stored lists, type, position, velocity, owner, target, flight and hit data |
| ground | Active and stored floors, ordered drops, IDs, coordinates, gold, expiry, item attributes, properties and sockets |
| rooms | Unit room IDs and stamps, global stamp, spawn order, live and idle state, client ring order, cursor and dying rings |
| rng | Both low and high words for world, spawning, quest, object, player, monster, pet, hireling, sound, projectile, room and other selected streams |
| commands | Client action, sending player and ordered protocol payloads, including follower orders |

Compare map and game seeds on every row. Commands take precedence when multiple groups differ on the first tick. A match is evidence for the recorded fields and workload. The 64-bit hashes can collide and cover a selected set of fields. The check excludes draw counts, save chaining, full AI internals and unobserved intermediate events. Time the speed change separately with verification disabled.

## Background loading

GameData::poll_levels checks job readiness with a zero timeout. install_level appends nearby links in completion order as observed by the simulation. GameData::level can also wait for a requested job. The set and order of visible neighbors can affect room searches, NPC turns and subsequent decisions. Even equal seeds do not force identical installation timing, so in a normal game a busy machine can change a result: before the generated copies waited, one save differed from itself at its first tick.

The generated copies wait for every level under way before each tick (Trace::settle). The order is then the job list's own, and only the checker is held to it.

The loading column fingerprints installed level IDs and ordered neighbor links without requesting levels or waiting. It is advisory and excluded from the eight gameplay hashes. The first difference is reported even if the eight groups match. A link difference can precede a real divergence or follow different player movement. It does not prove causation. Repeat baseline against itself under similar machine load before blaming an optimization. A difference in a tracked group still fails. A unit's remembered level can be one that another act's or difficulty's maps freed. The game only compares its address, so the trace records that comparison and never reads it.
