# SPDX-License-Identifier: GPL-3.0-or-later
"""Collect solo outcomes or compare paired batches without touching game saves."""
import argparse
import csv
import hashlib
import itertools
import json
import math
import os
import random
import statistics as stats
import subprocess
import tempfile
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

COLUMNS = "save_sha256 seed minutes xp_start xp_end deaths trips_home furthest_act".split()
METRICS = ("xp_per_minute", "deaths", "trips_home", "furthest_act")


def play(probe, data, seed, minutes, timeout):
    """One game from a copy of the save: its metrics, or what went wrong."""
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        folder = Path(tmp)
        (folder/"start.d2s").write_bytes(data)
        user = folder/"user"
        user.mkdir()
        env = dict(os.environ, D2D_USER_DIR=str(user))
        for k in ("D2_MPQ_DIR", "D2_PATCH_INSTALLER"):
            if env.get(k):
                env[k] = str(Path(env[k]).resolve())
        try:
            subprocess.run([str(probe), str(minutes), str(seed)], cwd=folder, env=env, timeout=timeout, check=True)
            values = list(map(int, (folder/"metrics.txt").read_text().split()))
            if len(values) != 5:
                raise ValueError("Incomplete metrics")
            return values
        except (subprocess.SubprocessError, OSError, ValueError) as exc:
            return exc


def collect(args):
    if not 1 <= args.minutes <= 6000 or args.timeout < 1 or not 1 <= args.jobs <= 64:
        raise ValueError("Invalid minutes, timeout or jobs")
    if len(args.seeds) != len(set(args.seeds)) or not all(1 <= s <= 1000000 for s in args.seeds):
        raise ValueError("Use distinct seeds between 1 and 1000000")
    probe = args.probe.resolve(strict=True)
    saves = {}
    for path in sorted(p for p in args.saves.iterdir() if p.is_file() and p.suffix.lower() == ".d2s"):
        data = path.read_bytes()
        identity = hashlib.sha256(data).hexdigest()
        if identity in saves:
            print(f"Duplicate starting save {identity[:12]} ignored")
        saves[identity] = data
    if not saves:
        raise ValueError("No .d2s saves found")
    failed = 0
    with args.out.open("x", newline="", encoding="utf-8") as dest, ThreadPoolExecutor(args.jobs) as pool:
        writer = csv.writer(dest)
        writer.writerow(COLUMNS)
        games = {pool.submit(play, probe, data, seed, args.minutes, args.timeout): (identity, seed)
                 for identity, data in saves.items() for seed in args.seeds}
        for game in as_completed(games):
            identity, seed = games[game]
            values = game.result()
            if isinstance(values, Exception):
                print(f"Failed {identity[:12]} seed {seed}: {values}", flush=True)
                failed += 1
                continue
            writer.writerow([identity, seed, args.minutes, *values])
            dest.flush()
            print(f"Recorded {identity[:12]} seed {seed}", flush=True)
    return 2 if failed else 0


def load(path):
    rows = {}
    with path.open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream)
        if not set(COLUMNS).issubset(reader.fieldnames or []):
            raise ValueError(f"Missing input columns in {path}")
        for raw in reader:
            name = raw["save_sha256"].strip().lower()
            if len(name) != 64 or any(c not in "0123456789abcdef" for c in name):
                raise ValueError(f"Invalid save digest on line {reader.line_num}")
            values = {k: int(raw[k]) for k in COLUMNS[1:]}
            key = (name, values["seed"])
            if key in rows:
                raise ValueError(f"Duplicate save and seed {key}")
            if (min(values.values()) < 0 or values["minutes"] < 1 or values["seed"] < 1
                    or not 1 <= values["furthest_act"] <= 15):
                raise ValueError(f"Bad values on line {reader.line_num}")
            values["xp_per_minute"] = (values["xp_end"]-values["xp_start"])/values["minutes"]
            rows[key] = values
    return rows


def sign_test(deltas):
    # Two-sided randomization of whole save pairs under label exchangeability.
    diffs = [x for x in deltas if x]
    if len(deltas) < 2:
        return None
    observed = abs(math.fsum(diffs))
    if observed == 0:
        return 1.0
    rng = random.Random(173)
    exact = len(diffs) <= 16
    signs = (itertools.product((-1, 1), repeat=len(diffs)) if exact else
             (rng.choices((-1, 1), k=len(diffs)) for _ in range(20000)))
    hits = 0
    for sign in signs:
        score = abs(math.fsum(a*b for a, b in zip(sign, diffs)))
        hits += score >= observed or math.isclose(score, observed, rel_tol=1e-12)
    return hits/(2**len(diffs)) if exact else (hits+1)/20001


