# SPDX-License-Identifier: GPL-3.0-or-later
"""Optional acceptance tests on top of the Debug Lab recorder."""
import argparse
import math
import os
import shlex
import subprocess
import sys
from pathlib import Path

import lab

HERE = Path(__file__).resolve().parent
NATIVE = {"by_hand", "ring_fates"}
UNKNOWN = {"error", "uncovered", "skipped"}


def result(status, reason, tick=None):
    return dict(status=status, reason=reason, tick=tick)


def assess(check, frames):
    freed = seals = 0
    seal_tick = None
    separate = {}
    reunited = nightmare = reached = False
    door_targets = set()
    last = game = None
    for f in frames:
        if "tick" not in f:
            continue
        t = last = f["tick"]
        if "protected_sale_order" in f["flags"]:
            return result("fail", "Protected sale ordered (execution unconfirmed)", t)
        if check == "rescue":
            doors = {row[1] for row in f.get("cage", []) if row[0] == "door"}
            door_targets.update(p[2] for p in f.get("pets", []) if p[3] in doors)
            if f["rescue"][2] or "prisoner_loss" in f["flags"]:
                return dict(result("fail", "Prisoner loss", t), pet_skills_targeting_doors=sorted(door_targets))
            freed = max(freed, f["rescue"][1])
        elif check == "seals":
            if f["seals"] > seals:
                seals, seal_tick = f["seals"], t
        elif check == "hell":
            nightmare |= f["difficulty"] == 1
            reached |= nightmare and f["difficulty"] == 2
        elif check == "party":
            if game != f["game"]:
                separate.clear()
                game = f["game"]
            lead = f["heroes"][0]
            members = {p["id"] for p in f["heroes"][1:]}
            for key in set(separate) - members:
                separate.pop(key)
            for p in f["heroes"][1:]:
                key = p["id"]
                if any(h["ghost"] or h["hp"] <= 0 for h in (lead, p)):
                    separate.pop(key, None)
                    continue
                apart = (lead["area"] != p["area"] or
                         math.hypot(lead["x"]-p["x"], lead["y"]-p["y"]) > 45)
                if key in separate and t - separate[key] >= 2250:
                    return result("fail", f"Member {key} apart for 90s", t)
                if apart:
                    separate.setdefault(key, t)
                elif key in separate:
                    reunited |= t - separate.pop(key) >= 25
    if check == "rescue" and freed:
        return dict(result("pass", f"Peak freed {freed}, zero losses"), pet_skills_targeting_doors=sorted(door_targets))
    if check == "seals" and seals:
        return result("pass" if seals == 5 else "fail", f"Peak seals {seals}/5", seal_tick)
    if check == "party" and reunited and not separate:
        return result("pass", "Observed separation and reunion")
    if reached:
        return result("pass", "Entered Hell")
    if check == "hell" and nightmare:
        return result("fail", "Did not reach Hell in budget", last)
    return result("uncovered", f"No qualifying {check} outcome", last)


def native(folder, binary, check, timeout):
    folder.mkdir(parents=True)
    user = folder / "user"
    user.mkdir()
    exe = binary / ("test_autopilot_" + check + lab.EXE)
    with (folder / "console.log").open("wb") as log:
        code = subprocess.run([exe.resolve()], timeout=timeout, stdout=log,
                              stderr=subprocess.STDOUT, env=dict(os.environ, D2D_USER_DIR=str(user),
                              TMPDIR=str(user), TMP=str(user), TEMP=str(user))).returncode
    return result({0: "pass", 77: "skipped"}.get(code, "fail"), f"{exe.name} exit {code}")


def run_one(folder, case, binary, tests, args):
    try:
        if case["mode"] == "native":
            return native(folder, tests, case["check"], args.timeout)
        summary = lab.run_case(binary, case, folder, args.timeout, args.focus)
        status = summary["status"]
        if status not in ("pass", "review"):
            return result("skipped" if status == "skipped" else "error", status)
        header = summary["header"]
        if header["scenario"] != case["mode"] or (case["mode"] == "solo" and header["seed"] != int(case["args"][2])):
            return result("error", "Unexpected recorder scenario or seed")
        outcome = assess(case["check"], lab.lines(folder / "events.jsonl"))
        outcome["alerts"] = summary["alerts"]
        return outcome
    except (OSError, subprocess.TimeoutExpired, ValueError, KeyError, IndexError, TypeError) as exc:
        return result("error", str(exc))


