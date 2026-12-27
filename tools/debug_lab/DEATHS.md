# Phase 3 · Death analysis

Install patch 04 over Debug Lab patches 01 and 02. Patch 03 adds regression cases and is optional for this analysis. Python 3.10+ is sufficient for existing recordings. No rebuild is required.

From the repo root run

```sh
python3 -B tools/debug_lab/test_deaths.py
python3 -B tools/debug_lab/deaths.py checks-01 --out deaths-01
```

Use either a suite directory or a single recording such as checks-01/vex-cages/candidate. Choose a fresh output folder. The analyzer reads events.jsonl, detail.jsonl and run.json where present. It never launches the game. Native gear tests produce no recorder timeline and are excluded.

Open deaths-01/DEATHS.md for the run index, incident counts by difficulty and area, and individual reports. Open each linked local HTML file for playback. The viewer starts at detection. Step backward or scrub to the beginning to play the approach. deaths.json includes zero-based game IDs, the relative run path, the replay directory and individual evidence fields. The report displays game numbers starting at one.

## Interpretation

- The lead brain emits a death flag when it recognizes a death. A rising counter can locate a missed flag to the first available observation. A counter jump greater than one leaves the number of individually located incidents uncertain. Follower deaths and low HP alone do not produce incidents.
- A `flight` is the lead leaving the game at low life, reported the same way and counted apart from deaths.
- The rolling window contains up to 250 prior ticks plus detection at 25 Hz. It stops at changes of game, area or lead ID. The report samples at one-second offsets and key HP changes. Replay includes all available frames in that window.
- Largest drop is net HP change between successive observations, possibly over several ticks. Low HP means positive life at or below 25% of recorded maximum. Timing is relative to detection. Orders precede simulation and may never execute. Numeric operations are recorded command indices.
- Enemy lists are sampled, capped at 48 and limited to 24 cells. The report gives the most recent nonempty sample before detection. Ally count uses living, non-ghost party members within 45 cells on the same level at the preceding observation. The recorder does not identify killers or damage types.
- Counts pool recordings, including both sides of a comparison and any reruns. They are observations, not rates. Select a specific subdirectory for a narrower analysis.
- Exit 0 means analysis completed, including runs with deaths. Exit 2 means input or coverage errors. Read warnings before interpreting empty results. Short or sparse windows are labeled individually. Truncated final lines are ignored. Keep reports local because they include character names, positions and orders.
