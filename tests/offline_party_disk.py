# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the real offline client with disposable saves and a nondefault roster, once with the shared stash open."""
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import devctl_client

exe = Path(sys.argv[1]).resolve()
data = Path(os.environ.get("D2_MPQ_DIR", ""))
if not (data / "d2data.mpq").is_file():
    sys.exit(77)

plans = {"Lyra": 1, "Galen": 2, "Nox": 1, "Kira": 0, "Rowan": 2}
roster = b"1\n1 2\n0 1\n1 1\n1 0\n1 2\n0 0\n0 0\n"


def run(home, previous=None, ordinary=False):
    saves = home / "save"
    folder = saves / "Lyra-party" if ordinary else home / "offline-party"
    sock = str(home / "ctl")
    env = dict(os.environ, D2D_USER_DIR=str(home))
    start = ["--autopilot", "--start-screen", "charselect"] if ordinary else ["--offline-party"]
    args = [str(exe), "--headless", *start, "--seed", "4660",
            "--toggle", "paladin_companion=on,shared_stash=" + ("on" if ordinary else "off"), "--data", str(data), "--devctl", sock]
    proc = subprocess.Popen(args, env=env, cwd=home)

    def cmd(line, answer="ok"):
        with devctl_client.connect(sock, 20) as stream:
            stream.sendall((line + "\n").encode())
            out = b""
            while not out.endswith(b"\n") or not out.splitlines()[-1].startswith((b"ok", b"err")):
                chunk = stream.recv(65536)
                assert chunk, (line, out)
                out += chunk
        rows = out.decode().splitlines()
        assert rows[-1].startswith(answer), (line, rows)
        return rows

    def frames(count):
        def frame():
            return int(cmd("info")[0].split("frame=")[1].split()[0])
        target = frame() + count
        deadline = time.monotonic() + 20
        while frame() < target:
            assert time.monotonic() < deadline
            time.sleep(0.02)

    def snapshot(difficulty, reloaded=False):
        rows = [row.split() for row in cmd("debug offline status")[:-1]]
        assert [row[0] for row in rows] == list(plans), rows
        cmd("save")
        assert (folder / "roster.txt").read_bytes() == roster
        assert {path.stem for path in folder.glob("*.d2s")} == (set(plans) - {"Lyra"} if ordinary else set(plans))
        if ordinary:
            assert [path.stem for path in saves.glob("*.d2s")] == ["Lyra"]
        result = {}
        for index, row in enumerate(rows):
            name = row[0]
            gold = 1777 if reloaded and name == "Lyra" else 1000 + index
            assert list(map(int, row[1:7])) == [plans[name], difficulty, 2, 550 + index, gold, 1], row
            items = sorted(row[8:])
            assert any(item.split(":")[1] == "1" for item in items), row
            assert any(item.split(":")[1] == "2" for item in items), row
            store = saves if ordinary and name == "Lyra" else folder
            raw = (store / (name + ".d2s")).read_bytes()
            companion = (store / (name + ".companion")).read_bytes()
            assert companion, name
            # Compare the complete item records too, including properties not shown by devctl.
            inventory = raw[raw.index(b"JM", 0x2FD):]
            # Header blocks read and written in components/d2s/d2s.hpp and d2s_write.hpp.
            assert [value >> 7 for value in raw[0xA8:0xAB]] == [int(slot == difficulty) for slot in range(3)]
            quests = raw[0x159:0x1B9]
            normal = raw[0x283:0x288]
            assert quests[2] & 1 and normal[0] & (2 << index), (name, quests, normal)
            if difficulty:
                nightmare = raw[0x29B:0x2A0]
                assert nightmare == bytes([1, 0, 0, 0, 0]), (name, nightmare)
                assert not any(raw[0x1B9:0x219]), (name, raw[0x1B9:0x219])
            result[name] = (row[7], items, quests, normal, inventory, companion)
        print("Validated", difficulty, list(result), flush=True)
        return result

    try:
        for _ in range(600):
            if Path(sock).exists():
                break
            assert proc.poll() is None, proc.returncode
            time.sleep(0.1)
        if ordinary:
            frames(5)
            cmd("key Return")
            frames(5)
        cmd("autopilot pause")
        if ordinary:
            assert snapshot(0) == previous
            cmd("debug offline restart")
            assert snapshot(0) == previous
            cmd("debug offline next")
            assert snapshot(1) == previous
            # The shared stash is beside the leader, whose save is written with it; the party's folder has none.
            assert (saves / "shared-softcore-expansion.d2stash").is_file()
            assert not list(folder.glob("shared-*"))
            # With that save failing (its journal's name taken by a folder), no restart: it would double what left the stash.
            blocked = saves / "shared-stash.journal"
            (blocked / "in the way").mkdir(parents=True)
            cmd("debug offline restart", "err Save failed")
            (blocked / "in the way").rmdir()
            blocked.rmdir()
            assert snapshot(1) == previous
        elif previous is None:
            cmd("debug offline seed")
            previous = snapshot(0)
            # Also exercise the character-select path using only this test's own Normal saves.
            party = saves / "Lyra-party"
            party.mkdir(parents=True)
            (party / "roster.txt").write_bytes(roster)
            for name in plans:
                for suffix in (".d2s", ".companion"):
                    target = saves if name == "Lyra" else party
                    (target / (name + suffix)).write_bytes((folder / (name + suffix)).read_bytes())
            cmd("debug offline restart")
            assert snapshot(0) == previous
            # The timeout must write every hero before the next explicit save.
            for name in plans:
                (folder / (name + ".d2s")).rename(folder / (name + ".before-timeout"))
            cmd("debug offline timeout")
            assert {path.stem for path in folder.glob("*.d2s")} == set(plans)
            frames(10)
            players = [row.split("\t") for row in cmd("debug players")[:-1]]
            assert len(players) == len(plans) and all(row[6] == "0" for row in players), players
            assert snapshot(0) == previous
            cmd("debug offline next")
            # No explicit save yet. Followers came from the Normal files just written by restart.
            for name in plans:
                assert (folder / (name + ".d2s")).read_bytes()[0xA8] & 0x80, name
            assert snapshot(1) == previous
            # A fresh change detectable only if Save and Exit actually writes the leader.
            cmd("debug stat 14 1777")
        else:
            assert snapshot(1, reloaded=True) == previous
        for _ in range(6):
            state = cmd("state")[0]
            if "screen=charselect" in state:
                break
            if "gamemenu=0:" in state:
                cmd("key Escape")
            else:
                cmd("key Up")
                frames(2)
                cmd("key Return")
            frames(6)
        assert "screen=charselect" in cmd("state")[0], cmd("state")
        cmd("quit")
        assert proc.wait(timeout=30) == 0
        return previous
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()


