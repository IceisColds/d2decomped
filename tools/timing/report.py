# SPDX-License-Identifier: GPL-3.0-or-later
"""Summarize exclusive tick times. Use the first run as the reference."""
import argparse
import csv
import heapq
import json
from array import array
from pathlib import Path

LEGACY = "total pathfinding targets gear monster_ai missiles loot other".split()
FIELDS = LEGACY[:-1] + "world_tick snapshot brain party level_load other".split()
CONTEXT = "game tick area level monsters".split()


class Samples:
    def __init__(self, fields):
        self.values = {k: array("Q") for k in fields}
        self.slowest = []

    def add(self, row, top):
        for k, values in self.values.items():
            values.append(row[k])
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
        return dict(ticks=n, timings=stats, slowest_ns=[r for _, _, r in sorted(self.slowest, reverse=True)])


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


def analyze(folder, top=5):
    path = folder if folder.is_file() else folder/"ticks.csv"
    check_complete(path)
    games = []
    last = 0
    with path.open(encoding="utf-8", newline="") as source:
        reader = csv.DictReader(source)
        fields = LEGACY if reader.fieldnames == CONTEXT+LEGACY else FIELDS
        overall, current = Samples(fields), Samples(fields)
        if reader.fieldnames != CONTEXT+fields:
            raise ValueError("Unexpected tick CSV header")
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
            if last != row["game"]:
                games.append(current.summary())
                current = Samples(fields)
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
    mixed = before["overall"]["timings"].keys() != after["overall"]["timings"].keys()
    # Legacy "other" contains the additional scopes. Only compare shared definitions.
    for k in (LEGACY[:-1] if mixed else before["overall"]["timings"]):
        a, b = (r["overall"]["timings"][k] for r in (before, after))
        changes[k] = {field: b[field]-a[field] for field in a}
        changes[k]["mean_percent"] = 100*(b["mean_us"]/a["mean_us"]-1) if a["mean_us"] else None
    return changes


def show(summary, label):
    print(f"\n{label}  {summary['ticks']} ticks")
    print("Category        Total ms     Mean us      P95 us    Share")
    for name, data in summary["timings"].items():
        print(f"{name:14} {data['total_ms']:10.3f} {data['mean_us']:11.3f} {data['p95_us']:11.3f} {data['share_pct']:7.2f}%")
    print("Slowest ticks")
    for r in summary["slowest_ns"]:
        largest = max(summary["timings"].keys() - {"total"}, key=lambda key: (r[key], key))
        print(f"  Game {r['game']+1}  tick {r['tick']}  area {r['area']}  level {r['level']}  "
              f"monsters {r['monsters']}  {r['total']/1000:.3f} us  largest {largest} {r[largest]/1000:.3f} us")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("before", type=Path)
    p.add_argument("after", type=Path, nargs="?")
    p.add_argument("--top", type=int, default=5)
    p.add_argument("--json", action="store_true")
    args = p.parse_args()
    if args.top < 1:
        p.error("Use --top 1 or higher")
    try:
        runs = [analyze(folder, args.top) for folder in (args.before, args.after) if folder]
        delta = comparison(*runs) if args.after else None
    except (ValueError, OSError, KeyError, TypeError, OverflowError) as exc:
        p.error(str(exc))
    if args.json:
        print(json.dumps(dict(runs=runs, changes=delta), indent=2))
        return
    for tag, run in zip(("Reference","Candidate"), runs):
        show(run["overall"], tag)
        if len(run["games"]) > 1:
            for i, game in enumerate(run["games"], 1):
                show(game, f"{tag} game {i}")
    if delta:
        if "other" not in delta:
            print("Different timer schemas. Comparing only common categories, excluding other.")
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
