# Debug Lab regression suite

Use the same lab sources in both worktrees. Follow README.md to configure the dedicated build directory. Build with project tests enabled. From each repo root run

```sh
cmake --build build-lab --config Release --target debug_lab test_autopilot_by_hand test_autopilot_ring_fates
```

Keep the usual D2_MPQ_DIR and D2_PATCH_INSTALLER environment. From the candidate repo run

```sh
python3 -B tools/debug_lab/test_regression.py
python3 -B tools/debug_lab/regression.py --bin build-lab/debug-lab/bin --tests build-lab/tests \
  --against ../baseline/build-lab/debug-lab/bin --against-tests ../baseline/build-lab/tests --out checks-01
```

Use actual executable directories (e.g. tests/Release on multi-config builds). Omit both baseline options for single-build checks. Add repeated options such as `--only vex-cages --only nox-seals` for a short run. Use a new output folder each time. The default wall timeout is 14400 seconds per process. A custom JSON list via --suite can change seeds and budgets. Keep unique names and the check, mode and args fields. Use trusted local binaries and suites.

## Read the results

Start at SUMMARY.md. Each non-passing or fixed case has a POSIX shell rerun command pointing to a frozen single-case JSON file. results.json contains the same commands as argument arrays. Run from the original working directory with the same environment and binaries. Change --out for subsequent reruns. The command reruns from the seed with detailed recording around the evidence tick when available. Open CASE/candidate/replay.html for playback. Native tests use console.log and rerun the individual executable without a game timeline.

Exit 0 means all candidate assertions passed and any baselines were usable. Exit 1 means a failed assertion. A regression requires a passing baseline and failing candidate. A failure on both sides stays visible. Exit 2 takes precedence for errors, skips, missing coverage or incomplete comparisons. A lost encounter is uncovered even if the baseline passed. Inspect both sides in results.json. A native nonzero exit other than 77 fails its test and may indicate a crash. A failed instrumented process is an execution error. Additional Lab alerts and comparison.json deltas are diagnostic and do not independently fail the suite.

## Initial checks

These are seeded probes using starter gear. Class labels describe presets. They do not load Claude's saves. Calibrate time limits and seeds against real runs before treating a failure as a gameplay defect.

- Vex, Lyra and Galen must free at least one prisoner and lose none across observed games. Counts persist as evidence across restarts. Pet skill IDs observed targeting doors appear in results.json. They do not establish cause or prove a trap fired. Zero rescues and zero losses leave coverage open.
- Nox must open all five seals in one game. No opened seal leaves coverage open. Partial progress fails and focuses on the highest observed count.
- The extended party must separate for at least one second and reunite within 90 simulated seconds. Distance over 45 cells or different areas counts as separation. Dead or ghost members and game resets interrupt tracking. Unresolved shorter splits leave coverage open. Town trips can trigger this heuristic.
- Lyra starts in Nightmare Act III at level 55 with a 330 simulated minute budget to enter Hell. This is an experimental goal.
- Every recorded case fails on a protected sale order even if the game rejects it. The existing by_hand and ring_fates executables independently check gear decisions. At revision 325853d67 future-upgrade coverage is for rings. The local Astra version also exercises amulets, boots, gloves and circlets. Use identical test sources to compare like coverage.
