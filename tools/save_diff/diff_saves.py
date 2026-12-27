# SPDX-License-Identifier: GPL-3.0-or-later
"""Read-only comparison of two local D2Decomp character saves."""
import argparse
import json
import os
import subprocess
from collections import Counter, defaultdict
from pathlib import Path

CLASSES = ("Amazon", "Sorceress", "Necromancer", "Paladin", "Barbarian", "Druid", "Assassin")
DIFFS = ("Normal", "Nightmare", "Hell")
QUALITY = ("unknown", "low", "normal", "superior", "magic", "set", "rare", "unique", "crafted")
STATS = ("strength", "energy", "dexterity", "vitality", "unspent stats", "unspent skills",
         "life", "maximum life", "mana", "maximum mana", "stamina", "maximum stamina",
         "level", "experience", "gold", "bank gold")
SLOTS = ("unknown", "head", "neck", "torso", "right hand", "left hand", "right ring",
         "left ring", "belt", "feet", "gloves", "alternate right hand", "alternate left hand")
QUESTS = {1:"Den of Evil", 2:"Burial Grounds", 3:"Tools of the Trade", 4:"Cain", 5:"Forgotten Tower",
          6:"Andariel", 9:"Radament", 10:"Horadric Staff", 11:"Tainted Sun", 12:"Arcane Sanctuary",
          13:"Summoner", 14:"Seven Tombs", 17:"Lam Esen", 18:"Khalim", 19:"Blade", 20:"Golden Bird",
          21:"Blackened Temple", 22:"Guardian", 25:"Izual", 26:"Terror", 27:"Hellforge", 35:"Siege",
          36:"Rescue", 37:"Prison of Ice", 38:"Betrayal", 39:"Rite of Passage", 40:"Eve of Destruction"}


def position(owner, place):
    loc, slot, panel, col, row = place
    if loc == 0:
        where = {1:"inventory", 4:"cube", 5:"personal stash"}.get(panel, f"panel {panel}")
        return f"{owner} {where} [{col},{row}]"
    if loc == 1:
        return f"{owner} equipped {SLOTS[slot] if 0 <= slot < len(SLOTS) else slot}"
    if loc == 2:
        return f"{owner} belt box {col}"
    return f"{owner} " + {3:"ground", 4:"cursor", 6:"socket"}.get(loc, f"location {loc}")


def groups(items):
    result = defaultdict(list)
    for owner, rows in items.items():
        for row in rows:
            item = dict(row)
            item["where"] = position(owner, item.pop("place"))
            result[item["uid"], item["code"]].append(item)
    return result


def diff_items(before, after):
    old, new = groups(before), groups(after)
    changes = []
    for key in sorted(old.keys() | new.keys()):
        left, right = old[key], new[key]
        uid, code = key
        # Resolve only unique seed/code pairs. Simple items often share uid zero.
        if uid and len(left) == len(right) == 1:
            a, b = left[0], right[0]
            fields = {k:[a[k], b[k]] for k in a if k != "where" and a[k] != b[k]}
            moved = a["where"] != b["where"]
            if moved or fields:
                changes.append(dict(kind="moved" if moved else "changed", uid=uid, code=code,
                                    quality=b["quality"], origin=a["where"], destination=b["where"], fields=fields))
            continue
        for item in left.copy():
            if item in right:
                left.remove(item)
                right.remove(item)
        if left or right:
            kind = "ambiguous" if left and right else "missing" if left else "added"
            changes.append(dict(kind=kind, code=code, uid=uid, before=left, after=right))
    return changes


COUNTED = (
    *(f"{kind}{i}" for kind in ("hp", "mp") for i in range(1, 6)),
    "isc", "tsc",
    *(f"r{i:02}" for i in range(1, 34)),
)


def item_changes(before, after, individual=False):
    if individual:
        return {}, diff_items(before, after)

    def split(items):
        counts = Counter()
        gear = defaultdict(list)
        for owner, rows in items.items():
            for row in rows:
                code = row["code"]
                if code in COUNTED:
                    # Loose units only. Socketed runes and tome charges belong to their host.
                    counts[code] += 1
                else:
                    gear[owner].append(row)
        return counts, gear

    old, left = split(before)
    new, right = split(after)
    counts = {code: [old[code], new[code]] for code in COUNTED if old[code] != new[code]}
    return counts, diff_items(left, right)


