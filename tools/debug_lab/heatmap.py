# SPDX-License-Identifier: GPL-3.0-or-later
"""Offline progression heatmap for Debug Lab runs."""
import argparse
import json
import re
from bisect import bisect_right
from collections import Counter
from pathlib import Path

import deaths
import lab

HZ = 25
STALLS = {"combat_stall", "travel_stall", "objective_stall"}
DIFFICULTIES = ("Normal", "Nightmare", "Hell")


def area_names():
    header = lab.HERE.parents[1] / "components/rules/world/level_ids.hpp"
    if not header.exists():
        return {}
    names = re.findall(r"^inline constexpr int k(\w+) = (\d+);", header.read_text(encoding="utf-8"), re.M)
    return {int(i): re.sub(r"(?<=[a-z])(?=[A-Z0-9])", " ", name) for name, i in names}


def aggregate(rows, names):
    areas = {}
    previous = current = last_location = None
    lead = None
    for f in rows:
        t, area, diff, game = (f[k] for k in ("tick", "area", "difficulty", "game"))
        if any(type(n) is not int or n < 0 for n in (t, area, diff, game)) or diff > 2:
            raise ValueError("Invalid location or tick")
        hero = f["heroes"][0]
        if lead is None:
            lead = {k: hero[k] for k in ("name", "class", "level")}
        if previous:
            # The earlier observation owns its tick and at most one sample period.
            gap = t - previous["tick"]
            if gap <= 0:
                raise ValueError("Non-increasing ticks")
            credit(current, previous, min(gap, HZ))
        key = f"{diff}/{area}"
        if key not in areas:
            areas[key] = dict(area=area, name=names.get(area, f"Area {area}"), difficulty=DIFFICULTIES[diff],
                              act=bisect_right([1, 40, 75, 103, 109], area), ticks=0, visits=0,
                              deaths=0, stalls=0, phases=Counter(), objectives=Counter(),
                              first=t, longest=0, alerts=[])
        current = areas[key]
        location = (game, diff, area)
        if not previous or location != last_location or gap > HZ:
            current["visits"] += 1
            current["arrival"] = t
        last_location = location
        flags = set(f["flags"])
        lost = max(int("death" in flags), f["deaths"] - previous["deaths"] if previous else 0)
        current["deaths"] += lost
        alerts = sorted(flags & STALLS)
        current["stalls"] += len(alerts)
        if lost:
            alerts.append("death")
        if alerts:
            current["alerts"].append(dict(tick=t, game=game+1, signals=alerts))
        previous = f
    if not previous:
        raise ValueError("No observations")
    credit(current, previous, 1)
    return dict(hero=lead, end_level=hero["level"], areas=areas, observed=sum(a["ticks"] for a in areas.values()))


def credit(area, frame, length):
    area["ticks"] += length
    area["phases"][frame["phase"]] += length
    area["objectives"][frame["objective"]] += length
    elapsed = frame["tick"] + length - area["arrival"]
    if elapsed > area["longest"]:
        area.update(longest=elapsed, start=area["arrival"], game=frame["game"]+1)


def read_run(folder, names):
    meta = {}
    run = aggregate(deaths.frames(folder, meta), names)
    if meta.get("schema") != 1 or meta.get("tick_ms") != 40:
        raise ValueError("Expected schema 1 at 25 Hz")
    end = meta.get("end_tick")
    if type(end) is not int or end < meta["last_observation"]:
        raise ValueError("Missing or inconsistent end marker")
    info = lab.load(folder / "run.json") if (folder / "run.json").exists() else {}
    if info and info["status"] != "pass":
        raise ValueError(f"Process status {info['status']}")
    run.update(seed=meta["seed"], scenario=meta["scenario"], missing=end+1-run["observed"],
               case=info.get("case"), focus=info.get("focus"))
    return run


def pair_runs(runs):
    for path, run in runs.items():
        if Path(path).name != "candidate":
            continue
        other = str(Path(path).with_name("baseline"))
        base = runs.get(other)
        if not base or not run["case"] or any(run[k] != base[k] for k in ("case", "scenario", "seed", "focus")):
            continue
        if run["missing"] or base["missing"] or run["hero"]["class"] != base["hero"]["class"]:
            continue
        run["baseline"] = other
        for key, area in run["areas"].items():
            if key in base["areas"]:
                area["delta"] = area["ticks"] - base["areas"][key]["ticks"]


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args(argv)
    folders = sorted({p.parent for name in ("events.jsonl", "run.json") for p in args.root.rglob(name)})
    if not folders or args.out.exists():
        parser.error("Choose a recording or suite and a fresh output directory")
    names = area_names()
    runs, excluded = {}, {}
    for folder in folders:
        path = str(folder.relative_to(args.root)) if folder != args.root else folder.name
        try:
            runs[path] = read_run(folder, names)
        except (OSError, TypeError, ValueError, KeyError, IndexError, AttributeError) as exc:
            excluded[path] = str(exc)
    pair_runs(runs)
    payload = dict(runs=runs, excluded=excluded, hz=HZ)
    args.out.mkdir(parents=True)
    lab.save(args.out / "heatmap.json", payload)
    template = (lab.HERE / "heatmap.html").read_text(encoding="utf-8")
    data = json.dumps(payload, ensure_ascii=True).replace("<", "\\u003c")
    (args.out / "index.html").write_text(template.replace("__DATA__", data), encoding="utf-8")
    missing = sum(r["missing"] for r in runs.values())
    print(args.out / "index.html", len(runs), "runs,", len(excluded), "excluded,", missing, "unassigned ticks")
    return 2 if excluded or missing else 0


if __name__ == "__main__":
    raise SystemExit(main())
