# SPDX-License-Identifier: GPL-3.0-or-later
"""Report emergency exits and experience rates for one or more batches of game logs."""
import argparse
import csv
import json
import re
import sys
from collections import Counter, defaultdict
from dataclasses import dataclass
from pathlib import Path

if __package__:
    from . import batches
else:
    import batches

MINUTE = 25 * 60
SPELL_GAP = 20 * MINUTE
TICK = re.compile(r"\bTick\s+(\d+)\s+level\s+\d+\s+area\s+(\d+)\b(.*?)\bobjective\s+(.+)", re.I)
DIFF = re.compile(r"\bdiff(?:iculty)?\s+(\d+)", re.I)
GAIN = re.compile(r"\(\+(\d+(?:,\d{3})*)\s+exp\)", re.I)
METRICS = ("minutes", "exits_per_hour", "xp_per_minute")


@dataclass
class Totals:
    ticks: int = 0
    exits: int = 0
    xp: int = 0

    def include(self, other):
        self.ticks += other.ticks
        self.exits += other.exits
        self.xp += other.xp

    def figures(self):
        return dict(minutes=self.ticks / MINUTE, exits=self.exits, xp=self.xp,
                    exits_per_hour=self.exits * 60 * MINUTE / self.ticks if self.ticks else None,
                    xp_per_minute=self.xp * MINUTE / self.ticks if self.ticks else None)


def parse(lines, difficulty=None):
    """Close an interval at the next complete sample. Track spells by exit time across town restarts."""
    rows = defaultdict(Totals)
    last, current, objective = None, None, "(unknown)"
    chicken = False
    last_exit = {}
    streak, spells = Counter(), Counter()
    warnings = Counter()
    for number, line in enumerate(lines, 1):
        if not line.endswith(("\n", "\r")):
            warnings["ignored unfinished final line"] += 1
            break
        match = TICK.search(line)
        if match:
            tick, area = int(match[1]), int(match[2])
            if last is not None:
                if tick < last:
                    raise ValueError(f"tick moved backwards on line {number}")
                duration = tick - last
                if duration:
                    rows[current].ticks += duration
            last = tick
            found = DIFF.search(match[3])
            if found:
                difficulty = int(found[1])
            label = GAIN.sub("", match[4]).strip()
            leaving = label.startswith("Chicken")
            if not leaving:
                objective = label or "(unknown)"
            current = (difficulty, area, objective)
            if leaving and not chicken:
                rows[current].exits += 1
                key = current[:2]
                if key not in last_exit or tick - last_exit[key] > SPELL_GAP:
                    streak[key] = 0
                last_exit[key] = tick
                streak[key] += 1
                if streak[key] == 3:
                    spells[key] += 1
            chicken = leaving
        for gain in GAIN.finditer(line):
            if current is None:
                warnings["XP before first sample"] += 1
            else:
                rows[current].xp += int(gain[1].replace(",", ""))

    repeats = {key for key, count in spells.items() if count >= 2}
    if last is None:
        warnings["no complete samples"] += 1
    return rows, repeats, warnings


def inputs(folder):
    manifest = folder / "games.csv"
    if manifest.exists():
        with manifest.open(encoding="utf-8-sig", newline="") as stream:
            for row in csv.DictReader(stream):
                path = (folder / row["file"]).resolve()
                if not path.is_relative_to(folder.resolve()):
                    raise ValueError(f"File outside {folder}")
                save = (row.get("save_sha256") or row.get("save") or "").strip()
                if not save or not row["hero"].strip():
                    raise ValueError(f"Missing hero or save in {manifest}")
                yield path, row["hero"].strip(), save, int(row["seed"]), int(row["diff"]) if row.get("diff") else None
        return
    for path in sorted(folder.iterdir()):
        if path.is_file() and path.suffix.lower() in (".txt", ".log"):
            parts = path.stem.rsplit("__", 2)
            if len(parts) == 3 and parts[-1].isdigit():
                yield path, parts[0], parts[1], int(parts[2]), None
            else:
                yield path, path.stem, None, None, None


