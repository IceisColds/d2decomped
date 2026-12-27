# SPDX-License-Identifier: GPL-3.0-or-later
"""Local runner and postprocessor for the optional D2D debug harnesses."""
import argparse
import hashlib
import json
import math
import os
import re
import subprocess
import time
from collections import Counter, deque
from itertools import zip_longest
from pathlib import Path

HERE = Path(__file__).resolve().parent
EXE = ".exe" if os.name == "nt" else ""
NOTES = {
    "travel_stall": "Travel stayed within two cells for 30s. Check movement orders and path obstructions.",
    "combat_stall": "Ten or more casts at the same target over 20s without an observed HP change.",
    "objective_stall": "Objective unchanged for three minutes. Check progress before treating this as a stall.",
    "navigation_loop": "Repeated short route with little net progress. Check nearby warps and movement goals.",
    "party_split": "Active party member distant for 30s. Check town trips and level transitions.",
    "flight": "Left the game at low life. Everything on the way is alive again after it.",
    "stuck_restart": "Two minutes with nothing gained, then a new game.",
    "death_loop": "At least three leader deaths in the same area within two minutes.",
    "prisoner_loss": "Caged death counter rose. Compare door HP, freed count, pets and missile last-hit IDs.",
    "protected_sale_order": "Sell order targeting a hand-added item. Inspect whether the sale was accepted.",
    "gear_inactive": "Newly inactive equipment. Check durability and requirements.",
}
MARKERS = {"prisoner_freed", "door_broken", "seal_opened", "death"}


def save(path, obj):
    path.write_text(json.dumps(obj, indent=2, ensure_ascii=False, allow_nan=False) + "\n", encoding="utf-8")


def load(path):
    return json.loads(path.read_text(encoding="utf-8"))


def lines(path):
    if not path.exists():
        return
    with path.open(encoding="utf-8", errors="replace") as source:
        for line in source:
            if not line.endswith("\n"):  # incomplete final record after a crash
                break
            yield json.loads(line)


def checkpoint(frame):
    data = json.dumps(frame, sort_keys=True, separators=(",", ":")).encode()
    return dict(tick=frame["tick"], game=frame["game"], area=frame["area"],
                objective=frame["objective"], digest=hashlib.sha256(data).hexdigest())