def restart_keeps_time(home):
    """The bot starts a new game from inside the tick loop: the World's clock starts from now, or it races to catch up."""
    sock = str(home / "ctl")
    proc = subprocess.Popen([str(exe), "--headless", "--offline-party", "--seed", "4660", "--frame-clock", "stepping", "--fps-cap", "1000",
                             "--data", str(data), "--devctl", sock], env=dict(os.environ, D2D_USER_DIR=str(home)), cwd=home)

    def cmd(line):
        with devctl_client.connect(sock, 20) as stream:
            stream.sendall((line + "\n").encode())
            out = b""
            while not out.endswith(b"\n") or not out.splitlines()[-1].startswith((b"ok", b"err")):
                chunk = stream.recv(65536)
                assert chunk, (line, out)
                out += chunk
        rows = out.decode().splitlines()
        assert rows[-1] == "ok", (line, rows)
        return rows

    def fallen():
        return any(row.split("\t")[6] == "1" for row in cmd("debug players")[:-1])

    try:
        for _ in range(600):
            if Path(sock).exists():
                break
            assert proc.poll() is None, proc.returncode
            time.sleep(0.1)
        cmd("autopilot pause")
        cmd("debug offline fall")
        deadline = time.monotonic() + 60
        while fallen():
            assert time.monotonic() < deadline, "no new game"
            time.sleep(0.02)
        behind = int(cmd("debug offline clock")[0])
        print("Behind after a new game:", behind, "ms", flush=True)
        assert behind < 40, behind
    finally:
        proc.kill()
        proc.wait()


with tempfile.TemporaryDirectory(prefix="party-", dir=Path.cwd()) as tmp:
    root = Path(tmp)
    (root / "offline-party").mkdir()
    (root / "offline-party" / "roster.txt").write_bytes(roster)
    patch = os.environ.get("D2_PATCH_INSTALLER")
    if patch:
        (root / "d2d.cfg").write_text(f"patch = {patch}\n", encoding="utf-8")
    baseline = run(root)
    run(root, baseline)
    run(root, baseline, ordinary=True)
    restart_keeps_time(root)