def batch(folder, require_keys):
    games, files, warnings = {}, set(), []
    for path, hero, save, seed, difficulty in inputs(folder):
        if require_keys and not save:
            raise ValueError(f"Need hero__save__seed.log or games.csv for {path}")
        key = (save or path.name, seed)
        if key in games or path.resolve() in files:
            raise ValueError(f"Duplicate file or save and seed in {folder}: {path}")
        files.add(path.resolve())
        with path.open(encoding="utf-8-sig", errors="replace") as stream:
            try:
                rows, repeats, notes = parse(stream, difficulty)
            except ValueError as error:
                raise ValueError(f"{path}: {error}") from error
        warnings.extend(f"{path.name} {note}" for note in notes)
        totals = defaultdict(Totals)
        for (diff, area, objective), values in rows.items():
            for scope in ((hero, diff, area, objective), (hero, diff, area, None), (hero, diff, None, None)):
                totals[scope].include(values)
        games[key] = hero, totals, repeats
    if not games:
        raise ValueError(f"No game logs in {folder}")
    unknown = sum(any(scope[1] is None for scope in totals) for _, totals, _ in games.values())
    if unknown:
        warnings.insert(0, f"Unknown difficulty in {unknown} game(s). Areas may mix Normal, Nightmare and Hell.")
    return games, warnings


def scopes(games, *, all_heroes=False):
    result = defaultdict(dict)
    for key, (_, totals, _) in games.items():
        for scope, values in totals.items():
            result[scope][key] = values
            # Each game has one hero. Reuse its subtotals once, before pairing by save.
            if all_heroes and scope[3] is None:
                result[None, scope[1], scope[2], None][key] = values
    return result


def sample(count):
    return dict(games=count, weak=count < 4)


def identify(scope):
    return dict(zip(("hero", "diff", "area", "objective"), scope, strict=True))


def aggregate(values):
    total = Totals()
    for value in values.values():
        total.include(value)
    return total


def order(scope):
    return tuple("" if part is None else str(part) for part in scope)


def summarize(games):
    grouped = scopes(games)
    result = []
    for scope in sorted(grouped, key=order):
        hero, diff, area, objective = scope
        contributions = grouped[scope]
        total = aggregate(contributions)
        row = dict(**identify(scope), **sample(len(contributions)), **total.figures())
        if area is not None and objective is None:
            overall = aggregate(grouped[hero, diff, None, None])
            other = Totals(overall.ticks-total.ticks, overall.exits-total.exits, overall.xp-total.xp)
            other_games = sum(value.ticks > contributions.get(key, Totals()).ticks
                              for key, value in grouped[hero, diff, None, None].items())
            row["elsewhere"] = dict(**sample(other_games), **other.figures())
            row["poor_weak"] = row["weak"] or other_games < 4
            row["poor"] = bool(total.ticks >= MINUTE*15 and other.ticks and total.exits
                               and total.exits*other.ticks >= 3*other.exits*total.ticks
                               and total.xp*other.ticks < other.xp*total.ticks)
            repeats = sum((diff, area) in games[key][2] for key in contributions)
            if repeats:
                row["repeats"] = sample(repeats)
        result.append(row)
    return result


def paired(reference, candidate):
    common = reference.keys() & candidate.keys()
    for key in common:
        if reference[key][0] != candidate[key][0]:
            raise ValueError(f"Different hero for {key}")
    left, right = scopes(reference, all_heroes=True), scopes(candidate, all_heroes=True)
    output = []
    for scope in sorted(left.keys() | right.keys(), key=order):
        first, second = left.get(scope, {}), right.get(scope, {})
        pairs = defaultdict(list)
        for key in sorted(first.keys() & second.keys()):
            if first[key].ticks and second[key].ticks:
                pairs[key[0]].append(tuple(dict(seed=key[1], **side[key].figures()) for side in (first, second)))
        count = sum(map(len, pairs.values()))
        metrics = batches.paired_metrics(pairs, METRICS)[0] if count else {}
        output.append(dict(**identify(scope), **sample(count), saves=len(pairs), metrics=metrics,
                           reference_excluded=len(first)-count, candidate_excluded=len(second)-count))
    return dict(**sample(len(common)), rows=output,
                unmatched=[dict(save=key[0], seed=key[1], only="reference" if key in reference else "candidate")
                           for key in sorted(reference.keys() ^ candidate.keys())])


