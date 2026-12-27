# SPDX-License-Identifier: GPL-3.0-or-later
"""Run a seven-class Debug Lab matrix or consolidate existing local recordings."""
import argparse
import json
from datetime import datetime, timezone
from pathlib import Path

import deaths
import heatmap
import lab
import regression

CLASSES = ("Amazon", "Sorceress", "Necromancer", "Paladin", "Barbarian", "Druid", "Assassin")
ERRORS = (ValueError, KeyError, IndexError, TypeError, AttributeError, OSError)


def matrix(seeds, minutes):
    if not seeds or len(set(seeds)) != len(seeds):
        raise ValueError("Choose distinct seeds")
    cases = []
    for seed in seeds:
        for i, hero in enumerate(CLASSES):
            case = dict(name=f"{hero.lower()}-{seed}", mode="solo", args=list(map(str, (i, minutes, seed))))
            lab.validate(case)
            cases.append(case)
    return cases


def run(args, cases):
    root = args.out
    root.mkdir(parents=True)
    builds = [("candidate", args.bin)]
    if args.against:
        builds.insert(0, ("baseline", args.against))
    plan = dict(cases=cases, builds=[name for name, _ in builds], checks=args.checks)
    lab.save(root / "plan.json", plan)
    done = {}
    for case in cases:
        for side, binary in builds:
            key = f"matrix/{case['name']}/{side}"
            try:
                outcome = lab.run_case(binary, case, root / key, args.timeout, None)
                done[key] = outcome["status"]
            except ERRORS as exc:
                done[key] = f"error — {exc}"
            print(f"{len(done)}/{len(builds)*len(cases)} {key} {done[key]}", flush=True)
            lab.save(root / "progress.json", done)
    if args.checks:
        options = ["--out", str(root / "checks"), "--timeout", str(args.timeout)]
        for key in ("bin", "against", "tests", "against_tests"):
            if value := getattr(args, key):
                options.extend(["--"+key.replace("_", "-"), str(value)])
        regression.main(options)
    return report(root, root / "report", args.label)


def expected(root):
    if not (root / "plan.json").exists():
        return {}, False
    plan = lab.load(root / "plan.json")
    return {f"matrix/{case['name']}/{side}": case
            for case in plan["cases"] for side in plan["builds"]}, plan["checks"]


def summarize(path, r, death, side):
    areas = list(r["areas"].values())
    hotspot = max(areas, key=lambda a: a["ticks"])
    incidents = [dict(tick=d["tick"], area=d["area"], drop=d["largest_drop"],
                      replay=f"deaths/{death['directory']}/{d['replay']}") for d in death["incidents"]]
    return dict(path=path, side=side, hero=CLASSES[r["hero"]["class"]], seed=r["seed"],
                start=r["hero"]["level"], level=r["end_level"], ticks=r["observed"],
                deaths=sum(a["deaths"] for a in areas), stalls=sum(a["stalls"] for a in areas),
                hotspot=hotspot["name"], duration=hotspot["ticks"], incidents=incidents,
                warnings=list(death["warnings"]), regressions=[], alerts={})


