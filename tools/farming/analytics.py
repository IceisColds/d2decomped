# SPDX-License-Identifier: GPL-3.0-or-later
"""Read persistent FarmStats v1 rows and optionally match first Grail pickups."""
import argparse
import json
import re
import shlex
from collections import Counter
from pathlib import Path

FIELDS = ("active_ms", "completed_ms", "fastest_ms", "runs", "deaths", "exits",
          "xp", "gold", "uniques", "sets", "high_runes", "rings", "three", "four", "five", "six")
LEVELS = ("Normal", "Nightmare", "Hell")
NAMES = dict(countess="Countess", andariel="Andariel", tunnels="Ancient Tunnels",
             kurast="Lower Kurast", mephisto="Mephisto", chaos="Chaos Sanctuary",
             eldritch="Eldritch / Shenk", pindle="Pindleskin", baal="Baal",
             chaosbaal="Chaos and Baal", cows="Secret Cow Level", leveling="Leveling")


def read_stats(path, warnings):
    # Match userdir::load_cfg. A later value replaces even a valid earlier one.
    values = {}
    for number, line in enumerate(path.read_text(encoding="utf-8-sig").splitlines(), 1):
        key, separator, value = line.partition("=")
        key = key.strip()
        if separator and key.startswith("v1.") and not key.endswith(".all"):
            values[key] = number, value.split()
    rows = {}
    for key, (number, parts) in values.items():
        match = re.fullmatch(r"v1\.([0-9a-fA-F]+)\.([012])\.([^.\s]{1,62})", key)
        try:
            if not match or len(parts) != len(FIELDS):
                raise ValueError
            leader, difficulty, target = match.groups()
            hero = bytes.fromhex(leader).decode("utf-8")
            if not hero.isprintable() or any(not re.fullmatch(r"[+-]?[0-9]+", part) for part in parts):
                raise ValueError
            totals = dict(zip(FIELDS, map(int, parts), strict=True))
            if any(abs(value) > 10**15 or (value < 0 and name != "xp") for name, value in totals.items()):
                raise ValueError
            if not totals["fastest_ms"] <= totals["completed_ms"] <= totals["active_ms"]:
                raise ValueError
        except ValueError:
            warnings.append(f"Skipped invalid statistics line {number}")
            continue
        rows[hero, int(difficulty), target] = totals
    return rows


def first_finds(folder, warnings):
    counts = Counter()
    unknown = 0
    tagged = False
    for mode in ("classic-sc", "classic-hc", "expansion-sc", "expansion-hc"):
        path = folder / f"grail-{mode}.log"
        if not path.is_file():
            continue
        first = {}
        for number, line in enumerate(path.read_text(encoding="utf-8-sig").splitlines(), 1):
            if not line.strip():
                continue
            try:
                fields = shlex.split(line)
                if len(fields) not in (9, 11):
                    raise ValueError
                quality, index, code, name, ethereal, millis, difficulty, _, _ = fields[:9]
                if (quality not in ("5", "7") or int(index) < 0 or ethereal not in ("0", "1")
                        or difficulty not in ("0", "1", "2") or int(millis) <= 0):
                    raise ValueError
                key = quality, int(index), code, name
                leader, route = fields[9:] if len(fields) == 11 else ("", "")
                tagged |= len(fields) == 11
                prefix, _, target = route.partition(".")
                owner = (leader, int(difficulty), target) if leader and prefix == difficulty and target else None
                if key not in first or int(millis) < first[key][0]:
                    first[key] = int(millis), owner
            except ValueError:
                warnings.append(f"Skipped invalid {path.name} line {number}")
        for _, owner in first.values():
            if owner:
                counts[owner] += 1
            else:
                unknown += 1
    if unknown:
        warnings.append(f"{unknown} first finds lack a recorded farming route (manual or older records).")
    return counts, tagged


def report(path):
    warnings = []
    stats = read_stats(path, warnings)
    finds, tagged = first_finds(path.parent, warnings)
    if not tagged:
        warnings.append("Grail attribution unavailable. No route-tagged history found.")
    unmatched = sum(count for key, count in finds.items() if key not in stats)
    if unmatched:
        warnings.append(f"{unmatched} first finds have no matching statistics row.")
    rows = []
    for (hero, difficulty, target), totals in sorted(stats.items()):
        rows.append(dict(hero=hero, difficulty=LEVELS[difficulty], target=NAMES.get(target, target),
                         key=target, grail=finds[hero, difficulty, target] if tagged else None, **totals))
    if not rows:
        warnings.append("No valid target history found.")
    return dict(rows=rows, warnings=warnings)


def render(data):
    template = Path(__file__).with_name("dashboard.html").read_text(encoding="utf-8")
    return template.replace("/*REPORT_DATA*/", json.dumps(data).replace("<", r"\u003c"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stats", type=Path, help="Path to autopilot-stats.cfg")
    parser.add_argument("--out", type=Path, default=Path("farming.html"))
    args = parser.parse_args()
    if args.out.suffix.lower() != ".html" or args.out.resolve() == args.stats.resolve():
        parser.error("Choose a separate .html output file")
    try:
        data = report(args.stats)
        args.out.write_text(render(data), encoding="utf-8")
    except (OSError, UnicodeError) as error:
        parser.error(str(error))
    print(f"{args.out}: {len(data['rows'])} rows")
    for warning in data["warnings"]:
        print(warning)


if __name__ == "__main__":
    main()
