# Starting from saves

`lab_solo` and `lab_party` start from new characters. `lab_saved` starts from a folder of `.d2s` files, so a game that
only goes wrong at level 60 in Hell needs no warm-up. The folder is only read. Use copies kept for testing, not the
folder you play from.

Build target `lab_saved` (part of `debug_lab`), then write a matrix over the folders you want and run it as any other:

```sh
python3 tools/debug_lab/lab.py saves ~/test-saves/solo --match frVex --minutes 30 --seeds 4660 8128 --out vex.json
python3 tools/debug_lab/lab.py run --bin build-lab/debug-lab/bin --matrix vex.json --out vex-01
```

Each folder with `.d2s` files in it is one case a seed: one hero alone, or a party of up to eight with the first by name
leading. By hand, `lab_saved <folder> <minutes> <seed> [lead=<name>] [out=<new folder>]`: `lead=` picks another leader,
`out=` writes the heroes as they are at the end to a folder that mustn't exist yet, to start the next run from.

`--against` compares two builds from the same saves and seeds. A save holds the character, not the game: the monsters,
the map's cleared parts and the brain's memory start new, as when a player loads it. A save's path is written to
`reproduce.json` and `run.json`, so read those before you share a recording.
