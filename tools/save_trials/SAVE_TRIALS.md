# Matched solo save trials

Base companion-and-autopilot 325853d672fc0950ac005390a3689c48f643b347. Patch 03 is independent. Comparison accepts CSV files and uses only Python 3.10+ standard library code. The optional collector needs the project's normal Windows C++23 build and local game files.

## Compare existing batches

```powershell
python tools/save_trials/batches.py compare before.csv after.csv
python tools/save_trials/batches.py compare before.csv after.csv --json
```

Use the following UTF-8 CSV columns, one row per complete game trial.

```text
save_sha256,seed,minutes,xp_start,xp_end,deaths,trips_home,furthest_act
```

Use the SHA-256 of the original .d2s bytes, integer map seed, simulated whole minutes, absolute XP counters, event counts and highest progress step (Normal 1–5, Nightmare 6–10, Hell 11–15). Matching uses digest and seed regardless of row order. Duplicate keys, mismatched starting XP, invalid numbers and mixed budgets are rejected. Missing keys are listed and excluded, with exit 2. Missing runs on both sides cannot be inferred from CSV. Check collector exits before comparing.

## Optional data collection

Use the same already provisioned dependencies, build flags, game files, starting save folder and seed list for each version. Run from each checkout, with separate output paths. Use local copies of saves and keep results private.

```powershell
$hook = (Resolve-Path tools/save_trials/probe.cmake).Path
cmake -S . -B build-trials "-DCMAKE_PROJECT_D2Decomp_INCLUDE=$hook" -DCMAKE_BUILD_TYPE=Release -DFETCHCONTENT_FULLY_DISCONNECTED=ON
cmake --build build-trials --config Release --target save_probe
python tools/save_trials/batches.py collect --probe build-trials/save-trials/save_probe.exe --saves C:\local\starts --minutes 60 --seeds 4660 8128 17489 --out before.csv
```

Set D2_MPQ_DIR and, as appropriate, D2_PATCH_INSTALLER to local paths. --jobs plays that many games at a time. Each new game within a trial has new monsters, drops and shop stock on the same maps, the same ones for a seed in both batches. The collector reads top-level .d2s files, ignores byte-identical duplicates, stages a fresh temporary copy for each seed, isolates D2D_USER_DIR and launches the specified local probe. The original directory is never passed to the executable. Only character-file state is compared. Party rosters, external stash files and hand-added gear sidecars are outside the trial. The probe follows the solo pilot restart path. Trips home count field-to-town transitions during world ticks, including town arrivals following death. Starting in town and new-game spawns are excluded. Deaths count transitions to dead. XP/min uses net XP, including penalties, divided by simulated minutes. Timed-out, missing-data or failed runs are reported and collection exits 2. It never overwrites the CSV.

## Interpretation

Candidate minus reference is computed per seed pair and averaged within each save. Each distinct save gets equal weight. The comparison reports two different questions.

- Is the absolute mean change larger than one typical game's spread? The threshold is the pooled within-save, within-build sample standard deviation across seeds, weighted by degrees of freedom. A single seed per save gives unknown spread. A measured zero means the repeats did not vary. The JSON also includes the sample SD of paired save differences and per-save changes.
- Is the mean difference unusual under exchangeable build labels? A two-sided paired sign-flip test flips all seeds of a save together. It enumerates up to 16 nonzero save differences, then uses 20,000 reproducible random draws with a plus-one correction. Holm adjustment covers the four metrics. Below 0.05 is evidence against equal performance under the test assumptions. Fewer than two saves gives unknown. A result above the cutoff does not establish equivalence.

Use genuinely independent starting saves. Multiple snapshots of one hero may be correlated. Furthest act is an ordinal summary. A large difference or fewer trips alone does not establish improvement.
