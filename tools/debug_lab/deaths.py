# SPDX-License-Identifier: GPL-3.0-or-later
"""Build reports of the lead hero's deaths and flights from one Debug Lab recording or a suite."""
import argparse
import heapq
import html
import json
import math
from collections import Counter, deque
from pathlib import Path

import lab

HZ = 25
WINDOW = 10 * HZ


def frames(folder, meta):
    def stream(name):
        previous = -1
        for row in lab.lines(folder / name):
            if "tick" not in row:
                if name == "events.jsonl":
                    meta.update(row)
                continue
            if type(row["tick"]) is not int or row["tick"] <= previous:
                raise ValueError(f"Unordered ticks in {name}")
            previous = row["tick"]
            yield row

    last = None
    for row in heapq.merge(stream("events.jsonl"), stream("detail.jsonl"), key=lambda f: f["tick"]):
        if last and row["tick"] == last["tick"]:
            if row != last:
                raise ValueError("Conflicting observations at the same tick")
            continue
        meta["last_observation"] = row["tick"]
        yield row
        last = row


def incidents(rows, warnings):
    history = deque()
    previous = None
    for f in rows:
        hero = f["heroes"][0]
        if previous and (previous["game"], previous["area"], previous["heroes"][0]["id"]) != (
                f["game"], f["area"], hero["id"]):
            history.clear()
        while history and history[0]["tick"] < f["tick"] - WINDOW:
            history.popleft()
        history.append(f)
        delta = f["deaths"] - previous["deaths"] if previous else 0
        marked = "death" in f["flags"]
        fled = "flight" in f["flags"]
        if delta > 1 or (not previous and f["deaths"] > int(marked)):
            warnings.append(f"Death counter includes unlocated events at tick {f['tick']}")
        if marked or delta > 0:
            yield list(history), "flag" if marked else "counter increase"
        elif fled:
            yield list(history), "flight"
        previous = f


def describe(window, source):
    end = window[-1]
    tick = end["tick"]
    hero = end["heroes"][0]
    samples = []
    drops = []
    orders = []
    for f in window:
        h = f["heroes"][0]
        t = f["tick"]
        if samples:
            prior = samples[-1]
            loss = prior["hp"] - h["hp"]
            if loss > 0:
                drops.append(dict(start=prior["tick"], end=t, loss=loss))
        samples.append(dict(tick=t, hp=h["hp"], maximum=h["max_hp"], mana=h["mana"],
                            x=h["x"], y=h["y"], phase=f["phase"]))
        if t < tick:
            orders.extend(dict(c, tick=t) for c in f["commands"] if c["player"] == hero["id"])
    prior = window[-2] if len(window) > 1 else None
    nearby = None
    if prior:
        h = prior["heroes"][0]
        allies = [p for p in prior["heroes"][1:] if p["hp"] > 0 and not p["ghost"]]
        nearby = sum(p["area"] == h["area"] and math.hypot(p["x"]-h["x"], p["y"]-h["y"]) <= 45
                     for p in allies)
    enemies = next((f for f in reversed(window[:-1]) if f["enemies"]), None)
    largest = max(drops, key=lambda d: d["loss"], default=None)
    low = next((s["tick"] for s in samples[:-1] if 0 < 4*s["hp"] <= s["maximum"]), None)
    selected = {samples[0]["tick"], tick, tick-1, low}
    if largest:
        selected.update((largest["start"], largest["end"]))
    timeline = [s for s in samples if s["tick"] in selected or (tick-s["tick"]) % HZ == 0]
    return dict(game=end["game"], area=end["area"], tick=tick, source=source,
                hero=hero["name"], difficulty=end["difficulty"], observations=len(window),
                start=samples[0]["tick"], missing_ticks=tick-samples[0]["tick"]+1-len(window),
                objective=prior["objective"] if prior else None, largest_drop=largest,
                first_low_hp=low, allies_within_45=nearby,
                enemy_sample=dict(tick=enemies["tick"], count=len(enemies["enemies"])) if enemies else None,
                last_orders=orders[-5:], timeline=timeline)


def analyze(folder, dest):
    dest.mkdir(parents=True)
    meta, warnings, reports = {}, [], []
    template = (lab.HERE / "viewer.html").read_text(encoding="utf-8")
    for window, source in incidents(frames(folder, meta), warnings):
        info = describe(window, source)
        tick = info["tick"]
        info["replay"] = f"death-{tick}.html"
        data = json.dumps(window, ensure_ascii=True).replace("<", "\\u003c")
        page = template.replace("__FOCUS__", str(tick)).replace("__FRAMES__", data)
        (dest / info["replay"]).write_text(page, encoding="utf-8")
        reports.append(info)
    if meta.get("schema") != 1 or meta.get("tick_ms") != 40:
        raise ValueError("Expected recorder schema 1 at 25 Hz")
    if "last_observation" not in meta:
        warnings.append("No recorded frames")
    if "end_tick" in meta and meta.get("last_observation") != meta["end_tick"]:
        warnings.append("Last observation differs from end marker")
    if "end_tick" not in meta:
        warnings.append("Missing end marker. Only partial evidence is available.")
    if (folder / "run.json").exists():
        status = lab.load(folder / "run.json")["status"]
        if status != "pass":
            warnings.append(f"Process status {status}")
    return dict(metadata=meta, warnings=warnings, incidents=reports)


