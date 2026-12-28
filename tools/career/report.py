# SPDX-License-Identifier: GPL-3.0-or-later
"""Summarize the offline client's career.tsv in journal order."""

import argparse
import json
import sys

from collections import Counter
from datetime import datetime, timezone
from pathlib import Path

CLASSES = ("Amazon", "Sorceress", "Necromancer", "Paladin", "Barbarian", "Druid", "Assassin")
DIFFICULTIES = ("Normal", "Nightmare", "Hell")
KILLS = ("normal", "champion", "unique", "superunique", "minion")
MONEY = ("drop", "sale", "gold_loss", "xp_loss")


def totals():
    return dict.fromkeys((*KILLS, *MONEY, "kills", "elites", "bosses", "deaths", "gold"), 0)


def summarize(lines):
    heroes = {}
    skipped = 0
    for line in lines:
        try:
            stamp, name, role, expansion, hardcore, difficulty, area, level, kind, amount, monster, boss = (
                line.rstrip("\r\n").split("\t"))
            role, difficulty, area, level, amount = map(int, (role, difficulty, area, level, amount))
            if (not line.endswith("\n") or not name or not monster or not 0 <= role < len(CLASSES)
                    or not 0 <= difficulty < 3 or amount < 1 or not 1 <= level <= 99
                    or any(flag not in ("0", "1") for flag in (expansion, hardcore, boss))
                    or kind not in (*KILLS, *MONEY, "death") or (kind not in MONEY and amount != 1)):
                raise ValueError("invalid event")
            date = datetime.fromtimestamp(int(stamp), timezone.utc).isoformat()
        except (ValueError, OverflowError, OSError):
            skipped += 1
            continue
        mode = "Expansion" if expansion == "1" else "Classic"
        key = f"{name} / {CLASSES[role]} / {mode} / {'HC' if hardcore == '1' else 'SC'}"
        if key not in heroes:
            heroes[key] = dict(totals(), since=date, streak=0, best=0, areas={}, victims=Counter(),
                               killers=Counter(), recent_deaths=[])
        hero = heroes[key]
        hero.update(last=date, level=level)
        place = f"{DIFFICULTIES[difficulty]} / area {area}"
        if place not in hero["areas"]:
            hero["areas"][place] = totals()
        for tally in (hero, hero["areas"][place]):
            if kind in KILLS:
                tally["kills"] += 1
                tally[kind] += 1
                tally["elites"] += kind in ("champion", "unique", "superunique")
                tally["bosses"] += int(boss)
            elif kind == "death":
                tally["deaths"] += 1
            else:
                tally[kind] += amount
                if kind in ("drop", "sale"):
                    tally["gold"] += amount
        if kind in KILLS:
            hero["victims"][monster] += 1
            hero["streak"] += 1
            hero["best"] = max(hero["best"], hero["streak"])
        elif kind == "death":
            hero["killers"][monster] += 1
            recent = hero["recent_deaths"]
            recent.append(dict(time=date, place=place, level=level, killer=monster, streak=hero["streak"]))
            del recent[:-5]
            hero["streak"] = 0
    return {"heroes": heroes, "skipped": skipped}


def leaders(counts):
    return ", ".join(f"{name} ({count:,})" for name, count in counts.most_common(5)) or "none"


def display(result):
    if not result["heroes"]:
        print("No recorded events.")
    for name, hero in sorted(result["heroes"].items()):
        print(f"\n{name}   Level {hero['level']}   Since {hero['since'][:10]} UTC")
        print("  {kills:,} kills   {elites:,} elites ({champion:,} champions, {unique:,} uniques, "
              "{superunique:,} super uniques)   {minion:,} minions   {bosses:,} bosses (overlap)".format(**hero))
        print("  {gold:,} gold collected   {drop:,} drops + {sale:,} sales".format(**hero))
        print("  {deaths:,} deaths   Kill streak {streak:,} / best {best:,}   "
              "Penalties {gold_loss:,} gold and {xp_loss:,} XP".format(**hero))
        print("  Most killed   " + leaders(hero["victims"]))
        print("  Killed by     " + leaders(hero["killers"]))
        for death in reversed(hero["recent_deaths"]):
            print("    {time}  Lv {level}  {place}  {killer}  ended streak of {streak:,}".format(**death))
        print("  Areas by deaths                     Kills     Elites     Deaths       Gold")
        for place, row in sorted(hero["areas"].items(), key=lambda pair: (-pair[1]["deaths"], pair[0])):
            print(f"  {place:30} {row['kills']:10,} {row['elites']:10,} {row['deaths']:10,} {row['gold']:10,}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("journal", type=Path)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()
    try:
        with args.journal.open(encoding="utf-8", errors="replace") as stream:
            result = summarize(stream)
    except OSError as error:
        parser.error(str(error))
    if result["skipped"]:
        print(f"Skipped {result['skipped']} invalid or incomplete rows.", file=sys.stderr)
    if args.json:
        print(json.dumps(result, indent=2))
    else:
        display(result)


if __name__ == "__main__":
    main()
