# SPDX-License-Identifier: GPL-3.0-or-later
"""Summarize 75 ticks immediately preceding each recorded Chicken decision."""
import argparse
import csv
import json
from collections import Counter, defaultdict, deque
from pathlib import Path

TYPES = ("physical", "magic", "fire", "lightning", "cold", "poison")
FIELDS = (*TYPES, "drain", "other")
PACK = {"champion", "unique", "superunique", "minion"}
WINDOW = 75


def windows(path):
    history = defaultdict(deque)
    previous = (-1, -1)
    with path.open(encoding="utf-8-sig", newline="") as stream:
        for row in csv.DictReader(stream):
            game, tick = int(row["game"]), int(row["tick"])
            if (game, tick) < previous:
                raise ValueError(f"Out of order hits in {path}")
            if previous[0] != game:
                history.clear()
            previous = game, tick
            recent = history[row["hero_id"], row["hero"], row["difficulty"]]
            while recent and int(recent[0]["tick"]) < tick - WINDOW:
                recent.popleft()
            if row["event"] == "exit":
                yield row, [entry for entry in recent if int(entry["tick"]) < tick]
                recent.clear()
            else:
                recent.append(row)


def summarize(rows, attacks, hero):
    totals, attackers = Counter(), Counter()
    damage = pack = immune = unknown = lost = largest = count = 0
    for row in rows:
        lost += int(row["lost"])
        parts = {name: int(row[name]) for name in FIELDS}
        totals.update(parts)
        amount = sum(parts.values())
        damage += amount
        if row["event"] in ("hit", "object", "crush"):
            count += 1
            largest = max(largest, amount)
        if amount <= 0:
            continue
        label = f"{row['type']} ({row['boss']})" if int(row["type"]) >= 0 else "unattributed"
        attackers[label] += amount
        if row["boss"] in PACK:
            pack += amount
        resist = row.get(f"enemy_{attacks.get(row['hero'])}")
        if not resist:
            unknown += amount
        elif int(resist) >= 100:
            immune += amount
    return dict(hits=count, life_lost=lost / 256, biggest_hit=largest / 256, damage=damage / 256,
                damage_by_type={name: totals[name] / 256 for name in FIELDS},
                top_attackers=[dict(attacker=key, damage=value / 256) for key, value in attackers.most_common(5)],
                boss_share=pack / damage if damage else None,
                immune_share=immune / damage if damage and unknown < damage else None,
                unknown_resist_damage=unknown / 256, main_attack=attacks.get(hero))


def analyze(files, attacks):
    exits = []
    groups = defaultdict(list)
    for path in files:
        for event, rows in windows(path):
            hero, area, diff = event["hero"], int(event["area"]), int(event["difficulty"])
            exits.append(dict(file=str(path), game=int(event["game"]), tick=int(event["tick"]),
                              hero=hero, area=area, difficulty=diff, **summarize(rows, attacks, hero)))
            for key in ((hero, None, None), (hero, area, diff), (None, area, diff)):
                groups[key].append(rows)
    summaries = []
    for (hero, area, diff), samples in groups.items():
        rows = [entry for sample in samples for entry in sample]
        # Pooled areas use each affected hero's own attack type.
        totals = summarize(rows, attacks, hero)
        summaries.append(dict(hero=hero, area=area, difficulty=diff, exits=len(samples), **totals))
    return dict(exits=exits, groups=summaries)


def percent(value):
    return "n/a" if value is None else f"{value:.1%}"


def show(data):
    print(len(data["exits"]), "emergency exits. Last 75 ticks, life points. Shares use total damage.")
    for row in data["exits"] + data["groups"]:
        label = (f"{row['file']} game {row['game']} tick {row['tick']}" if "tick" in row
                 else f"{row['exits']} exits")
        print(f"{label} | {row['hero'] or 'all heroes'} | area {row['area'] or 'all'} | "
              f"difficulty {row['difficulty'] if row['difficulty'] is not None else 'all'}")
        print(f"  life lost {row['life_lost']:.2f}, biggest {row['biggest_hit']:.2f}, "
              f"packs {percent(row['boss_share'])}, immune {percent(row['immune_share'])}, "
              f"unknown resistance {row['unknown_resist_damage']:.2f}")
        print("  Damage", " ".join(f"{key}={value:.2f}" for key, value in row["damage_by_type"].items()))
        print("  Top", ", ".join(f"{item['attacker']} {item['damage']:.2f}" for item in row["top_attackers"]) or "none")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", nargs="+", type=Path)
    parser.add_argument("--attack", action="append", default=[], metavar="HERO=TYPE")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    attacks = {}
    for option in args.attack:
        hero, _, kind = option.partition("=")
        if not hero or kind not in TYPES or hero in attacks:
            parser.error(f"Specify each hero once with a type from {TYPES}")
        attacks[hero] = kind
    try:
        data = analyze(args.files, attacks)
    except (OSError, KeyError, ValueError, TypeError, csv.Error) as exc:
        parser.error(str(exc))
    if args.json:
        print(json.dumps(data, allow_nan=False))
    else:
        show(data)


if __name__ == "__main__":
    main()
