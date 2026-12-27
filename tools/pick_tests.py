# SPDX-License-Identifier: GPL-3.0-or-later
"""Advisory D2Decomp test selection. Always run the full suite before pushing."""
import argparse
import json
import math
import os
import re
import statistics
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HEADERS = {".h", ".hh", ".hpp", ".hxx", ".inl", ".inc"}
SOURCES = {".cpp", ".cc", ".c", ".cxx"}
WORD = re.compile(r"\b[A-Za-z_]\w*\b")


def read(p):
    return p.read_text(encoding="utf-8", errors="replace") if p.is_file() else ""


def command(root, *args):
    return subprocess.check_output(args, cwd=root, stderr=subprocess.PIPE).decode("utf-8", "surrogateescape")


def changes(root, base):
    commit = command(root, "git", "rev-parse", "--verify", "--end-of-options", base+"^{commit}").strip()
    tracked = command(root, "git", "diff", "--name-only", "--no-renames", "-z", commit, "--")
    new = command(root, "git", "ls-files", "--others", "--exclude-standard", "-z")
    return commit, sorted(set((tracked+new).split("\0"))-{""})


def key(path, directory):
    return os.path.normcase(os.path.abspath(directory/path)).replace("\\", "/")


def model(root, build, config):
    reply = build/".cmake/api/v1/reply"
    indices = sorted(reply.glob("index-*.json"))
    if not indices:
        return None
    index = json.loads(read(indices[-1]))
    item = next((o for o in index["objects"] if o["kind"] == "codemodel" and o["version"]["major"] == 2), None)
    if not item:
        return None
    data = json.loads(read(reply/item["jsonFile"]))
    if key(data["paths"]["source"], root) != key(".", root):
        raise ValueError("CMake source directory mismatch")
    configs = data["configurations"]
    cfg = next((c for c in configs if c["name"].lower() == config.lower()), None)
    if not cfg and len(configs) != 1:
        raise ValueError("Select an available --config")
    cfg = cfg or configs[0]
    ids = {t["id"]: t["name"] for t in cfg["targets"]}
    edges, owners, outputs = defaultdict(set), defaultdict(set), {}
    for target in cfg["targets"]:
        name = target["name"]
        obj = json.loads(read(reply/target["jsonFile"]))
        edges[name].update(ids[d["id"]] for d in obj.get("dependencies", []))
        for s in obj.get("sources", []):
            owners[key(s["path"], root)].add(name)
        for a in obj.get("artifacts", []):
            outputs[key(a["path"], build)] = name
    return edges, owners, outputs, cfg["name"]


def ninja(text, build):
    result = defaultdict(set)
    target = None
    for line in text.splitlines():
        if line and not line[0].isspace():
            match = re.search(r"(?:^|/)CMakeFiles/([^/]+)\.dir/", line.replace("\\", "/"))
            target = match[1] if match and "(VALID)" in line else None
        elif line.strip() and target:
            result[key(line.strip(), build)].add(target)
    return result


def inventory(root, configured=None, outputs=None, build=None):
    # tests/CMakeLists.txt registers each test_*.cpp under its exact stem.
    tests, links, text = {}, defaultdict(set), {}
    for src in (root/"tests").rglob("test_*.cpp"):
        name = src.stem
        raw = read(src)
        tests[name] = {name}
        for kind, values in re.findall(r"^// test-(links|sources):[ \t]*(.*)$", raw, re.M):
            if kind == "links":
                links[name].update(values.split())
            else:
                raw += "\n"+"\n".join(read(root/p.strip('"')) for p in values.split())
        text[name] = set(WORD.findall(re.sub(r"//[^\n]*|/\*.*?\*/", "", raw, flags=re.S)))
    cmake = read(root/"tests/CMakeLists.txt")
    acts = re.search(r"foreach\s*\(act\s+([\d ]+)\)", cmake)
    for name, body in re.findall(r"add_test\(NAME\s+(\S+)\s+([^)]*)\)", cmake):
        if name == "${name}":
            continue
        variants = [name.replace("${act}", n) for n in acts[1].split()] if acts and "${act}" in name else [name]
        for v in variants:
            if configured is None or v in configured:
                tests.setdefault(v, set()).update(re.findall(r"\$<TARGET_FILE:([^>]+)>", body))
    if configured is not None:
        for name, args in configured.items():
            targets = tests.setdefault(name, set())
            for arg in args:
                if key(arg, build) in outputs:
                    targets.add(outputs[key(arg, build)])
    return tests, links, text