def consolidate(root, out):
    coverage = lab.load(out / "heatmap/heatmap.json")
    evidence = lab.load(out / "deaths/deaths.json")
    planned, wants_checks = expected(root)
    records = {Path(k).as_posix(): v for k, v in coverage["runs"].items()}
    evidence = {Path(k).as_posix(): v for k, v in evidence.items()}
    problems = {Path(k).as_posix(): v for k, v in coverage["excluded"].items()}
    checks, rows = [], []
    issues = []
    for file in sorted(root.rglob("results.json")):
        if file.is_relative_to(out):
            continue
        try:
            for name, entry in lab.load(file).items():
                checks.append(dict(name=(file.parent.relative_to(root)/name).as_posix(),
                                   verdict=entry["verdict"], reason=entry["candidate"]["reason"],
                                   tick=entry["candidate"]["tick"]))
        except ERRORS as exc:
            issues.append(f"{file.relative_to(root)} — {exc}")
    if wants_checks:
        found = {c["name"] for c in checks}
        for c in lab.load(lab.HERE / "regression.json"):
            if "checks/"+c["name"] not in found:
                issues.append("Missing check " + c["name"])
    progress = lab.load(root/"progress.json") if (root/"progress.json").exists() else {}
    for path in sorted(set(records) | set(problems) | set(planned)):
        if path not in records:
            issues.append(path+" — "+problems.get(path, progress.get(path, "not recorded")))
            continue
        r = records[path]
        folder = root if path == root.name and (root / "events.jsonl").exists() else root/path
        side = "baseline" if folder.name == "baseline" else "candidate"
        try:
            item = summarize(path, r, evidence[path], side)
            item["group"] = "matrix" if path in planned or path.startswith("matrix/") else (
                "checks" if path.startswith("checks/") or (r.get("case") or {}).get("check") else "other")
            warnings = item["warnings"]
            if r["missing"]:
                warnings.append(f"{r['missing']} unassigned ticks")
            if path in planned:
                case = planned[path]
                cls, minutes, seed = map(int, case["args"])
                if (case != r["case"] or r["scenario"] != "solo" or r["seed"] != seed
                        or r["hero"]["class"] != cls):
                    warnings.append("Recording differs from planned class, seed or case")
                if r["observed"] + r["missing"] < minutes * 60 * 25:
                    warnings.append("Shorter than planned duration")
            if (folder/"performance.json").exists():
                perf = lab.load(folder/"performance.json")
                item["alerts"] = perf["alerts"]
                if perf["status"] not in ("pass", "review"):
                    warnings.append("Incomplete performance data")
            if side == "candidate" and folder.name == "candidate" and (
                    folder.with_name("baseline").is_dir() or Path(path).with_name("baseline").as_posix() in planned):
                baseline = r.get("baseline")
                if not baseline:
                    warnings.append("Baseline unavailable or incompatible")
                elif (folder/"performance.json").exists() and (folder.with_name("baseline")/"performance.json").exists():
                    pair = lab.compare(folder.with_name("baseline"), folder)
                    if pair["comparable"]:
                        item.update(regressions=pair["regressions"], delta=pair["delta"],
                                    first=pair.get("first_observed_difference"))
                    else:
                        warnings.append("Incomplete comparison")
                else:
                    warnings.append("Missing paired performance reports")
            if path in planned and not (folder/"performance.json").exists():
                warnings.append("Missing run summary")
            rows.append(item)
        except ERRORS as exc:
            issues.append(f"{path} — {exc}")
    return rows, checks, issues


def report(root, out, label):
    if not any(root.rglob("events.jsonl")) and not any(root.rglob("run.json")):
        raise ValueError("No recorder data or run metadata")
    out.mkdir(parents=True)
    heatmap.main([str(root), "--out", str(out/"heatmap")])
    deaths.main([str(root), "--out", str(out/"deaths")])
    rows, checks, issues = consolidate(root, out)
    bad = any(c["verdict"] in ("fail", "regression", "still failing") for c in checks)
    incomplete = any(c["verdict"] in regression.UNKNOWN | {"incomplete"} for c in checks)
    for row in rows:
        if row["warnings"]:
            issues.append(row["path"]+" — "+", ".join(row["warnings"]))
            row["status"] = "incomplete"
        elif row["regressions"]:
            row["status"] = "flagged"
            bad = True
        else:
            row["status"] = "review" if row["alerts"] or row["deaths"] or row["stalls"] else "clear"
    code = 2 if issues or incomplete or not rows else int(bad)
    data = dict(label=label, created=datetime.now(timezone.utc).strftime("%Y-%m-%d %H:%M UTC"),
                runs=rows, checks=checks, issues=issues, code=code)
    lab.save(out/"dashboard.json", data)
    template = (lab.HERE/"overnight.html").read_text(encoding="utf-8")
    text = json.dumps(data, ensure_ascii=True, allow_nan=False).replace("<", "\\u003c")
    (out/"index.html").write_text(template.replace("__REPORT__", text), encoding="utf-8")
    print(out/"index.html", len(rows), "recordings,", len(checks), "checks,", len(issues), "coverage issues")
    return code


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_subparsers(dest="mode", required=True)
    launch = modes.add_parser("run")
    launch.add_argument("--bin", required=True, type=Path)
    for option in ("against", "tests", "against-tests"):
        launch.add_argument("--"+option, type=Path)
    launch.add_argument("--checks", action="store_true")
    launch.add_argument("--seeds", nargs="+", type=int, default=[4660, 8128, 17489])
    launch.add_argument("--minutes", type=int, default=330)
    launch.add_argument("--timeout", type=int, default=14400)
    existing = modes.add_parser("report")
    existing.add_argument("root", type=Path)
    for mode in (launch, existing):
        mode.add_argument("--out", required=True, type=Path)
        mode.add_argument("--label", default="Overnight tests")
    args = parser.parse_args(argv)
    if args.out.exists():
        parser.error("Choose a fresh output directory")
    try:
        if args.mode == "report":
            return report(args.root, args.out, args.label)
        if args.timeout <= 0:
            parser.error("Use a positive wall timeout in seconds")
        return run(args, matrix(args.seeds, args.minutes))
    except ERRORS as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    raise SystemExit(main())