def compare(a, b, individual=False):
    if (a["name"], a["class"]) != (b["name"], b["class"]):
        raise ValueError("Character name or class differs. Choose two snapshots of one hero.")
    if ("items" in a) != ("items" in b):
        raise ValueError("Both snapshots need the same coverage")
    result = dict(name=a["name"], hero=CLASSES[a["class"]], header_only="items" not in a,
                  header={}, attributes={}, skills={}, quests=[], waypoints=[], counts={}, items=[])
    for key in ("level", "difficulty", "act", "progression", "weapon_set", "status", "merc_dead",
                "merc_type", "merc_exp", "merc_seed"):
        if a[key] != b[key]:
            result["header"][key] = [DIFFS[s[key]] if key == "difficulty" else s[key] for s in (a,b)]
    for i, diff in enumerate(DIFFS):
        for q in range(48):
            x, y = [int.from_bytes(bytes(s["quests"][i][2*q:2*q+2]), "little") for s in (a,b)]
            if x != y:
                result["quests"].append(dict(difficulty=diff, quest=q, label=QUESTS.get(q,"flag word"),
                    set_bits=[k for k in range(16) if (y & ~x) >> k & 1],
                    cleared_bits=[k for k in range(16) if (x & ~y) >> k & 1]))
        for wp in range(40):
            x, y = [bool(s["waypoints"][i][wp//8] & (1 << (wp%8))) for s in (a,b)]
            if x != y:
                label = a["waypoint_names"][wp] if "waypoint_names" in a else ""
                result["waypoints"].append(dict(difficulty=diff, index=wp, active=y, label=label))
    if not result["header_only"]:
        for i, name in enumerate(STATS):
            x, y = a["stats"][i], b["stats"][i]
            if name == "level" and [x,y] == result["header"].get("level"):
                continue
            if x != y:
                result["attributes"][name] = [x/256,y/256] if 6 <= i <= 11 else [x,y]
        for i, (x,y) in enumerate(zip(a["skills"], b["skills"], strict=True)):
            if x != y:
                names = a["skill_names"]
                label = names[i] if len(names) == 30 and names[i] else "skill"
                result["skills"][f"{label} [{i}]"] = [x,y]
        result["counts"], result["items"] = item_changes(a["items"], b["items"], individual)
    return result


def render(result):
    print(f"{result['name']} ({result['hero']})")
    if result["header_only"]:
        print("Header only. Attributes, skills and items were not examined.")
    total = 0
    for group in ("header","attributes","skills","quests","waypoints","counts","items"):
        values = result[group]
        if not values:
            continue
        total += len(values)
        print("\n"+group.upper())
        if isinstance(values, dict):
            for label, (x,y) in values.items():
                print(f"  {label} {x} -> {y}")
        elif group == "quests":
            for row in values:
                print(f"  {row['difficulty']} #{row['quest']} {row['label']}  "
                      f"set {row['set_bits']}  cleared {row['cleared_bits']}")
        elif group == "waypoints":
            for row in values:
                print(f"  {row['difficulty']} #{row['index']} {row['label']}  {'activated' if row['active'] else 'cleared'}")
        else:
            for item in values:
                uid = item["uid"] or "none"
                code = item["code"]
                label = {"rin":"ring", "amu":"amulet"}.get(code, code)
                quality = item.get("quality", 0)
                if 0 < quality < len(QUALITY):
                    label = QUALITY[quality]+" "+label
                print(f"  {item['kind']} {label} (seed {uid})")
                if "fields" in item:
                    print(f"    {item['origin']} -> {item['destination']}")
                    for k, (x,y) in item["fields"].items():
                        print(f"    {k}  {x} -> {y}")
                else:
                    for side in ("before","after"):
                        for r in item[side]:
                            print(f"    {side}  {r['where']}  quality {r['quality']}  ilvl {r['ilvl']}")
            if any(i["kind"] == "missing" for i in values):
                print("  Missing means absent from this character file. Sales and shared-stash transfers cannot be inferred.")
    if not total:
        print("No changes in the fields compared.")


def snapshot(args, path):
    cmd = [str(args.reader.resolve())]
    if args.header_only:
        cmd.append("--header-only")
    env = os.environ.copy()
    if args.tables:
        env["D2_SAVE_DIFF_TABLES"] = str(args.tables.resolve())
    run = subprocess.run(cmd, input=path.read_bytes(), capture_output=True, env=env, check=False)
    if run.returncode:
        raise ValueError(f"{path.name} — {run.stderr.decode(errors='replace').strip() or 'reader failed'}")
    return json.loads(run.stdout)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("before", type=Path)
    p.add_argument("after", type=Path)
    p.add_argument("--reader", type=Path, default=Path("build-save-diff/bin/save_reader"+(".exe" if os.name=="nt" else "")))
    p.add_argument("--tables", type=Path, help="Local extracted data/global/excel folder")
    p.add_argument("--header-only", action="store_true")
    p.add_argument("--json", action="store_true")
    p.add_argument("--individual", action="store_true", help="Show individual potions, scrolls and runes")
    args = p.parse_args()
    try:
        result = compare(snapshot(args,args.before), snapshot(args,args.after), args.individual)
    except (ValueError, OSError, KeyError, TypeError, IndexError) as exc:
        p.error(str(exc))
    if args.json:
        print(json.dumps(result, indent=2))
    else:
        render(result)


if __name__ == "__main__":
    main()
