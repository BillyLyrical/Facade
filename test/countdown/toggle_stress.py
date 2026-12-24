#!/usr/bin/env python3
"""Toggle stress: countdown 1w↔2w repeatedly; catch 2→1 leaving no RUNNING surface.

Repro for handoff issue 3. Temp/logs under test/countdown/tmp_toggle/.
"""
from __future__ import annotations

import json
import os
import select
import shutil
import sqlite3
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
WORK = HERE / "tmp_toggle"
LOG = HERE / "log_toggle"

FACADED = ROOT / "facade/src/broker/facaded"
CTL = ROOT / "faces/facade-ctl/facade-ctl"
COUNTDOWN = ROOT / "apps/countdown/countdown"
VEN = ROOT / "faces/veneer/veneer"
FLINT = ROOT / "faces/flintlock/flintlock"

N_ROUNDS = int(os.environ.get("TOGGLE_ROUNDS", "8"))
DISPLAY = os.environ.get("DISPLAY", "localhost:11.0")


def build_env() -> dict:
    env = os.environ.copy()
    nng_dir = env.get("NNG_DIR", str(ROOT.parent / "nng"))
    ld = [str(ROOT / "facade/lib"), str(Path(nng_dir) / "build")]
    if env.get("LD_LIBRARY_PATH"):
        ld.append(env["LD_LIBRARY_PATH"])
    env["LD_LIBRARY_PATH"] = ":".join(ld)
    env["FACADE_HOME"] = str(WORK)
    env["DISPLAY"] = DISPLAY
    env["DANDY_NO_BROWSER"] = "1"
    return env


def setup_sandbox() -> None:
    for d in (WORK, LOG):
        if d.exists():
            shutil.rmtree(d)
        d.mkdir(parents=True)
    apps = WORK / "apps/countdown"
    apps.mkdir(parents=True)
    for name in ("countdown.face", "countdown2.face"):
        shutil.copy2(ROOT / "apps/countdown" / name, apps / name)

    db = WORK / "faces.db"
    con = sqlite3.connect(str(db))
    con.execute(
        "CREATE TABLE faces (id TEXT PRIMARY KEY, path TEXT NOT NULL,"
        " name TEXT, capabilities_widget BLOB, capabilities_props BLOB,"
        " is_default INTEGER DEFAULT 0,"
        " created_at TEXT DEFAULT (datetime('now')))"
    )
    for fid, path, name, dflt in (
        ("veneer", str(VEN), "veneer", 1),
        ("flintlock", str(FLINT), "flintlock", 0),
        ("facade-ctl", str(CTL), "facade-ctl", 0),
    ):
        con.execute(
            "INSERT INTO faces (id, path, name, is_default) VALUES (?,?,?,?)",
            (fid, path, name, dflt),
        )
    con.commit()
    con.close()

    (WORK / "config").write_text(
        "[broker]\n"
        f"listen = unix://{WORK / 'bind.sock'}\n"
        f"face_listen = unix://{WORK / 'face.sock'}\n"
        f"db_path = {db}\n"
        f"blueprint_dir = {WORK / 'apps'}\n"
        "close_grace_ms = 1000\n"
        "prompt_grace_ms = 3000\n"
        "face_kill_ms = 1500\n"
        "[face]\n"
        "default = veneer\n"
        "[prefs]\n"
        "admin = switch-face\n"
    )


class Ctl:
    def __init__(self, env: dict, tag: str):
        self.err = open(LOG / f"ctl_{tag}.err", "wb")
        self.p = subprocess.Popen(
            [str(CTL), "--facaded-socket", f"unix://{WORK / 'face.sock'}"],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=self.err,
            env=env,
            text=True,
            bufsize=1,
        )
        self._banner(5.0)

    def cmd(self, obj: dict, timeout: float = 8.0) -> dict:
        self.p.stdin.write(json.dumps(obj) + "\n")
        self.p.stdin.flush()
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            r, _, _ = select.select(
                [self.p.stdout], [], [], max(0.01, deadline - time.monotonic())
            )
            if not r:
                break
            line = self.p.stdout.readline()
            if not line:
                break
            line = line.strip()
            if line.startswith("{"):
                return json.loads(line)
        return {"ok": False, "err": "timeout"}

    def _banner(self, timeout: float) -> dict:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            r, _, _ = select.select(
                [self.p.stdout], [], [], max(0.01, deadline - time.monotonic())
            )
            if not r:
                break
            line = self.p.stdout.readline()
            if line and line.strip().startswith("{"):
                return json.loads(line.strip())
        return {}

    def close(self) -> None:
        if self.p.poll() is None:
            try:
                self.p.stdin.write(json.dumps({"cmd": "quit"}) + "\n")
                self.p.stdin.flush()
                self.p.wait(timeout=2)
            except Exception:
                self.p.kill()
                self.p.wait(timeout=1)
        self.err.close()