def closure(names, edges):
    seen, pending = set(), list(names)
    while pending:
        n = pending.pop()
        if n in seen:
            continue
        seen.add(n)
        if n.endswith("_shared"):
            pending.append(n[:-7])
        pending.extend(edges.get(n, ()))
    return seen


def symbols(root, commit, path):
    patch = command(root, "git", "diff", "--no-ext-diff", "--no-textconv", "-U0", commit, "--", path)
    # Git supplies enclosing function names on C++ hunk headers. New
    # definitions may only appear in the added lines. Never exclude on this.
    hints = set()
    for line in patch.splitlines():
        if line.startswith("@@"):
            body = line.split("@@")[-1]
        elif line.startswith(("+", "-")) and "{" in line:
            body = line[1:]
        else:
            continue
        match = re.match(r"^\s*(?:[\w:<>,*&]+\s+)+([\w:]+)\s*\(", body)
        if match and not body.lstrip().startswith(("return ", "if ", "for ")):
            hints.add(match[1].split("::")[-1])
    return hints - {"main"}


def source_hints(root, owners, edges):
    # Literal CMake declarations improve ranking during first configure.
    # Conditions and generator expressions make these unsuitable for exclusion.
    for base in ("components", "apps"):
        for path in (root/base).rglob("CMakeLists.txt"):
            raw = re.sub(r"#[^\n]*", "", read(path))
            for kind, target, body in re.findall(
                    r"\b(add_library|add_executable|target_sources|target_link_libraries)\(\s*([\w.-]+)\s+([^)]*)\)", raw):
                for field in body.split():
                    field = field.strip('"')
                    if kind == "target_link_libraries":
                        if field not in ("PUBLIC", "PRIVATE", "INTERFACE"):
                            edges[target].add(field)
                    elif Path(field).suffix.lower() in SOURCES:
                        owners[key(field, path.parent)].add(target)


def select_tests(tests, tokens, edges, owners, deps, changed, hints, fallback=None):
    reasons = {}
    for path in changed:
        ext = Path(path).suffix.lower()
        if ext == ".md":
            continue  # prose: no test reads it
        impacted = owners.get(path, set()) | deps.get(path, set())
        broad = fallback
        if ext in HEADERS:
            # A Ninja database only contains previously compiled objects.
            broad = "header may reach shared or unbuilt objects"
        elif ext not in SOURCES:
            broad = "build, data or unclassified input"
        elif not impacted:
            broad = "unmapped or removed source"
        for name, targets in tests.items():
            direct = targets & impacted
            reach = closure(targets, edges) & impacted
            uses = hints.get(path, set()) & tokens.get(name, set())
            if direct:
                rank, why = 0, "compiled dependency of "+sorted(direct)[0]
            elif uses and (reach or not impacted):
                rank, why = 1, "test references changed-line symbol "+sorted(uses)[0]
            elif reach:
                rank, why = 2, "links "+sorted(reach)[0]
            elif broad or not targets or not targets.issubset(edges):
                rank, why = 3, broad or "unresolved CTest target"
            else:
                continue
            reason = (rank, f"{why} ({os.path.relpath(path, ROOT) if os.path.isabs(path) and Path(path).drive.lower() == ROOT.drive.lower() else path})")
            if name not in reasons or reason < reasons[name]:
                reasons[name] = reason
    return reasons


def costs(path):
    result = {}
    for line in read(path).splitlines():
        if line.strip() == "---":
            break
        try:
            name, count, value = line.rsplit(None, 2)
            seconds = float(value)
            if int(count) > 0 and math.isfinite(seconds) and seconds > 0:
                result[name] = seconds
        except ValueError:
            continue
    return result


def related(reasons):
    """Those that compile, name or link what changed, without the ones only picked to be safe."""
    return {name: reason for name, reason in reasons.items() if reason[0] < 3}