def verdict(candidate, baseline):
    if candidate in UNKNOWN or not baseline:
        return candidate
    if baseline in UNKNOWN:
        return "incomplete"
    if candidate == "fail":
        return "regression" if baseline == "pass" else "still failing"
    return "fixed" if baseline == "fail" else "pass"


def validate(cases):
    seen = set()
    if not isinstance(cases, list) or not cases:
        raise ValueError("Expected a nonempty list of cases")
    for case in cases:
        if case["mode"] == "native":
            lab.validate(dict(case, mode="fixture"))
            if case["check"] not in NATIVE:
                raise ValueError("Unknown native test")
        else:
            lab.validate(case)
            if case["check"] not in {"seals", "hell", "party", "rescue"}:
                raise ValueError("Unknown check")
        name = case["name"].casefold()
        if name in seen:
            raise ValueError("Duplicate case name")
        seen.add(name)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("bin", "tests", "against", "against-tests", "out"):
        parser.add_argument("--" + key, type=Path, required=key in ("bin", "out"))
    parser.add_argument("--suite", type=Path, default=HERE / "regression.json")
    parser.add_argument("--only", action="append")
    parser.add_argument("--timeout", type=int, default=14400)
    parser.add_argument("--focus", type=int)
    args = parser.parse_args(argv)
    try:
        cases = lab.load(args.suite)
        validate(cases)
        if args.only:
            if set(args.only) - {c["name"] for c in cases}:
                parser.error("Unknown case")
            cases = [c for c in cases if c["name"] in args.only]
        if args.timeout <= 0 or (args.focus is not None and args.focus < 0):
            parser.error("Invalid timeout or focus")
        args.out.mkdir(parents=True, exist_ok=False)
    except (OSError, KeyError, ValueError, TypeError) as exc:
        parser.error(str(exc))

    rows = ["# Regression suite", "", "|Case|Baseline|Candidate|Verdict|Evidence|",
            "|---|---|---|---|---|"]
    commands, results = [], {}
    code = 0
    for case in cases:
        name = case["name"]
        dest = args.out / name
        dest.mkdir()
        lab.save(dest / "case.json", [case])
        entry = results[name] = {}
        for side, binary, tests in (("baseline", args.against, args.against_tests),
                                    ("candidate", args.bin, args.tests)):
            if binary:
                if tests is None:
                    tests = binary.parent.parent / "tests" if binary.parent.name == "debug-lab" else binary
                entry[side] = run_one(dest / side, case, binary, tests, args)
        current = entry["candidate"]
        before = entry.get("baseline", {}).get("status")
        state = verdict(current["status"], before)
        if before and case["mode"] != "native" and state not in UNKNOWN | {"incomplete"}:
            try:
                pair = lab.compare(dest / "baseline", dest / "candidate")
                lab.save(dest / "comparison.json", pair)
            except (ValueError, OSError, KeyError) as exc:
                state = "incomplete"
                entry["comparison_error"] = str(exc)
        entry["verdict"] = state
        if state in UNKNOWN | {"incomplete"}:
            code = 2
        elif state in ("fail", "regression", "still failing"):
            code = max(code, 1)
        tick = current["tick"]
        if before in UNKNOWN or state == "fixed":
            tick = entry["baseline"]["tick"]
        cmd = [sys.executable, str(HERE / "regression.py"), "--suite", str((dest / "case.json").resolve()),
               "--out", str((dest / "rerun").resolve()), "--timeout", str(args.timeout)]
        for key in ("bin", "tests", "against", "against_tests"):
            value = getattr(args, key)
            if value:
                cmd.extend(["--" + key.replace("_", "-"), str(value.resolve())])
        if tick is not None:
            cmd.extend(["--focus", str(tick)])
        entry["rerun"] = cmd
        evidence = current["reason"].replace("|", "/").replace("\n", " ")
        if current["tick"] is not None:
            evidence += f" at tick {current['tick']}"
        rows.append(f"|[{name}]({name}/)|{before or '-'}|{current['status']}|{state}|{evidence}|")
        if state != "pass":
            commands.extend(["", "## " + name, "", "```sh", shlex.join(cmd), "```"])
        lab.save(args.out / "results.json", results)
        (args.out / "SUMMARY.md").write_text("\n".join(rows + commands) + "\n", encoding="utf-8")
        print(name, state, evidence, flush=True)
    return code


if __name__ == "__main__":
    sys.exit(main())
