# Quick test selection

Base companion-and-autopilot 325853d672fc0950ac005390a3689c48f643b347. No earlier patches. Python 3.10+ and Git. Run in the repository root in a Windows developer shell. Use an existing configured build with tests enabled. Request the CMake File API once, then use your usual local configure command to refresh it. The picker itself does not configure, build, run tests or access the network.

```powershell
python tools/pick_tests.py HEAD --build build --query --json > $null
# Reconfigure the existing local build with its usual options.
python tools/pick_tests.py 325853d67 --build build --config Release --budget 10
python tools/test_pick_tests.py
```

HEAD selects the working changes alone. Other commits also include subsequent committed edits. Git includes staged, unstaged and nonignored untracked paths. Untracked tool files themselves can trigger the conservative fallback. Place the two Python files together outside the checkout only if you adjust ROOT. Prefer applying this patch in the base used for comparisons.

Each tab-separated line shows selected or omitted, CTest name, estimated serial seconds, build targets and the strongest reason. The last command builds the selected targets. For automation use --json. The selected and omitted arrays contain rows. Pass targets as separate arguments to cmake --build build --target. If default_build is true, use the default build because a target was unknown. If selected is empty do nothing. Use selected test names with CTest, for example via a one-name-per-line file and --tests-from-file on CTest 3.29+. Confirm the configured test inventory after CMake changes.

The CMake codemodel supplies targets, source ownership, artifacts and transitive edges. The picker reads CTest's JSON listing, the repository's test registration rules, test-links, and valid Ninja -t deps entries when using Ninja. With MSVC Visual Studio generators only the Ninja signal is absent. Direct compilation ranks first, references to symbols on changed hunks second, linked users next. Symbol matching is approximate and never removes tests. Headers, build files, data, unknown inputs and missing graph data favor broad coverage. Reconfigure after build graph changes. No unconfigured fallback can enumerate arbitrary dynamic CMake registrations.

A header or a build file picks every test, the unsure ones last. --related leaves those out. A changed .md picks nothing.

The budget is a greedy serial estimate excluding build time. Unknown times (~) use the median of known candidates, then the global median, then 60 seconds. Omitted rows may include important checks. Always run the full suite before pushing.

Validation here used seven Python tests with synthetic dependencies and a live Git working-tree scan. Windows, MSVC, CMake, Ninja, CTest and game-backed tests were unavailable.