def schedule(reasons, tests, times, minutes):
    known = [times[n] for n in reasons if n in times]
    guess = statistics.median(known or list(times.values()) or [60.0])
    used, selected, omitted = 0.0, [], []
    for name in sorted(reasons, key=lambda n: (reasons[n][0], times.get(n, guess), n)):
        seconds = times.get(name, guess)
        row = dict(test=name, reason=reasons[name][1], targets=sorted(tests[name]) or ["all"],
                   seconds=seconds, estimated=name not in times)
        if minutes is not None and used+seconds > 60*minutes:
            omitted.append(row)
        else:
            selected.append(row)
            used += seconds
    targets = sorted({t for r in selected for t in r["targets"]})
    return dict(selected=selected, omitted=omitted, seconds=used, targets=[] if "all" in targets else targets,
                default_build="all" in targets)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base")
    parser.add_argument("--build", type=Path, default=Path("build"))
    parser.add_argument("--config", default="Release")
    parser.add_argument("--budget", type=float, help="minutes of estimated serial testing")
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--related", action="store_true", help="leave out tests only picked to be safe")
    parser.add_argument("--query", action="store_true", help="request codemodel-v2 on next CMake configure")
    args = parser.parse_args()
    if args.budget is not None and (not math.isfinite(args.budget) or args.budget < 0):
        parser.error("Budget must be finite and nonnegative")
    build = args.build.resolve()
    commit, paths = changes(ROOT, args.base)
    if args.query:
        query = build/".cmake/api/v1/query/codemodel-v2"
        query.parent.mkdir(parents=True, exist_ok=True)
        query.touch()
    warnings = []
    edges, owners, outputs, config = defaultdict(set), defaultdict(set), {}, args.config
    try:
        graph = model(ROOT, build, args.config)
        if graph:
            edges, owners, outputs, config = graph
        else:
            warnings.append("No CMake codemodel. Use --query then reconfigure.")
    except (ValueError, OSError, KeyError) as exc:
        warnings.append(f"Unusable codemodel ({exc})")
    configured = None
    if (build/"CTestTestfile.cmake").exists():
        try:
            options = ["-C", config] if config else []
            info = json.loads(command(build, "ctest", "--show-only=json-v1", *options))
            configured = {t["name"]: t.get("command", []) for t in info["tests"]}
        except (OSError, subprocess.CalledProcessError, ValueError, KeyError):
            pass
    if not configured:
        warnings.append("CTest inventory unavailable. Showing source registrations, including optional tests.")
        configured = None
    tests, links, tokens = inventory(ROOT, configured, outputs, build)
    if warnings:
        source_hints(ROOT, owners, edges)
    elif any(name not in edges for name in tokens):
        warnings.append("Test targets changed. Reconfigure CMake.")
    for src in (ROOT/"tests").rglob("test_*.cpp"):
        owners[key(src, ROOT)].add(src.stem)
    for name, values in links.items():
        edges[name].update(values)
    deps = {}
    if (build/"build.ninja").exists():
        try:
            cache = re.search(r"^CMAKE_MAKE_PROGRAM:FILEPATH=(.+)$", read(build/"CMakeCache.txt"), re.M)
            deps = ninja(command(build, cache[1] if cache else "ninja", "-t", "deps"), build)
        except (OSError, subprocess.CalledProcessError):
            print("Ninja deps unavailable. Header edits still select all tests.", file=sys.stderr)
    files = {key(p, ROOT): p for p in paths}
    hints = {p: symbols(ROOT, commit, rel) for p, rel in files.items() if Path(p).suffix.lower() in SOURCES | HEADERS}
    reasons = select_tests(tests, tokens, edges, owners, deps, files, hints, warnings[0] if warnings else None)
    unsure = len(reasons)-len(related(reasons))
    if args.related:
        reasons = related(reasons)
        warnings.append(f"--related left out {unsure} tests picked only to be safe.")
    result = schedule(reasons, tests, costs(build/"Testing/Temporary/CTestCostData.txt"), args.budget)
    result.update(base=commit, changed=paths, warnings=warnings, config=config)
    if args.json:
        print(json.dumps(result, indent=2))
        return
    for msg in warnings:
        print(msg, file=sys.stderr)
    for group in ("selected", "omitted"):
        for row in result[group]:
            estimate = "~" if row["estimated"] else ""
            print(f"{group}\t{row['test']}\t{estimate}{row['seconds']:.2f}s\t{','.join(row['targets'])}\t{row['reason']}")
    print(f"Estimated serial time {result['seconds']/60:.2f} min. Omitted {len(result['omitted'])}.")
    if result["selected"]:
        cmd = ["cmake", "--build", str(build)]
        if config:
            cmd.extend(["--config", config])
        if result["targets"]:
            cmd.extend(["--target", *result["targets"]])
        print(subprocess.list2cmdline(cmd))
    print("Quick check only. Run the full suite before pushing.")


if __name__ == "__main__":
    main()
