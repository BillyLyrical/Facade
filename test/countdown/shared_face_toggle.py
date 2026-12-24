#!/usr/bin/env python3
"""Shared-face toggle repro: anchor app keeps the veneer process alive
while countdown toggles 1w↔2w. Mirrors the tour (narrator + countdown
on one face). Crash evidence under _tmp/shared_face_toggle/.

Never pkill -f; kill only our children by PID.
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
WORK = ROOT / "_tmp" / "shared_face_toggle"
LOG = WORK / "log"

FACADED = ROOT / "facade/src/broker/facaded"
CTL = ROOT / "faces/facade-ctl/facade-ctl"
COUNTDOWN = ROOT / "apps/countdown/countdown"
# ASAN build if present, else release
VEN_ASAN = ROOT / "faces/veneer/veneer"
# Prefer the ASAN side-binary so a release tree still gets the sanitizer.
if (ROOT / "_tmp/veneer-asan").is_file():
    VEN_ASAN = ROOT / "_tmp/veneer-asan"
ANCHOR = ROOT / "apps/hello/hello"  # any long-lived app; prefer demonstrator face anchor
# Use countdown as anchor too? Better: a tiny second countdown session.
# Simplest anchor: second countdown process (never toggled) — same face type.

N_ROUNDS = int(os.environ.get("TOGGLE_ROUNDS", "3"))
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
    env["ASAN_OPTIONS"] = (
        "abort_on_error=1:detect_leaks=0:halt_on_error=1:"
        "print_stats=0:allocator_may_return_null=1"
    )
    env["DANDY_NO_BROWSER"] = "1"
    return env


def setup_sandbox() -> None:
    if WORK.exists():
        shutil.rmtree(WORK)
    LOG.mkdir(parents=True)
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
        ("veneer", str(VEN_ASAN), "veneer", 1),
        ("flintlock", str(ROOT / "faces/flintlock/flintlock"), "flintlock", 0),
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
        "admin = facade-ctl,switch-face,visage,demonstrator\n"
    )


class Ctl:
    def __init__(self, env: dict, tag: str):
        self.p = subprocess.Popen(
            [str(CTL), "--facaded-socket", f"unix://{WORK / 'face.sock'}"],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            env=env,
            text=True,
            bufsize=1,
        )
        self.tag = tag

    def cmd(self, obj: dict) -> dict:
        assert self.p.stdin and self.p.stdout
        self.p.stdin.write(json.dumps(obj) + "\n")
        self.p.stdin.flush()
        r, _, _ = select.select([self.p.stdout], [], [], 5)
        if not r:
            return {"ok": False, "error": "timeout"}
        line = self.p.stdout.readline()
        try:
            return json.loads(line)
        except Exception as e:
            return {"ok": False, "error": str(e), "raw": line}

    def close(self):
        try:
            self.cmd({"cmd": "quit"})
        except Exception:
            pass
        try:
            self.p.terminate()
        except Exception:
            pass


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
        ctl.cmd({"cmd": "wait", "ms": 50})
        return True
    finally:
        ctl.close()


def main() -> int:
    for b in (FACADED, CTL, COUNTDOWN, VEN_ASAN):
        if not b.is_file() or not os.access(b, os.X_OK):
            print(f"ERROR: missing {b}", file=sys.stderr)
            return 1

    setup_sandbox()
    env = build_env()
    print(f"=== shared-face toggle workdir={WORK} veneer={VEN_ASAN} ===", flush=True)

    facaded_out = open(LOG / "facaded.out", "wb")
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
        print("ERROR: sockets missing", file=sys.stderr)
        facaded.kill()
        return 1
    print(f"facaded pid={facaded.pid}", flush=True)

    # Anchor: keeps ref_count > 0 so face process is REUSED across toggles.
    anchor_out = open(LOG / "anchor.out", "wb")
    anchor = subprocess.Popen(
        [
            str(COUNTDOWN),
            "--facaded-socket",
            f"unix://{WORK / 'bind.sock'}",
            "--blueprint",
            str(WORK / "apps/countdown/countdown.face"),
        ],
        stdin=subprocess.DEVNULL,
        stdout=anchor_out,
        stderr=subprocess.STDOUT,
        env=env,
    )
    s = wait_surfaces(env, 1, 1, timeout=8)
    if not s or len(s.get("surfaces", [])) != 1:
        print(f"FAIL: anchor not up: {s}", flush=True)
        anchor.kill()
        facaded.kill()
        return 1
    anchor_sid = int(s["id"])
    print(f"anchor session={anchor_sid} pid={anchor.pid}", flush=True)

    # Toggle target: second countdown session on same face.
    cd_out = open(LOG / "countdown.out", "wb")
    cd = subprocess.Popen(
        [
            str(COUNTDOWN),
            "--facaded-socket",
            f"unix://{WORK / 'bind.sock'}",
            "--blueprint",
            str(WORK / "apps/countdown/countdown.face"),
        ],
        stdin=subprocess.DEVNULL,
        stdout=cd_out,
        stderr=subprocess.STDOUT,
        env=env,
    )
    # Wait for session 2
    target_sid = None
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        rep = sessions(env)
        for s in rep.get("sessions", []):
            if s.get("id") not in (None, anchor_sid) and s.get("surfaces"):
                target_sid = int(s["id"])
                break
        if target_sid:
            break
        time.sleep(0.1)
    if not target_sid:
        print("FAIL: target countdown session not found", flush=True)
        cd.kill()
        anchor.kill()
        facaded.kill()
        return 1
    print(f"target session={target_sid} pid={cd.pid}", flush=True)

    fails = 0
    for i in range(N_ROUNDS):
        cur = wait_surfaces(env, target_sid, 1, timeout=5)
        if not cur or len(cur.get("surfaces", [])) != 1:
            print(f"ROUND {i}: pre-2w bad: {cur}", flush=True)
            fails += 1
            break
        s1 = int(cur["surfaces"][0]["id"])
        if not toggle(env, target_sid, s1, f"r{i}_on"):
            fails += 1
            break
        s2 = wait_surfaces(env, target_sid, 2, timeout=8)
        if not s2 or len(s2.get("surfaces", [])) != 2:
            print(f"ROUND {i}: FAIL 1w→2w: {s2}", flush=True)
            fails += 1
            break
        print(f"ROUND {i}: 1w→2w OK ids={[x['id'] for x in s2['surfaces']]}", flush=True)

        s_from = int(s2["surfaces"][0]["id"])
        if not toggle(env, target_sid, s_from, f"r{i}_off"):
            fails += 1
            break
        s1b = wait_surfaces(env, target_sid, 1, timeout=10)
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

    # Did face process stay alive? (shared reuse)
    print("\n--- veneer ASAN / crash lines ---", flush=True)
    for p in (LOG / "facaded.out", LOG / "countdown.out", LOG / "anchor.out"):
        if p.exists():
            data = p.read_bytes()
            for key in (b"ERROR: AddressSanitizer", b"malloc_consolidate",
                        b"heap-buffer", b"use-after-free", b"SUMMARY:"):
                if key in data:
                    print(f"{p.name}: contains {key!r}", flush=True)
            # print tail
            print(f"--- {p.name} tail ---", flush=True)
            sys.stdout.buffer.write(data[-4000:])
            sys.stdout.buffer.write(b"\n")

    # Check if any veneer still running for this workdir
    r = subprocess.run(
        ["pgrep", "-af", f"veneer.*{WORK}"],
        capture_output=True,
        text=True,
    )
    print(f"veneer procs: {r.stdout.strip() or '(none)'}", flush=True)

    # cleanup our children only
    for p in (cd, anchor, facaded):
        try:
            p.terminate()
        except Exception:
            pass
    time.sleep(0.3)
    for p in (cd, anchor, facaded):
        try:
            if p.poll() is None:
                p.kill()
        except Exception:
            pass

    print(f"\n=== {'PASS' if fails == 0 else 'FAIL'} fails={fails} ===", flush=True)
    return 0 if fails == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
