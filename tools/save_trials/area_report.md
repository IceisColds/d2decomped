# Area report

Run from the repository root with Python 3.10 or later.

    python tools/save_trials/area_report.py logs
    python tools/save_trials/area_report.py baseline trial --full
    python tools/save_trials/area_report.py baseline trial another --json > areas.json
    python -m unittest discover -s tools/save_trials -p "test_*.py"

Each folder contains one text file per game. Use Hero__save__seed.log or .txt
(e.g. Vex__hell80__42.log). For arbitrary names supply games.csv in that
folder. If present it lists exactly the files to use. Use stable save IDs
(prefer save_sha256 instead of save), decimal seeds, and optional numeric diff.

    file,hero,save,seed,diff
    a.log,Vex,hell80,42,2

For one folder alone, unmatched filenames use the file stem as hero.
Do not mix difficulties without diff metadata. A numeric diff between area
and objective overrides the manifest. No game files are read.

At 25 ticks/s each complete sample owns the time until the next. There is
no extrapolation. A final line without a newline is ignored with a warning.
XP goes to the latest sample including one on the same line. Chicken keeps
the last non-Chicken objective (unknown at game start) and uses the reported
area. A continuous Chicken sequence counts once. REPEAT counts games with
at least two spells in the same area and difficulty. A spell needs three
or more exits. Consecutive exits up to and including 20 minutes apart
belong together. A longer gap starts another spell. Town trips and exits
in other areas do not reset the clock for this area.

POOR compares pooled rates at the same hero and difficulty after 15 minutes,
requiring lower XP/min and at least triple the exit rate (any positive rate
if elsewhere has zero). WEAK means under four games. Missing rates are null.
Each later folder is compared to the first on matching save and seed with
positive time in both for the row. Exclusions include missing visits.
Paired means weight saves equally. The Holm adjustment covers the three
metrics within each row, not all areas. Treat flags as exploratory.

Text starts with flagged areas in each batch, highest exits/hour first
(total exits break ties), then overall paired results for all heroes.
Use --full for detailed rows including per-area comparisons. JSON always
includes all rows. In comparisons, a null hero denotes all heroes and a
null area denotes the overall row. Each save still has equal weight after
averaging its matched seeds. Difficulties stay separate. A batch warning
indicates games where unknown difficulty may pool multiple difficulties.