def compare(a, b):
    missing = sorted(a.keys() ^ b.keys())
    grouped = defaultdict(list)
    for key in sorted(a.keys() & b.keys()):
        left, right = a[key], b[key]
        if any(left[k] != right[k] for k in ("minutes", "xp_start")):
            raise ValueError(f"Mismatched duration or starting XP {key}")
        grouped[key[0]].append((left, right))
    if not grouped:
        raise ValueError("No matching save and seed pairs")
    if len({left["minutes"] for pairs in grouped.values() for left, _ in pairs}) != 1:
        raise ValueError("Use one run duration for count and progression comparisons")
    results, details = paired_metrics(grouped, METRICS)
    return dict(saves=len(grouped), pairs=sum(map(len, grouped.values())), metrics=results,
                unmatched=[dict(save=k[0], seed=k[1], only="reference" if k in a else "candidate") for k in missing],
                by_save=details)


def paired_metrics(grouped, metrics):
    """Average paired seeds per save, then give each save equal weight."""
    results, details = {}, {}
    for metric in metrics:
        baseline, candidate, deltas = [], [], []
        ss = df = 0
        for save, pairs in grouped.items():
            sides = [[row[side][metric] for row in pairs] for side in (0, 1)]
            x, y = map(stats.fmean, sides)
            for side in sides:
                if len(side) > 1:
                    ss += stats.variance(side)*(len(side)-1)
                    df += len(side)-1
            baseline.append(x)
            candidate.append(y)
            deltas.append(y-x)
            details.setdefault(save, dict(seeds=[pair[0]["seed"] for pair in pairs]))[metric] = y-x
        effect = stats.fmean(deltas)
        spread = math.sqrt(ss/df) if df else None
        results[metric] = dict(before=stats.fmean(baseline), after=stats.fmean(candidate), delta=effect,
                               game_sd=spread, larger_than_game_sd=abs(effect)>spread if df else None,
                               paired_sd=stats.stdev(deltas) if len(deltas)>1 else None,
                               p=sign_test(deltas), holm_p=None)
    previous = 0
    ordered = sorted((r for r in results.values() if r["p"] is not None), key=lambda r: r["p"])
    for i, row in enumerate(ordered):
        previous = max(previous, min(1.0, (len(ordered)-i)*row["p"]))
        row["holm_p"] = previous
    return results, details


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_subparsers(dest="mode", required=True)
    run = modes.add_parser("collect")
    run.add_argument("--probe", type=Path, required=True)
    run.add_argument("--saves", type=Path, required=True)
    run.add_argument("--out", type=Path, required=True)
    run.add_argument("--seeds", type=int, nargs="+", required=True)
    run.add_argument("--minutes", type=int, required=True)
    run.add_argument("--timeout", type=int, default=14400)
    run.add_argument("--jobs", type=int, default=1, help="games at a time")
    check = modes.add_parser("compare")
    check.add_argument("reference", type=Path)
    check.add_argument("candidate", type=Path)
    check.add_argument("--json", action="store_true")
    args = parser.parse_args(argv)
    try:
        if args.mode == "collect":
            return collect(args)
        result = compare(load(args.reference), load(args.candidate))
    except (ValueError, OSError, TypeError, OverflowError, AttributeError) as exc:
        parser.error(str(exc))
    if args.json:
        print(json.dumps(result, indent=2, allow_nan=False))
    else:
        print(f"{result['pairs']} matched games per build across {result['saves']} saves")
        for row in result["unmatched"]:
            print("Excluded", row["save"], row["seed"], row["only"], "only")
        for k, r in result["metrics"].items():
            effect = f"{r['before']:.3f} -> {r['after']:.3f} ({r['delta']:+.3f})"
            spread = "unknown (multiple seeds per save needed)" if r["game_sd"] is None else (
                f"{r['game_sd']:.3f}, larger than spread " + ("yes" if r["larger_than_game_sd"] else "no"))
            p = "unknown (more saves needed)" if r["holm_p"] is None else f"{r['holm_p']:.5f}"
            print(f"{k}  {effect}  game SD {spread}  Holm p {p}")
    return 2 if result["unmatched"] else 0


if __name__ == "__main__":
    raise SystemExit(main())
