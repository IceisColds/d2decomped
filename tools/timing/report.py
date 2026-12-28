# SPDX-License-Identifier: GPL-3.0-or-later
"""Summarize exclusive tick times. Use the first run as the reference."""
import argparse
import csv
import heapq
import json
from array import array
from collections import Counter, defaultdict
from pathlib import Path

LEGACY = "total pathfinding targets gear monster_ai missiles loot other".split()
FIELDS = LEGACY[:-1] + "world_tick snapshot brain party level_load other".split()
CONTEXT = "game tick area level monsters".split()


WORLD = {
    "restamp": "Look up rooms and update entry stamps for heroes, pets and every listed monster.",
    "crowd": "Build collision lists for drops, movement and nearby units.",
    "crowd_track": "Match collision pointers to unit IDs and rebuild references when lists move.",
    "collision": "Plan and follow player movement through the collision crowd, including turns.",
    "auras": "Apply monster and player auras and refresh displayed resistance changes.",
    "states": "Expire effects, apply damage over time, update buffs and regeneration.",
    "death_rings": "Register the unit visitor and record recent deaths by room across levels.",
    "foes": "Build combat target lists for both the AI and missile passes.",
    "monster_loop": "Check proximity, process visual effects, seed shots and credit reflected kills outside AI.",
    "combat": "Resolve hits, births, deaths, boss events and damage to heroes.",
    "missile_step": "Advance projectiles and resolve impacts outside the existing fire and missile_tick timers.",
    "rooms": "Activate rooms, spawn units and initialize newly visible entities.",
    "room_sweep": "Sweep idle rooms, step client rooms, expire ground items and reopen doors.",
    "objects": "Process traps, doors, object events, fissures and new objects.",
    "pets": "Resolve pet hits and turns, regeneration, reanimation and mercenary turns.",
    "messages": "Distribute announcements, update skill status and emit sound and screen effects.",
    "players": "Handle orders, interactions, pickups, companion pickups and travel.",
    "fighters": "Update fighters and raise golems.",
    "npcs": "Patrol, greet and alert NPCs here and on adjacent levels.",
    "quests": "Credit kills and advance post-combat quest state.",
}
SPLIT = FIELDS[:-1] + list(WORLD) + ["other"]
POPULATION = CONTEXT + ["living", "dead"]
# Nested diagnostics overlap the exclusive times. Never sum them into total.
LAY_FIELDS = (
    "retirements ring_creations relevel_direct relevel_secondary camp_rooms_ns sync_side_ns "
    "server_compose_ns client_compose_ns built_room_copies rebuild_initial rebuild_shrink "
    "rebuild_reorder rebuild_outside_removed rebuild_own_interleaved rebuild_outside_interleaved "
    "lays_completed lays_identical lay_probe_ns"
).split()
LAY_COLUMNS = LAY_FIELDS + ["sweep_" + key for key in LAY_FIELDS]
WORLD_FIELDS = ["world_tick", *WORLD]


