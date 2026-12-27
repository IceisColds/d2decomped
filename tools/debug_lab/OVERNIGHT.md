# Phase 5 · Overnight dashboard

Apply patch 06 after Debug Lab patches 01 through 05. The dashboard uses Python 3.10+ and a local browser. Reporting works on existing recordings without a rebuild. Use only trusted local inputs. Reports include names, subfolder paths, case arguments and replay observations.

## Review an existing batch

From the repository root choose a fresh destination. Point the command at one recording, a suite, or a parent folder of related runs.

```sh
python3 -B tools/debug_lab/overnight.py report checks-01 --out review-01
```

Open review-01/index.html. Keep the whole report directory together for the progression heatmap, death report and individual HTML replays. dashboard.json holds the dashboard data. Recording folders need their original events.jsonl and any detail.jsonl. Leave run.json, reproduce.json, performance.json, checkpoints.json and games.json in place for build comparisons. Regression results come from results.json under the input root. The reader includes nested reruns, so select the input root carefully.

## Launch a batch manually

Follow README.md for the separate instrumented build and data settings. Start with a short trial.

```sh
python3 -B tools/debug_lab/overnight.py run --bin build-lab/debug-lab/bin \
  --seeds 4660 --minutes 2 --out trial-01
```

For the full paired batch including all eight regression checks, build both worktrees with identical lab versions and the two test targets in REGRESSION.md. Adjust the test executable paths for multi-configuration generators.

```sh
python3 -B tools/debug_lab/overnight.py run --bin build-lab/debug-lab/bin \
  --against ../baseline/build-lab/debug-lab/bin --checks \
  --tests build-lab/tests --against-tests ../baseline/build-lab/tests \
  --out night-01 --label "Overnight comparison"
```

Open night-01/report/index.html. Omit --against and --against-tests for one build. Omit --checks to skip the separate regression suite. Each command runs once in the foreground. No schedule, uploads or cleanup are installed.

The default matrix runs the seven class presets with seeds 4660, 8128 and 17489 for 330 simulated minutes each. These are fresh solo runs. The harness names each lead Pilot. No personal saves or special starting acts are selected. Change budgets with --minutes and --seeds. The default --timeout is 14400 wall seconds per process. Jobs run sequentially, with baseline first for each pair. There is no total overnight deadline. Estimate runtime and disk space from the trial before a full run.

plan.json lists expected jobs. progress.json updates after each matrix process. After an interruption, use report on the batch root with a new destination for a partial review. This does not resume interrupted jobs. Missing planned runs and checks, shortened recordings, skipped tests and incompatible comparisons produce incomplete coverage.

## Reading the dashboard

The default view shows candidate matrix recordings when present. Switch groups to see additional probes. Counts and sorting reflect the current filters. The overall status, regression section and linked reports span the entire input. Select a row for alerts, time spent in the busiest area, level changes, death links and paired differences. The first changed sample can precede or follow the bug. Baseline timing and progress vary with route and survival. Interpret flagged rows as leads. Raw recordings without performance summaries provide fewer alert details.

Exit 0 means no failed checks or paired flags, even when alerts warrant review. Exit 1 indicates failed checks or potential paired regressions. Exit 2 takes precedence for coverage or input errors. The solo diagnostic path does not enforce the project's default smoke assertions. Keep the normal tests in place.