def clean(text):
    return html.escape(str(text)).replace("\n", " ").replace("|", "&#124;").replace("[", "&#91;")


def markdown(r, link):
    tick = r["tick"]
    title = f"Game {r['game']+1} · {clean(r['hero'])} · area {r['area']} · tick {tick}"
    lines = ["", f"### {title}", "", f"[Open replay]({link}/{r['replay']}) · {r['source']} · "
             f"{r['observations']}/{WINDOW+1} frames · {r['missing_ticks']} missing ticks within window",
             "", f"Prior objective — {clean(r['objective'] or 'unknown')}"]
    if r["observations"] < WINDOW+1:
        lines.append("- Partial history. Earlier or intermediate changes may be missing.")
    if d := r["largest_drop"]:
        lines.append(f"- Largest observed HP decrease was {d['loss']} over {d['end']-d['start']} tick{'s' if d['end']-d['start'] != 1 else ''} "
                     f"({d['start']} to {d['end']}).")
    if r["first_low_hp"] is not None:
        lines.append(f"- First observed at or below 25% life {(tick-r['first_low_hp'])/HZ:.2f}s before detection.")
    if e := r["enemy_sample"]:
        lines.append(f"- Last nonempty enemy sample showed {e['count']} at tick {e['tick']}.")
    if r["allies_within_45"] is not None:
        lines.append(f"- Living allies within 45 cells at the prior observation — {r['allies_within_45']}.")
    lines += ["", "|Tick|Seconds before|HP|Mana|Phase|", "|---:|---:|---:|---:|---|"]
    for s in r["timeline"]:
        lines.append(f"|{s['tick']}|{(tick-s['tick'])/HZ:.2f}|{s['hp']}/{s['maximum']}|{s['mana']}|{clean(s['phase'])}|")
    lines += ["", "Last recorded orders before detection", ""]
    for order in r["last_orders"]:
        lines.append("- " + " · ".join(f"{k}={clean(v)}" for k, v in order.items() if k != "player"))
    if not r["last_orders"]:
        lines.append("No prior orders recorded in this window.")
    return lines


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args(argv)
    paths = sorted({p.parent for name in ("events.jsonl", "run.json") for p in args.root.rglob(name)})
    if not paths:
        parser.error("No Debug Lab runs found")
    if args.out.exists():
        parser.error("Use a fresh output directory")
    args.out.mkdir(parents=True)
    results, counts, details = {}, Counter(), []
    rows = ["# Lead hero deaths and flights", "",
            "Recorder observations only. HP changes can combine multiple effects. The killer and damage type are unknown.",
            "", "|Run|Seed|Observed incidents|Coverage|", "|---|---|---:|---|"]
    failed = False
    for index, folder in enumerate(paths, 1):
        name = str(folder.relative_to(args.root)) if folder != args.root else folder.name
        link = f"run-{index}"
        try:
            report = analyze(folder, args.out / link)
        except (OSError, ValueError, KeyError, IndexError, TypeError) as exc:
            report = dict(metadata={}, warnings=[str(exc)], incidents=[])
        results[name] = report
        report["directory"] = link
        issues = report["warnings"]
        failed |= bool(issues)
        records = report["incidents"]
        rows.append(f"|{clean(name)}|{report['metadata'].get('seed','?')}|{len(records) if not issues else 'partial ('+str(len(records))+')'}|"
                    f"{clean(' / '.join(issues)) if issues else 'end marker present'}|")
        if records:
            details.extend(["", f"## {clean(name)}"])
        for r in records:
            counts[(r["source"] == "flight", r["difficulty"], r["area"])] += 1
            details.extend(markdown(r, link))
    if counts:
        rows.extend(["", "## Observed incidents across all runs", ""])
        rows.extend(f"- {'Flights' if fled else 'Deaths'}, difficulty {d}, area {a} — {n}" for (fled, d, a), n in counts.most_common())
    lab.save(args.out / "deaths.json", results)
    (args.out / "DEATHS.md").write_text("\n".join(rows+details)+"\n", encoding="utf-8")
    print(args.out / "DEATHS.md", sum(counts.values()), "observed incidents")
    return 2 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