class Samples:
    def __init__(self, fields, band):
        self.band = band
        self.groups = defaultdict(Counter)
        self.values = {k: array("Q") for k in fields}
        self.slowest = []

    def add(self, row, top):
        for k, values in self.values.items():
            values.append(row[k])
        if self.band and "living" in row:
            group = self.groups[row["area"], row["living"]//self.band, row["dead"]//self.band]
            group["ticks"] += 1
            for name in WORLD_FIELDS:
                group[name] += row[name]
        item = (row["total"], -row["tick"], row)
        if len(self.slowest) < top:
            heapq.heappush(self.slowest, item)
        elif item > self.slowest[0]:
            heapq.heapreplace(self.slowest, item)

    def summary(self):
        n = len(self.values["total"])
        stats = {}
        elapsed = sum(self.values["total"])
        for k, values in self.values.items():
            total = sum(values)
            stats[k] = dict(total_ms=total/1e6, mean_us=total/n/1000, share_pct=100*total/elapsed if elapsed else 0.0,
                            p95_us=sorted(values)[(95*n-1)//100]/1000)
        result = dict(ticks=n, timings=stats, slowest_ns=[r for _, _, r in sorted(self.slowest, reverse=True)])
        if "restamp" in stats:
            world = sum(stats[key]["total_ms"] for key in WORLD_FIELDS)
            result["world_mean_us"] = world*1000/n
            ranked = sorted(WORLD, key=lambda key: stats[key]["total_ms"], reverse=True)
            result["hotspots"] = [
                dict(name=key, description=WORLD[key], mean_us=stats[key]["mean_us"],
                     world_pct=100*stats[key]["total_ms"]/world)
                for key in ranked[:2] if stats[key]["total_ms"]
            ]
            if self.band:
                result["population"] = [
                    dict(area=area, living_min=live*self.band, dead_min=dead*self.band,
                         width=self.band, ticks=g["ticks"],
                         mean_us={key: g[key]/g["ticks"]/1000 for key in WORLD_FIELDS})
                    for (area, live, dead), g in sorted(self.groups.items())
                ]
        return result


def check_complete(path):
    # lab.py creates reproduce.json before launching the test and writes
    # performance.json only after the process has exited.
    folder = path.parent
    message = f"Incomplete tick file {path}. The run is still writing or was interrupted."
    if path.name == "ticks.csv":
        if (folder/"reproduce.json").exists() and not (folder/"performance.json").exists():
            raise ValueError(message)
        events = folder/"events.jsonl"
        if events.is_file():
            with events.open("rb") as stream:
                stream.seek(0, 2)
                stream.seek(max(0, stream.tell()-256))
                tail = stream.read().splitlines()
            if not tail or b'"end_tick"' not in tail[-1]:
                raise ValueError(message)
    with path.open("rb") as stream:
        if stream.seek(0, 2) == 0:
            raise ValueError(message)
        stream.seek(-1, 2)
        if stream.read() != b"\n":
            raise ValueError(message)


def analyze(folder, top=5, band=0):
    path = folder if folder.is_file() else folder/"ticks.csv"
    check_complete(path)
    games = []
    last = 0
    with path.open(encoding="utf-8", newline="") as source:
        reader = csv.DictReader(source)
        for context, fields in ((CONTEXT, LEGACY), (CONTEXT, FIELDS), (POPULATION, SPLIT)):
            if reader.fieldnames == context + fields or (
                fields == SPLIT and reader.fieldnames == POPULATION + SPLIT + LAY_COLUMNS
            ):
                break
        else:
            raise ValueError("Unexpected tick CSV header")
        overall, current = Samples(fields, band), Samples(fields, band)
        for i, raw in enumerate(reader):
            if None in raw or any(value in (None, "") for value in raw.values()):
                raise ValueError(f"Incomplete tick file {path} at row {i+2}")
            try:
                row = {key: int(v) for key, v in raw.items()}
            except ValueError as exc:
                raise ValueError(f"Invalid numeric field at row {i+2} in {path}") from exc
            if row["tick"] != i or row["game"] not in (last, last+1) or (not i and row["game"]):
                raise ValueError(f"Discontinuous tick or game at row {i+2}")
            if min(row.values()) < 0 or sum(row[k] for k in fields[1:]) != row["total"]:
                raise ValueError(f"Invalid accounting at tick {i}")
            if "living" in row and row["living"] + row["dead"] != row["monsters"]:
                raise ValueError(f"Inconsistent monster counts at tick {i}")
            if last != row["game"]:
                games.append(current.summary())
                current = Samples(fields, band)
                last = row["game"]
            overall.add(row, top)
            current.add(row, top)
    if not overall.values["total"]:
        raise ValueError(f"Incomplete tick file {path}. No completed ticks.")
    games.append(current.summary())
    result = dict(overall=overall.summary() if len(games)>1 else games[0], games=games)
    for file, key in (("run.json", "case"), ("performance.json", "header")):
        meta = path.parent/file
        if meta.is_file():
            try:
                data = json.loads(meta.read_text(encoding="utf-8"))
            except json.JSONDecodeError as exc:
                raise ValueError(f"Incomplete or invalid recording metadata in {meta}") from exc
            if data["status"] not in ("pass", "review") or data.get("ticks", result["overall"]["ticks"]) != result["overall"]["ticks"]:
                raise ValueError(f"Incomplete or inconsistent recording in {meta}")
            result[key] = data[key]
            if key == "case":
                result["focus"] = data.get("focus")
    return result


def comparison(before, after):
    for key in ("case", "header", "focus"):
        if before.get(key) != after.get(key):
            raise ValueError(f"Different {key} metadata. Choose matching runs.")
    changes = {}
    left, right = (r["overall"]["timings"] for r in (before, after))
    for k in left:
        if k not in right:
            continue
        if k == "other" and ("world_tick" in left) != ("world_tick" in right):
            continue
        if k == "world_tick" and ("restamp" in left) != ("restamp" in right):
            continue
        a, b = (r["overall"]["timings"][k] for r in (before, after))
        changes[k] = {field: b[field]-a[field] for field in a}
        changes[k]["mean_percent"] = 100*(b["mean_us"]/a["mean_us"]-1) if a["mean_us"] else None
    return changes


def show(summary, label):
    print(f"\n{label}  {summary['ticks']} ticks")
    print("Category        Total ms     Mean us      P95 us    Share")
    for name, data in summary["timings"].items():
        print(f"{name:14} {data['total_ms']:10.3f} {data['mean_us']:11.3f} {data['p95_us']:11.3f} {data['share_pct']:7.2f}%")
    if "hotspots" in summary:
        print(f"World work averages {summary['world_mean_us']:.3f} us including residual world_tick.")
        names = [entry["name"] for entry in summary["hotspots"]]
        for entry in summary["hotspots"]:
            print(f"  {entry['name']}  {entry['mean_us']:.3f} us/tick  "
                  f"{entry['world_pct']:.2f}% of world work  {entry['description']}")
        if names and summary["timings"]["world_tick"]["mean_us"] > summary["hotspots"][-1]["mean_us"]:
            print("Unassigned world_tick time exceeds a listed phase. The ranking covers named phases only.")
        if "population" in summary:
            print("Mean us by population at tick start. Compare within an area and living range.")
            print(" Area     Living       Dead    Ticks       World", *(f"{k:>14}" for k in names))
            for group in summary["population"]:
                live, dead, span = group["living_min"], group["dead_min"], group["width"]-1
                means = group["mean_us"]
                print(f"{group['area']:5} {f'{live}-{live+span}':>10} {f'{dead}-{dead+span}':>10}"
                      f" {group['ticks']:8} {sum(means.values()):11.3f}", *(f"{means[k]:14.3f}" for k in names))
    print("Slowest ticks")
    for r in summary["slowest_ns"]:
        counts = f"  living {r['living']}  dead {r['dead']}" if "living" in r else ""
        largest = max(summary["timings"].keys() - {"total"}, key=lambda key: (r[key], key))
        print(f"  Game {r['game']+1}  tick {r['tick']}  area {r['area']}  level {r['level']}  "
              f"monsters {r['monsters']}{counts}  {r['total']/1000:.3f} us  largest {largest} {r[largest]/1000:.3f} us")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("before", type=Path)
    p.add_argument("after", type=Path, nargs="?")
    p.add_argument("--top", type=int, default=5)
    p.add_argument("--population", type=int, metavar="WIDTH",
                   help="Group split timers by area and living/dead count ranges, e.g. 25")
    p.add_argument("--json", action="store_true")
    args = p.parse_args()
    if args.top < 1:
        p.error("Use --top 1 or higher")
    if args.population is not None and args.population < 1:
        p.error("Use --population 1 or higher")
    try:
        runs = [analyze(folder, args.top, args.population) for folder in (args.before, args.after) if folder]
        if args.population and any("population" not in run["overall"] for run in runs):
            raise ValueError("Population analysis needs recordings with living and dead counts.")
        delta = comparison(*runs) if args.after else None
    except (ValueError, OSError, KeyError, TypeError, OverflowError) as exc:
        p.error(str(exc))
    if args.json:
        print(json.dumps(dict(runs=runs, changes=delta), indent=2))
        return
    for tag, run in zip(("Reference","Candidate"), runs, strict=False):
        show(run["overall"], tag)
        if len(run["games"]) > 1:
            for i, game in enumerate(run["games"], 1):
                show(game, f"{tag} game {i}")
    if delta:
        if runs[0]["overall"]["timings"].keys() != runs[1]["overall"]["timings"].keys():
            print("Different timer schemas. Comparing only categories with unchanged definitions.")
        if not all("case" in r and "header" in r for r in runs):
            print("Warning: missing case/seed metadata. Check workloads manually.")
        if runs[0]["overall"]["ticks"] != runs[1]["overall"]["ticks"]:
            print("Different tick counts. Compare means and workload before interpreting totals.")
        print("\nCandidate minus reference · negative means faster")
        for name, d in delta.items():
            pct = d["mean_percent"]
            relative = f"{pct:+.2f}%" if pct is not None else "no baseline"
            direction = "faster" if d["mean_us"] < 0 else "slower" if d["mean_us"] > 0 else "unchanged"
            print(f"{name:14} total {d['total_ms']:+.3f} ms  mean {d['mean_us']:+.3f} us "
                  f"({relative})  p95 {d['p95_us']:+.3f} us  share {d['share_pct']:+.2f} pp  {direction}")


if __name__ == "__main__":
    main()
