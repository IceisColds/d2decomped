# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare matched hero__save__seed.log trials, one game per observation."""
import argparse
import json
import math
import re
import statistics
from collections import defaultdict
from pathlib import Path

if __package__:
    from . import area_report
else:
    import area_report

METRICS = ("exits_per_hour", "xp_per_minute", "deaths")
KILL = re.compile(r"\bkilled\b", re.I)
DEATH = re.compile(r"\bthe player died\b", re.I)


def read_game(path):
    deaths = 0

    def samples(stream):
        nonlocal deaths
        for line in stream:
            if line.endswith("\n"):
                deaths += bool(DEATH.search(line))
            # Keep the area parser's interval and transition rules. Only kill
            # records earn XP, and a longer objective is not Chicken.
            if not KILL.search(line):
                line = area_report.GAIN.sub("", line)
            sample = area_report.TICK.search(line)
            if sample:
                label = area_report.GAIN.sub("", sample[4]).strip()
                if label.startswith("Chicken") and label != "Chicken":
                    line = line[:sample.start(4)] + "_" + line[sample.start(4):]
            yield line

    with path.open(encoding="utf-8-sig", errors="replace") as stream:
        rows, _, warnings = area_report.parse(samples(stream))
    total = area_report.Totals()
    for row in rows.values():
        total.include(row)
    if not total.ticks:
        raise ValueError("no positive interval between complete samples")
    return dict(total.figures(), deaths=deaths), dict(warnings)


def load(folder):
    games, warnings = {}, []
    seen = set()
    for path in sorted(folder.iterdir()):
        if path.suffix.lower() != ".log":
            continue
        parts = path.stem.rsplit("__", 2)
        if len(parts) != 3 or not all(parts) or not parts[2].isdecimal():
            warnings.append(f"{path.name}: expected hero__save__seed.log")
            continue
        key = (parts[0], parts[1], int(parts[2]))
        if key in seen:
            raise ValueError(f"Duplicate game in {folder}: {key}")
        seen.add(key)
        try:
            games[key], notes = read_game(path)
        except (OSError, ValueError) as exc:
            warnings.append(f"{path.name}: {exc}")
            continue
        warnings.extend(f"{path.name}: {message} ({count})" for message, count in notes.items())
    if not games:
        warnings.append("no usable games")
    return games, warnings


def summary(games, keys):
    values = [games[key] for key in keys]
    return dict(games=len(keys), minutes=math.fsum(row["minutes"] for row in values),
                total_deaths=sum(row["deaths"] for row in values),
                **{name: statistics.fmean(row[name] for row in values) for name in METRICS})


def difference(first, second, keys, name):
    changes = [second[key][name] - first[key][name] for key in keys]
    mean = statistics.fmean(changes)
    error = statistics.stdev(changes) / math.sqrt(len(keys)) if len(keys) > 1 else None
    better = sum(change > 0 if name == "xp_per_minute" else change < 0 for change in changes)
    warning = None
    if error is None:
        warning = "standard error unavailable"
    elif mean == 0 and error == 0:
        warning = "no mean difference"
    elif abs(mean) < 2 * error:
        warning = "under 2 standard errors"
    return dict(mean_difference=mean, standard_error=error, better=better, warning=warning)


def compare(first, second):
    groups = defaultdict(list)
    for key in sorted(first.keys() & second.keys()):
        hero, save, _ = key
        for scope in ((None, None), (hero, None), (hero, save)):
            groups[scope].append(key)
    rows = []
    for (hero, save), keys in groups.items():
        rows.append(dict(hero=hero, save=save, pairs=len(keys),
                         warning="fewer than 8 pairs" if len(keys) < 8 else None,
                         baseline=summary(first, keys), candidate=summary(second, keys),
                         differences={name: difference(first, second, keys, name) for name in METRICS}))
    return dict(baseline_only=sorted(first.keys() - second.keys()),
                candidate_only=sorted(second.keys() - first.keys()), rows=rows)


def analyze(folders):
    games, warnings = load(folders[0])
    results = []
    for folder in folders[1:]:
        other, notes = load(folder)
        results.append(dict(folder=str(folder), warnings=notes, **compare(games, other)))
    return dict(baseline=str(folders[0]), warnings=warnings, comparisons=results,
                units="Equal game weight. Deaths per game. Differences are candidate minus baseline.")


def show(data):
    print("Baseline", data["baseline"], data["units"])
    for note in data["warnings"]:
        print("WARNING", note)
    for trial in data["comparisons"]:
        print("\nCandidate", trial["folder"])
        for note in trial["warnings"]:
            print("WARNING", note)
        for side in ("baseline_only", "candidate_only"):
            for hero, save, seed in trial[side]:
                print("Unpaired", side, hero, save, seed)
        if not trial["rows"]:
            print("No matched games")
        for row in trial["rows"]:
            print("\n", row["hero"] or "Overall", row["save"] or "", row["pairs"], "pairs", row["warning"] or "")
            for side in ("baseline", "candidate"):
                value = row[side]
                print(f"  {side}: {value['minutes']:.2f} min, {value['total_deaths']} deaths")
            for name, diff in row["differences"].items():
                error = diff["standard_error"]
                label = "n/a" if error is None else f"{error:.4g}"
                print(f"  {name}: {row['baseline'][name]:.4g} -> {row['candidate'][name]:.4g} "
                      f"delta {diff['mean_difference']:+.4g} SE {label} better {diff['better']}/{row['pairs']}",
                      diff["warning"] or "")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folders", type=Path, nargs="+")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    if len(args.folders) < 2:
        parser.error("Supply a baseline and at least one candidate")
    try:
        data = analyze(args.folders)
    except (ValueError, OSError) as exc:
        parser.error(str(exc))
    if args.json:
        print(json.dumps(data, allow_nan=False))
    else:
        show(data)


if __name__ == "__main__":
    main()