def analyze(folder, run):
    games, flags, snapshots, checkpoints = [], [], [], []
    incident_counts = Counter()
    last = None
    end = None
    last_alarm = {}
    deaths = deque()
    trail = deque(maxlen=31)
    far = {}
    captured = -1000
    header = {}
    latest_gear = []
    for f in lines(folder / "events.jsonl"):
        if "schema" in f:
            header = f
            continue
        if "end_tick" in f:
            end = f["end_tick"]
            continue
        t, area, heroes = f["tick"], f["area"], f["heroes"]
        hero = heroes[0]
        fresh = not last or last["game"] != f["game"]
        changed = fresh or last["area"] != area
        if fresh:
            games.append(dict(game=f["game"], start=t, start_level=hero["level"], areas=[], deaths=0, exits=0, losses=0, freed=0))
            latest_gear = []
        game = games[-1]
        if changed:
            trail.clear()
            far.clear()
            game["areas"].append(area)
        if changed or t % 1500 == 0 or f["action"]:
            checkpoints.append(checkpoint(f))
        game.update(end=t, level=hero["level"], difficulty=f["difficulty"], objective=f["objective"],
                    freed=f["rescue"][1], losses=f["rescue"][2], seals=f["seals"], action=f["action"])
        if last:
            for key in ("deaths", "exits"):
                game[key] += max(0, f[key] - last[key])
        signals = list(f["flags"])
        if "death" in signals:
            deaths.append((t, area))
            while deaths and deaths[0][0] < t - 3000:
                deaths.popleft()
            if sum(a == area for _, a in deaths) >= 3:
                signals.append("death_loop")
        if t % 25 == 0:
            xy = hero["x"], hero["y"]
            if f["phase"] == "travel":
                trail.append(xy)
                if len(trail) == 31 and math.dist(trail[0], xy) < 4:
                    distance = sum(math.dist(a, b) for a, b in zip(trail, list(trail)[1:]))
                    if distance > 60 and len({(round(x/4), round(y/4)) for x, y in trail}) <= 12:
                        signals.append("navigation_loop")
            else:
                trail.clear()
            for p in heroes[1:]:
                apart = p["area"] != hero["area"] or math.dist(xy, (p["x"], p["y"])) > 45
                if apart and not p["ghost"] and p["hp"] > 0:
                    if t - far.setdefault(p["id"], t) == 750:
                        signals.append("party_split")
                else:
                    far.pop(p["id"], None)
        if t % 25 == 0 or changed or f["gear"]:
            latest_gear = f["gear"]
        for signal in signals:
            if signal in MARKERS:
                continue
            key = (signal, area, f["game"])
            if signal in ("navigation_loop", "death_loop") and t - last_alarm.get(key, -99999) < 1500:
                continue
            last_alarm[key] = t
            incident_counts[signal] += 1
            flags.append(dict(kind=signal, game=f["game"], tick=t, area=area, objective=f["objective"],
                              evidence=NOTES.get(signal, signal), rescue=f["rescue"], seals=f["seals"]))
        # Keep complete samples around quest transitions and during long fights.
        if signals or t == run.get("focus") or (f["phase"] == "combat" and t - captured >= 250):
            path = folder / "snapshots"
            path.mkdir(exist_ok=True)
            save(path / f"{t}.json", dict(f, gear=latest_gear, signals=signals))
            snapshots.append(t)
            captured = t
        last = f
    if games and end is not None:
        games[-1]["end"] = end
    status = run["status"]
    if status == "pass" and (not last or end is None or header.get("schema") != 1):
        status = "incomplete"
    if status == "pass" and flags:
        status = "review"
    summary = dict(status=status, header=header, alerts=dict(incident_counts), games=len(games),
                   ticks=0 if not games else games[-1]["end"] + 1, seconds=run["seconds"],
                   deaths=sum(g["deaths"] for g in games), exits=sum(g["exits"] for g in games),
                   losses=sum(g["losses"] for g in games), freed=sum(g["freed"] for g in games),
                   level=games[-1]["level"] if games else None, difficulty=games[-1]["difficulty"] if games else None)
    summary["ticks_per_second"] = round(summary["ticks"] / max(0.001, run["seconds"]), 1)
    for name, data in (("games", games), ("failures", flags), ("checkpoints", checkpoints),
                       ("performance", summary), ("snapshots", snapshots)):
        save(folder / (name + ".json"), data)
    md = [f"# {run['case']['name']} — {status}", "", f"Seed {header.get('seed', 'unknown')} · {summary['ticks']} ticks · {summary['ticks_per_second']} ticks/s",
          "", "## Findings", ""]
    for flag in flags[:30]:
        md.append(f"- Tick {flag['tick']}, area {flag['area']}, {flag['kind']} — {flag['evidence']}")
    if not flags:
        md.append("No recorder alerts." if status == "pass" else "Check the process result and console log.")
    md += ["", "## Games", "", "|Game|Ticks|Difficulty|Level|Deaths|Freed / lost|Seals|Last objective|",
           "|---|---|---|---|---|---|---|---|"]
    for g in games:
        objective = " ".join(g["objective"].split()).replace("|", "&#124;")
        md.append(f"|{g['game']+1}|{g['start']}–{g['end']}|{g['difficulty']}|{g['level']}|{g['deaths']}|{g['freed']} / {g['losses']}|{g['seals']}|{objective}|")
    md += ["", "See failures.json for all alerts, games.json for the route, and replay.html for playback.",
           "Snapshot files describe observations before orders execute. Alerts are leads. Neither proves damage attribution."]
    (folder / "SUMMARY.md").write_text("\n".join(md) + "\n", encoding="utf-8")
    focus = run.get("focus")
    if last:
        viewer(folder, focus if focus is not None else flags[0]["tick"] if flags else snapshots[-1] if snapshots else last["tick"])
    return summary