def sessions(env: dict) -> dict:
    res = subprocess.run(
        [str(CTL), "--facaded-socket", f"unix://{WORK / 'face.sock'}", "sessions"],
        env=env,
        capture_output=True,
        text=True,
        timeout=8,
    )
    for line in res.stdout.splitlines():
        line = line.strip()
        if line.startswith("{"):
            return json.loads(line)
    return {"ok": False}


def wait_surfaces(env: dict, sid: int, n: int, timeout: float = 8.0):
    """Wait for n RUNNING non-DEAD surfaces (FACE_SESSIONS lists DEAD slots too)."""
    deadline = time.monotonic() + timeout
    last = None
    while time.monotonic() < deadline:
        rep = sessions(env)
        for s in rep.get("sessions", []):
            if s.get("id") == sid:
                last = s
                surfs = [
                    x
                    for x in s.get("surfaces", [])
                    if x.get("state") == "RUNNING" and x.get("active", True)
                ]
                if len(surfs) == n and all(x.get("state") == "RUNNING" for x in surfs):
                    return {**s, "surfaces": surfs}
        time.sleep(0.15)
    if last:
        live = [
            x
            for x in last.get("surfaces", [])
            if x.get("state") == "RUNNING" and x.get("active", True)
        ]
        return {**last, "surfaces": live, "_all": last.get("surfaces")}
    return last


def toggle(env: dict, sid: int, from_surf: int, tag: str) -> bool:
    """take → signal toggle → quit (releases seat). Returns True if signal sent."""
    ctl = Ctl(env, tag)
    try:
        r = ctl.cmd({"cmd": "take", "session": sid, "surface": from_surf})
        if not r.get("ok"):
            print(f"  take failed: {r}", flush=True)
            return False
        r = ctl.cmd({"cmd": "signal", "name": "toggle"})
        if not r.get("ok"):
            print(f"  signal failed: {r}", flush=True)
            return False
        # brief settle so quit doesn't race the reload too hard
        ctl.cmd({"cmd": "wait", "ms": 50})
        return True
    finally:
        ctl.close()


