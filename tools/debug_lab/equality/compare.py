# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare complete Debug Lab equality traces, or run two probes on one staged save."""
import argparse
import csv
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
from itertools import zip_longest
from pathlib import Path

GROUPS = "players monsters pets_mercs missiles ground rooms rng commands".split()
HEADER = ["game", "tick", "map_seed", "game_seed", *GROUPS, "loading"]
DIGEST = re.compile("[0-9a-f]{1,16}")


def metadata(folder):
    run = json.loads((folder / "run.json").read_text(encoding="utf-8"))
    report = json.loads((folder / "performance.json").read_text(encoding="utf-8"))
    if run["status"] != "pass" or report["status"] not in ("pass", "review"):
        raise ValueError(f"Unfinished or unsuccessful recording in {folder}")
    case, header = run["case"], report["header"]
    if case["mode"] == "save" and not re.fullmatch("[0-9a-f]{64}", case["save_sha256"]):
        raise ValueError("Missing starting save identity")
    if not isinstance(report["ticks"], int) or report["ticks"] < 1 or not isinstance(header["seed"], int):
        raise ValueError("Invalid tick count or seed")
    return case, header, report["ticks"]


def rows(stream, total):
    reader = csv.DictReader(stream)
    if reader.fieldnames != HEADER:
        raise ValueError(f"Unexpected trace header in {stream.name}")
    count, game = 0, 0
    for row in reader:
        if None in row or any(not row[key] for key in HEADER):
            raise ValueError(f"Incomplete trace at tick {count} in {stream.name}")
        current = int(row["game"])
        if int(row["tick"]) != count or current not in (game, game + 1) or (count == 0 and current):
            raise ValueError(f"Discontinuous tick or game at tick {count} in {stream.name}")
        if any(not DIGEST.fullmatch(row[key]) for key in HEADER[4:]):
            raise ValueError(f"Invalid hash at tick {count}")
        for key in ("map_seed", "game_seed"):
            if not 0 <= int(row[key]) <= 0xFFFFFFFF:
                raise ValueError(f"Invalid {key} at tick {count}")
        game = current
        count += 1
        yield row
    if count != total:
        raise ValueError(f"Incomplete or inconsistent recording in {stream.name}, expected {total} ticks, got {count}")


def detail(before, after, tick, group):
    def fields(stream):
        for line in stream:
            name, unit, label, digest = line.rstrip("\n").split("\t")
            if name == group:
                yield unit, label, digest

    first, second = (folder / f"detail-{tick}.tsv" for folder in (before, after))
    if first.exists() and second.exists():
        with first.open(encoding="utf-8") as left, second.open(encoding="utf-8") as right:
            for old, new in zip_longest(fields(left), fields(right)):
                if old != new:
                    if not old or not new:
                        return "field sequence length differs"
                    if old[:2] != new[:2]:
                        return f"unit/field {old[0]} {old[1]} -> {new[0]} {new[1]}"
                    return f"unit/key {old[0]} field {old[1]}"
    return f"rerun both with D2D_VERIFY_TICK={tick} for field detail"


def compare(before, after):
    case, header, count = metadata(before)
    other, candidate, length = metadata(after)
    if case != other or header != candidate:
        raise ValueError("Different case, starting save, seed or harness metadata")
    name = case["name"]
    loading = ""
    with (before / "state.csv").open(newline="", encoding="utf-8") as left, (
        after / "state.csv"
    ).open(newline="", encoding="utf-8") as right:
        for tick, (old, new) in enumerate(zip_longest(rows(left, count), rows(right, length))):
            present = old or new
            prefix = f"{name} game {int(present['game'])+1} tick {tick}"
            if old is None or new is None:
                return 1, f"{prefix} run length differs{loading}"
            for key in ("game", "map_seed", "game_seed"):
                if old[key] != new[key]:
                    return 1, f"{prefix} {key} differs (raw {old[key]} -> {new[key]}){loading}"
            if not loading and old["loading"] != new["loading"]:
                loading = f" | installed level links first differed at tick {tick}"
            # Orders are inputs to this tick. Report them first if the resulting state also diverged.
            for group in ("commands", *GROUPS[:-1]):
                if old[group] != new[group]:
                    info = detail(before, after, tick, group)
                    return 1, f"{prefix} {group} {old[group]} -> {new[group]} | {info}{loading}"
    return 0, f"{name} {count} ticks matched across all eight subsystems{loading}"


def run_save(args):
    if not 1 <= args.minutes <= 6000 or not 1 <= args.seed <= 1000000:
        raise ValueError("Use 1–6000 minutes and seed 1–1000000")
    data = args.save.read_bytes()
    case = dict(name=args.name, mode="save", save_sha256=hashlib.sha256(data).hexdigest(), minutes=args.minutes)
    args.out.mkdir(parents=True, exist_ok=False)
    for label, binary in (("baseline", args.before), ("candidate", args.after)):
        folder = (args.out / label).resolve()
        folder.mkdir()
        probe = (binary / ("lab_save.exe" if os.name == "nt" else "lab_save")).resolve()
        with tempfile.TemporaryDirectory() as workspace:
            path = Path(workspace)
            (path / "start.d2s").write_bytes(data)
            (path / "user").mkdir()
            env = dict(os.environ, D2D_LAB_DIR=str(folder), D2D_USER_DIR=str(path / "user"))
            for key in ("D2_MPQ_DIR", "D2_PATCH_INSTALLER"):
                if env.get(key):
                    env[key] = str(Path(env[key]).resolve())
            with (folder / "console.log").open("wb") as log:
                subprocess.run([str(probe), str(args.minutes), str(args.seed)], check=True, cwd=path,
                               stdout=log, stderr=subprocess.STDOUT, env=env, timeout=args.timeout)
        report = dict(status="pass", header=dict(seed=args.seed, scenario="save"), ticks=args.minutes*1500)
        (folder / "run.json").write_text(json.dumps(dict(status="pass", case=case)), encoding="utf-8")
        (folder / "performance.json").write_text(json.dumps(report), encoding="utf-8")
    return compare(args.out / "baseline", args.out / "candidate")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    check = actions.add_parser("check", help="Compare two run directories")
    save = actions.add_parser("save", help="Run both verify/bin directories with the same .d2s")
    for action in (check, save):
        action.add_argument("before", type=Path)
        action.add_argument("after", type=Path)
    save.add_argument("save", type=Path)
    save.add_argument("--out", type=Path, required=True)
    save.add_argument("--name", default="save")
    save.add_argument("--minutes", type=int, default=15)
    save.add_argument("--seed", type=int, required=True)
    save.add_argument("--timeout", type=int, default=14400)
    args = parser.parse_args()
    try:
        code, message = run_save(args) if args.action == "save" else compare(args.before, args.after)
    except (OSError, ValueError, KeyError, TypeError, csv.Error, subprocess.SubprocessError) as error:
        parser.error(str(error))
    print(message)
    return code


if __name__ == "__main__":
    sys.exit(main())