def viewer(folder, tick):
    frames = {}
    for name in ("events.jsonl", "detail.jsonl"):
        for f in lines(folder / name):
            if "tick" in f and tick - 1500 <= f["tick"] <= tick + 250:
                frames[f["tick"]] = f
    if not frames:
        return False
    data = json.dumps([frames[k] for k in sorted(frames)], ensure_ascii=True).replace("<", "\\u003c")
    page = (HERE / "viewer.html").read_text(encoding="utf-8")
    (folder / "replay.html").write_text(page.replace("__FOCUS__", str(int(tick))).replace("__FRAMES__", data), encoding="utf-8")
    return True


def validate(case):
    if not re.fullmatch(r"[a-zA-Z0-9_-]{1,64}", case["name"]):
        raise ValueError("Use a simple case name")
    mode, args = case["mode"], case["args"]
    if not isinstance(args, list) or not all(isinstance(a, str) for a in args):
        raise ValueError("args must be a list of strings")
    if mode == "fixture" and args == []:
        return
    if mode == "solo":
        if len(args) >= 3 and all(a.isdecimal() and lo <= int(a) <= hi for a, lo, hi in zip(args, (0, 1, 1), (6, 6000, 1000000))) and all(
            re.fullmatch(r"(level|difficulty|act|at|gold|done_from|done_to|build|farm|commands)=\d+", a) for a in args[3:]):
            return
    if mode == "party" and args in ([], ["--extended"], ["--act1"], ["--campaign"]):
        return
    if mode == "act5" and len(args) == 1 and args[0].isdecimal() and 1 <= int(args[0]) <= 24:
        return
    if mode == "saved" and len(args) >= 3 and Path(args[0]).is_dir() and all(
            a.isdecimal() and 1 <= int(a) <= hi for a, hi in zip(args[1:3], (6000, 1000000))) and all(
            re.fullmatch(r"(lead|out)=.+", a) for a in args[3:]):
        return
    raise ValueError(f"Invalid case {case['name']}")


def saved_cases(folder, match, minutes, seeds):
    """One case a seed for each folder of saves under `folder` whose name holds `match`."""
    found = sorted({p.parent.resolve() for p in folder.rglob("*.d2s")})
    found = [p for p in found if match in p.name]
    cases = []
    for number, path in enumerate(found, 1):
        tail = re.sub(r"[^a-zA-Z0-9_-]", "-", path.name)[-44:]
        cases.extend(dict(name=f"{number}-{tail}-{seed}", mode="saved", args=[str(path), str(minutes), str(seed)]) for seed in seeds)
    for case in cases:
        validate(case)
    return cases


def run_case(binary, case, folder, timeout, focus, inject_loss=False):
    validate(case)
    folder.mkdir(parents=True, exist_ok=False)
    folder = folder.resolve()
    user = folder / "user"
    user.mkdir()
    cmd = [str((binary / ("lab_" + case["mode"] + EXE)).resolve()), *case["args"]]
    if inject_loss and case["mode"] == "fixture":
        cmd.append("loss")
    env = dict(os.environ, D2D_LAB_DIR=str(folder), D2D_USER_DIR=str(user))
    env.pop("D2D_LAB_FOCUS", None)
    if focus is not None:
        env["D2D_LAB_FOCUS"] = str(focus)
    save(folder / "reproduce.json", [case])
    code = None
    digest = None
    if Path(cmd[0]).is_file():
        with open(cmd[0], "rb") as exe:
            fingerprint = hashlib.sha256()
            for block in iter(lambda: exe.read(1048576), b""):
                fingerprint.update(block)
            digest = fingerprint.hexdigest()
    start = time.monotonic()
    with (folder / "console.log").open("wb") as output:
        try:
            code = subprocess.run(cmd, env=env, stdout=output, stderr=subprocess.STDOUT, timeout=timeout, check=False).returncode
            status = {0: "pass", 77: "skipped"}.get(code, "failed")
        except subprocess.TimeoutExpired:
            status = "timeout"
        except OSError as error:
            output.write(str(error).encode())
            status = "launch_error"
    run = dict(case=case, binary_sha256=digest, status=status, returncode=code, seconds=round(time.monotonic() - start, 4), focus=focus)
    save(folder / "run.json", run)
    return analyze(folder, run)