def main() -> int:
    for b in (FACADED, CTL, COUNTDOWN, VEN):
        if not b.is_file() or not os.access(b, os.X_OK):
            print(f"ERROR: missing {b}", file=sys.stderr)
            return 1

    setup_sandbox()
    env = build_env()
    print(f"=== toggle stress ({N_ROUNDS} rounds) workdir={WORK} DISPLAY={DISPLAY} ===", flush=True)

    facaded_out = open(LOG / "facaded.out", "wb")
    cd_out = open(LOG / "countdown.out", "wb")
    facaded = subprocess.Popen(
        [str(FACADED), "--config", str(WORK / "config")],
        stdin=subprocess.DEVNULL,
        stdout=facaded_out,
        stderr=subprocess.STDOUT,
        env=env,
    )
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        if (WORK / "bind.sock").exists() and (WORK / "face.sock").exists():
            break
        time.sleep(0.05)
    if not (WORK / "bind.sock").exists():
        print("ERROR: facaded sockets missing", file=sys.stderr)
        facaded.kill()
        return 1
    print(f"facaded pid={facaded.pid}", flush=True)

    cd = subprocess.Popen(
        [str(COUNTDOWN), "--facaded-socket", f"unix://{WORK / 'bind.sock'}"],
        stdin=subprocess.DEVNULL,
        stdout=cd_out,
        stderr=subprocess.STDOUT,
        env=env,
    )
    s = wait_surfaces(env, 1, 1, timeout=8)
    if not s or len(s.get("surfaces", [])) != 1:
        print(f"FAIL: initial 1w not up: {s}", flush=True)
        cd.kill()
        facaded.kill()
        return 1
    sid = int(s["id"])
    print(f"countdown session={sid} pid={cd.pid} surfaces={s['surfaces']}", flush=True)

    fails = 0
    for i in range(N_ROUNDS):
        # → 2w
        cur = wait_surfaces(env, sid, 1, timeout=5)
        if not cur or len(cur.get("surfaces", [])) != 1:
            print(f"ROUND {i}: pre-2w state bad: {cur}", flush=True)
            fails += 1
            break
        s1 = int(cur["surfaces"][0]["id"])
        if not toggle(env, sid, s1, f"r{i}_on"):
            fails += 1
            break
        s2 = wait_surfaces(env, sid, 2, timeout=8)
        if not s2 or len(s2.get("surfaces", [])) != 2:
            print(f"ROUND {i}: FAIL 1w→2w: {s2}", flush=True)
            fails += 1
            # try to continue to 2w→1w anyway if we have any surfaces
            if not s2 or not s2.get("surfaces"):
                break
        else:
            print(f"ROUND {i}: 1w→2w OK ids={[x['id'] for x in s2['surfaces']]}", flush=True)

        # → 1w (the buggy direction)
        s2b = wait_surfaces(env, sid, 2, timeout=3) or s2
        if not s2b or not s2b.get("surfaces"):
            print(f"ROUND {i}: no surfaces before 2w→1w", flush=True)
            fails += 1
            break
        # pick first surface for take
        s_from = int(s2b["surfaces"][0]["id"])
        if not toggle(env, sid, s_from, f"r{i}_off"):
            fails += 1
            break
        s1b = wait_surfaces(env, sid, 1, timeout=10)
        ok = (
            s1b is not None
            and len(s1b.get("surfaces", [])) == 1
            and s1b["surfaces"][0].get("state") == "RUNNING"
        )
        if not ok:
            print(f"ROUND {i}: FAIL 2w→1w: {s1b}", flush=True)
            fails += 1
            break
        print(
            f"ROUND {i}: 2w→1w OK id={s1b['surfaces'][0]['id']} "
            f"face={s1b['surfaces'][0].get('face')}",
            flush=True,
        )
        # app still alive?
        if cd.poll() is not None:
            print(f"ROUND {i}: countdown exited rc={cd.returncode}", flush=True)
            fails += 1
            break

    # dump logs on failure
    if fails:
        print("\n=== facaded.out (tail) ===", flush=True)
        out = (LOG / "facaded.out").read_bytes()[-8000:]
        sys.stdout.buffer.write(out)
        print("\n=== countdown.out (tail) ===", flush=True)
        out = (LOG / "countdown.out").read_bytes()[-4000:]
        sys.stdout.buffer.write(out)
        clog = WORK / "log" / "countdown.log"
        if clog.exists():
            print("\n=== countdown.log (tail) ===", flush=True)
            sys.stdout.buffer.write(clog.read_bytes()[-4000:])
        flog = WORK / "log" / "facaded.log"
        if flog.exists():
            print("\n=== facaded.log (tail) ===", flush=True)
            sys.stdout.buffer.write(flog.read_bytes()[-8000:])

    # teardown by PID
    for p in (cd, facaded):
        if p.poll() is None:
            p.terminate()
            try:
                p.wait(timeout=2)
            except subprocess.TimeoutExpired:
                p.kill()
    # kill leftover veneers for this sandbox only
    try:
        subprocess.run(
            ["pgrep", "-f", f"veneer.*{WORK}"],
            capture_output=True,
            text=True,
            timeout=3,
        )
        r = subprocess.run(
            ["pgrep", "-f", f"veneer.*{WORK}"],
            capture_output=True,
            text=True,
            timeout=3,
        )
        for pid in r.stdout.split():
            try:
                os.kill(int(pid), 15)
            except ProcessLookupError:
                pass
    except Exception:
        pass

    print(f"\n=== {'FAIL' if fails else 'PASS'} rounds={N_ROUNDS} fails={fails} ===", flush=True)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