def describe(row):
    text = row["hero"] or "All heroes"
    if row["diff"] is not None:
        text += f" diff {row['diff']}"
    if row["area"] is not None:
        text += f" area {row['area']}"
    if row["objective"] is not None:
        text += f" / {row['objective']}"
    return text


def count_text(row):
    return f"{row['games']} games" + (" WEAK" if row["weak"] else "")


def number(value):
    return "-" if value is None else f"{value:.4g}"


def figures(row):
    return (f"{count_text(row)}  {row['minutes']:.2f} min  {row['exits']} exits  "
            f"{number(row['exits_per_hour'])}/h  {number(row['xp_per_minute'])} XP/min")


def severity(row):
    rate = row["exits_per_hour"]
    return (rate if rate is not None else -1, row["exits"])


def show(report, full=False):
    for batch_row in report["batches"]:
        print(f"\n{batch_row['name']}  {count_text(batch_row)}")
        for warning in batch_row["warnings"]:
            print("Warning", warning)
        flagged = [row for row in batch_row["rows"] if row.get("poor") or row.get("repeats")]
        if not flagged:
            print("No POOR or REPEAT areas")
        for row in sorted(flagged, key=severity, reverse=True):
            flags = []
            if row["poor"]:
                flags.append(f"POOR (elsewhere {count_text(row['elsewhere'])})")
            if row.get("repeats"):
                flags.append(f"REPEAT ({count_text(row['repeats'])})")
            print(*flags, describe(row), figures(row))

    for pair in report["comparisons"]:
        print(f"\n{pair['reference']} -> {pair['candidate']}  {count_text(pair)} matched"
              f"  {len(pair['unmatched'])} unmatched")
        for row in pair["rows"]:
            if row["hero"] is not None or row["area"] is not None:
                continue
            show_comparison(row)

    if full:
        print("\nFull details")
        show_details(report)


def show_details(report):
    for batch_row in report["batches"]:
        print(f"\n{batch_row['name']}  {count_text(batch_row)}")
        for row in batch_row["rows"]:
            print(describe(row), figures(row))
            if row.get("poor"):
                print("  POOR", "WEAK" if row["poor_weak"] else "", "vs elsewhere", figures(row["elsewhere"]))
            if row.get("repeats"):
                print("  REPEAT", count_text(row["repeats"]))
    for pair in report["comparisons"]:
        print(f"\n{pair['reference']} -> {pair['candidate']}  {count_text(pair)} matched")
        for missing in pair["unmatched"]:
            print("Unmatched", missing["only"], missing["save"], missing["seed"])
        for row in pair["rows"]:
            show_comparison(row)


def show_comparison(row):
    print(describe(row), count_text(row), f"paired across {row['saves']} saves")
    if row["reference_excluded"] or row["candidate_excluded"]:
        print("  Excluded games (before / after)", row["reference_excluded"], row["candidate_excluded"])
    for metric, result in row["metrics"].items():
        print(f"  {metric}  {count_text(row)}  {number(result['before'])} -> {number(result['after'])}"
              f"  delta {number(result['delta'])}  game SD {number(result['game_sd'])}"
              f"  Holm p {number(result['holm_p'])}")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folders", nargs="+", type=Path)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--full", action="store_true", help="append all text rows (JSON always includes them)")
    args = parser.parse_args(argv)
    report = dict(batches=[], comparisons=[])
    baseline = None
    try:
        for folder in args.folders:
            games, warnings = batch(folder, len(args.folders) > 1)
            report["batches"].append(dict(name=str(folder), **sample(len(games)),
                                          warnings=warnings, rows=summarize(games)))
            if baseline is None:
                baseline = games
            else:
                report["comparisons"].append(dict(reference=str(args.folders[0]), candidate=str(folder),
                                                  **paired(baseline, games)))
    except (ValueError, OSError, KeyError, TypeError, AttributeError, csv.Error, OverflowError) as error:
        parser.error(str(error))
    if args.json:
        print(json.dumps(report, indent=2, allow_nan=False))
    else:
        show(report, args.full)
    return 0


if __name__ == "__main__":
    sys.exit(main())