def compare(before, after):
    if load(before / "reproduce.json") != load(after / "reproduce.json"):
        raise ValueError("Case or seed mismatch")
    a, b = (load(p / "performance.json") for p in (before, after))
    result = dict(before=a["status"], after=b["status"], comparable=False, regressions=[])
    if a["status"] not in ("pass", "review") or b["status"] not in ("pass", "review"):
        if a["status"] in ("pass", "review") and b["status"] in ("failed", "timeout"):
            result["regressions"].append(b["status"])
        return result
    if a["header"] != b["header"]:
        raise ValueError("Recorder metadata mismatch")
    result["comparable"] = True
    result["delta"] = {k: round(b[k] - a[k], 2) for k in ("level", "difficulty", "deaths", "exits", "losses", "freed", "ticks", "seconds")}
    alerts = set(a["alerts"]) | set(b["alerts"])
    result["alert_delta"] = {k: b["alerts"].get(k, 0) - a["alerts"].get(k, 0) for k in sorted(alerts)}
    result["regressions"] = [k for k, v in result["alert_delta"].items() if v > 0]
    for k in ("deaths", "exits", "losses", "level", "difficulty"):
        if result["delta"][k] * (-1 if k in ("level", "difficulty") else 1) > 0:
            result["regressions"].append(k)
    left, right = (load(p / "checkpoints.json") for p in (before, after))
    result["games"] = [
        {"number": i, "baseline": x, "candidate": y}
        for i, (x, y) in enumerate(zip_longest(load(before / "games.json"), load(after / "games.json")), 1)
    ]
    result["first_changed_checkpoint"] = next((dict(before=x, after=y) for x, y in zip_longest(left, right) if x != y), None)
    def samples(folder):
        return (f for f in lines(folder / "events.jsonl") if "tick" in f)
    for x, y in zip_longest(samples(before), samples(after)):
        if x == y:
            continue
        result["first_observed_difference"] = {
            "tick": min(f["tick"] for f in (x, y) if f is not None),
            "fields": sorted(k for k in set(x or {}) | set(y or {}) if (x or {}).get(k) != (y or {}).get(k))
        }
        break
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    play = sub.add_parser("view")
    play.add_argument("folder", type=Path)
    play.add_argument("tick", type=int)
    report = sub.add_parser("report")
    report.add_argument("folder", type=Path)
    test = sub.add_parser("selftest")
    test.add_argument("--bin", type=Path, required=True)
    test.add_argument("--out", type=Path, required=True)
    run = sub.add_parser("run")
    run.add_argument("--bin", type=Path, required=True, help="candidate lab binary directory")
    run.add_argument("--against", type=Path, help="baseline lab binary directory")
    run.add_argument("--matrix", type=Path, default=HERE / "smoke.json")
    run.add_argument("--out", type=Path, required=True)
    run.add_argument("--timeout", type=int, default=3600)
    run.add_argument("--focus", type=int)
    keep = sub.add_parser("saves", help="write a matrix that starts from folders of saves")
    keep.add_argument("folder", type=Path)
    keep.add_argument("--match", default="", help="only folders whose name holds this")
    keep.add_argument("--minutes", type=int, default=30)
    keep.add_argument("--seeds", type=int, nargs="+", default=[4660])
    keep.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    if args.command == "saves":
        cases = saved_cases(args.folder, args.match, args.minutes, args.seeds)
        if not cases or args.out.exists():
            parser.error("No folder of saves matches, or the matrix is there already")
        save(args.out, cases)
        print(args.out, len(cases), "cases")
        return 0
    if args.command == "view":
        if not viewer(args.folder, args.tick):
            parser.error("No recorded frames in that window")
        return 0
    if args.command == "report":
        analyze(args.folder, load(args.folder / "run.json"))
        return 0
    if args.command == "selftest":
        case = {"name": "synthetic", "mode": "fixture", "args": []}
        args.out.mkdir(parents=True, exist_ok=False)
        a, b = args.out / "baseline", args.out / "candidate"
        run_case(args.bin, case, a, 30, 1560)
        run_case(args.bin, case, b, 30, 1560, inject_loss=True)
        pair = compare(a, b)
        save(args.out / "regressions.json", pair)
        if not pair["comparable"] or len(pair["games"]) != 2 or pair["delta"]["losses"] != 1:
            raise RuntimeError("Expected two games with one injected loss")
        if pair["first_observed_difference"]["tick"] != 1560 or not (b / "snapshots/1560.json").exists():
            raise RuntimeError("First divergence or snapshot missing")
        if len(list(lines(b / "detail.jsonl"))) != 1900 or "combat_stall" not in load(b / "performance.json")["alerts"]:
            raise RuntimeError("Flight recorder validation failed")
        print("Synthetic test passed. Two games, first difference at tick 1560.")
        return 0
    cases = load(args.matrix)
    for case in cases:
        validate(case)
    if not cases or len({c["name"].lower() for c in cases}) != len(cases):
        parser.error("Matrix must have unique case names")
    args.out.mkdir(parents=True, exist_ok=False)
    results, pairs = {}, {}
    rows = ["# Autopilot Debug Lab", "", "|Case|Baseline|Candidate|Games|Deaths|Lost|Review|", "|---|---|---|---|---|---|---|"]
    exit_code = 0
    for case in cases:
        name = case["name"]
        dest = args.out / name
        if args.against:
            run_case(args.against, case, dest / "baseline", args.timeout, args.focus)
        current = run_case(args.bin, case, dest / "candidate", args.timeout, args.focus)
        results[name] = current
        if args.against:
            pairs[name] = compare(dest / "baseline", dest / "candidate")
        pair = pairs.get(name, {})
        if pair:
            change = pair.get("first_observed_difference")
            summary = [f"# {name} — paired builds", "", "[Baseline](baseline/SUMMARY.md) · [Candidate](candidate/SUMMARY.md)", ""]
            if not pair["comparable"]:
                summary.append("Pair incomplete. Check both exit statuses before comparing.")
            elif change:
                summary.append(f"First observed difference at tick {change['tick']} in " + ", ".join(change["fields"]) + ".")
            else:
                summary.append("All sampled observations matched.")
            for game in pair.get("games", []):
                summary += ["", f"## Game {game['number']}", "", "|Metric|Baseline|Candidate|", "|---|---|---|"]
                for k in ("level", "difficulty", "deaths", "exits", "losses", "freed", "seals", "end"):
                    summary.append(f"|{k}|{(game['baseline'] or {}).get(k,'-')}|{(game['candidate'] or {}).get(k,'-')}|")
            (dest / "PAIR.md").write_text("\n".join(summary) + "\n", encoding="utf-8")
        link = "PAIR.md" if pair else "candidate/SUMMARY.md"
        review = ", ".join(pair.get("regressions", [])) or ", ".join(current["alerts"]) or "-"
        rows.append(f"|[{name}]({name}/{link})|{pair.get('before','-')}|{current['status']}|{current['games']}|{current['deaths']}|{current['losses']}|{review}|")
        if current["status"] not in ("pass", "review") or (args.against and not pair["comparable"]):
            exit_code = 2
        elif pair.get("regressions"):
            exit_code = max(exit_code, 1)
        save(args.out / "performance.json", results)
        save(args.out / "regressions.json", pairs)
        (args.out / "SUMMARY.md").write_text("\n".join(rows) + "\n", encoding="utf-8")
        print(name, current["status"], review, flush=True)
    return exit_code


if __name__ == "__main__":
    raise SystemExit(main())
