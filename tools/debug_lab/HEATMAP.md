# Phase 4 · Progression heatmap

Use patch 05 after 01, 02 and 04. It shares the death analyzer's streaming reader. Regression patch 03 is optional. Analysis uses Python 3.10+ and the standard library. Existing recordings need no rebuild.

From the repository root run

```sh
python3 -B tools/debug_lab/test_heatmap.py
python3 -B tools/debug_lab/heatmap.py checks-01 --out heat-01
```

Open heat-01/index.html locally. The file contains the data and controls. Keep reports local because they include hero names, relative folder names and case arguments. heatmap.json holds the same measurements in ticks at 25 Hz. All source recordings stay unchanged.

## Finding a problem

1. Start with **Stall alerts** to find repeated combat, travel and objective warnings. Pick a cell to see its game numbers and incident ticks. The detail panel also lists the longest visit, objectives and phase totals. Use the Debug Lab viewer with a specific tick to investigate.
2. Compare **Time in area** with **Longest visit** and **Visits**. A high total can reflect many trips. Check travel, town, combat and recovery estimates individually. The hero filter uses the lead class. Party followers are not measured separately.
3. Choose **Time vs baseline**. Amber indicates additional simulated time and teal indicates less. Each cell is candidate time minus baseline time for one shared area and difficulty. Only sibling baseline and candidate folders with complete coverage, matching case metadata, focus, scenario, seed and lead class qualify. Keep both builds on the same settings and data. An earlier death can shorten an area visit. Timing alone does not establish a regression.

## Accounting

Each column represents a recording, including reruns under the supplied root. Use a narrow input folder to avoid weighting repeated runs unintentionally. Areas rank by the mean across recordings that reached them. A dash means no eligible observation. In comparison mode totals reflect candidate observations for matched areas only. Colors scale to the largest visible magnitude.

The analyzer merges events and detail frames by tick. Each frame owns its tick through the tick before the next observation, capped at 25 ticks. The final frame contributes one tick. Recorded phase changes between samples may be missed. An area, difficulty or game change starts a visit. A longer sampling gap splits visits and leaves excess ticks unassigned. Named locations come from the repository's level_ids.hpp. Other locations use numeric IDs.

Exit 0 means the selected recordings were analyzed without unassigned ticks. Exit 2 indicates a usage problem, excluded recording or unassigned time. Check the warning above the matrix. A missing end marker, unsuccessful process or conflicting frames excludes the recording. No-recorder native gear tests are outside the matrix. Counts reflect observed lead deaths and recorder alerts. Multiple flags at a tick count separately.
