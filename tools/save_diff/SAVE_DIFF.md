# Read-only character save comparison

This standalone patch adds only tools/save_diff. It needs no earlier Astra patches or gameplay changes. The offline companion-and-autopilot base used for validation was 325853d672fc0950ac005390a3689c48f643b347. Claude's 4c6ff3918 was unavailable locally. Apply the patch once using git apply --check followed by git apply, or copy the source/tools/save_diff folder to tools/save_diff. Leave changes local and unstaged.

## Windows 11 quick start

Use Python 3.10+ and the project's MSVC C++23 developer shell. Run from the checkout root. A standalone build needs only the existing header-only d2s and txt parsers. This route supports header-only comparisons without game data and full comparisons with local extracted tables.

```powershell
New-Item -ItemType Directory -Force build-save-diff/bin | Out-Null
cl /std:c++latest /EHsc /O2 /D_CRT_SECURE_NO_WARNINGS /Icomponents/d2s /Icomponents/txt tools/save_diff/reader.cpp /Fo:build-save-diff/reader.obj /Fe:build-save-diff/bin/save_reader.exe
python tools/save_diff/diff_saves.py .\before\Vex.d2s .\after\Vex.d2s --header-only
python tools/save_diff/diff_saves.py .\before\Vex.d2s .\after\Vex.d2s --tables C:\local\data\global\excel
```

Use matching local ItemStatCost.txt, ItemTypes.txt, armor.txt, weapons.txt, misc.txt, Skills.txt and Levels.txt. --tables takes precedence over archives. For a full comparison directly from local game archives, use the existing provisioned CMake build dependencies in a separate build directory. Use this project hook alone. Set D2_MPQ_DIR and D2_PATCH_INSTALLER as in the repository's test_d2s. The reader follows that test's 1.14d table search order.

```powershell
$hook = (Resolve-Path tools/save_diff/save_diff.cmake).Path
cmake -S . -B build-save-diff "-DCMAKE_PROJECT_D2Decomp_INCLUDE=$hook" -DFETCHCONTENT_FULLY_DISCONNECTED=ON
cmake --build build-save-diff --config Release --target save_reader save_diff_fixture
python tools/save_diff/diff_saves.py .\before\Vex.d2s .\after\Vex.d2s
python tools/save_diff/diff_saves.py .\before\Vex.d2s .\after\Vex.d2s --json
```

Use --reader to override the executable path. The reader gets bytes over stdin and returns JSON. The comparison only reads the two files and writes the report to stdout. If saving a report, choose a new output filename. Compare closed snapshots to avoid partial writes. Exit 0 means comparison succeeded, including when changes exist. Exit 2 indicates a read, setup or validation error. There is no silent fallback to header-only mode.

## Reading the results

- Both saves must have the same character name and class. This does not establish a unique identity. Check that the snapshots are from the same playthrough and ordered correctly.
- Header mode checks length, checksum, format and section markers. It compares level, act, difficulty, progression, weapon set, status and mercenary details plus quest words and waypoint bits across all three difficulties. Quest and waypoint indexes are zero based. A changed flag alone cannot prove that a reward item was received or lost.
- Full mode adds the 16 saved attributes, including net experience, gold, unspent points and life/mana/stamina in display units. Skill levels are base points in class-table order. Names fall back to numbered slots when the table does not supply exactly 30 class rows.
- A unique nonzero saved seed and item code on each side support a move or an edit. Seeds are not guaranteed unique. Missing or duplicate seeds use exact multiset cancellation, then report remaining possible replacements as ambiguous. The comparison tracks hero, personal stash, cube, belt, cursor, equipment, corpse, mercenary and golem. Socket contents appear under the parent item. Changes to codes or seeds can appear as separate removals and additions. JSON retains item properties as stat ID, parameter and value. The tool does not price items.
- Missing means absent from this character's .d2s. The comparison cannot tell whether an item was sold, traded, consumed, dropped or transferred to shared storage. It does not inspect the shared stash, .byhand files, live memory or action logs. Private names and gear details may appear in output.
- This is a selected-field comparison for the repository's save formats, not a binary equality test. Use the same data tables on both sides. Incomplete expansion sections or incorrect checksums cause an error.

## Test without real game data

For the standalone build compile the fixture separately with the same cl command, replacing reader.cpp with fixture.cpp, reader.obj with fixture.obj and save_reader.exe with save_diff_fixture.exe. The CMake command above already builds both.

```powershell
$env:SAVE_DIFF_READER = (Resolve-Path build-save-diff/bin/save_reader.exe).Path
$env:SAVE_DIFF_FIXTURE = (Resolve-Path build-save-diff/bin/save_diff_fixture.exe).Path
python -B tools/save_diff/test_diff.py
```

The test fixture uses the existing save writer in memory with synthetic values and outputs the bytes to a pipe. Tests create temporary synthetic inputs, check unchanged file contents and timestamps, and reject corrupt data. No saves or game assets are included.

## Compact consumable counts

By default the counts section reports only changes in the number of loose healing and mana potions (hp1–hp5, mp1–mp5), identify and town portal scrolls (isc, tsc) and runes (r01–r33). For example, hp5 12 -> 0 replaces twelve item rows. Moving a loose item between containers does not change the total. Embedded runes stay in socket details, and tome charges remain part of the tome. JSON includes a counts object with [before, after] arrays. Use --individual to see the earlier item-by-item comparison.
