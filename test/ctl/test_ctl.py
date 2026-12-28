#!/usr/bin/env python3
"""test_ctl.py — Automated facade-ctl attach suite + FACE_SWAP var replay.

Cases (facade/doc/facade_ctl.md & PLAN.md Phase 4):
  1. take -> set/signal -> release -> prev face, app never restarts (+ var replay)
  2. take -> app QUIT mid-replace (REPLACING state before FACE_READY)
  3. take -> ctl SIGKILL without release -> prev face restored, app survives
  4. release -> user X on restored face (three-body close + CLOSE_ACK)
  5. double TAKE -> busy (concurrent second ctl + same-process double take)
  6. TAKE pre-hello disconnect -> prev face restored (never spawn facade-ctl)
  7. OBSERVE CMD_CLOSE ignored (read-only seat guard)
  8. WHEEL take -> set reaches app (broker forwards FACE_VAR) -> busy -> release
  9. WHEEL holder disconnects without release -> wheel auto-returns to seat
 10. Multi-surface observe on one conn: release A leaves B attached (no clobber)
 11. Observer var fan-out: snapshot on observe + live VAR_SET (gated-mirror)
 12. A7 auth plug: FACE_AUTH consulted at observe + wheel (identity captured)
 13. Declared Window[title(...)] captured at REGISTER (per-surface, fan-out)
 14. Wait sink: until / silence / deadline / tail / seq watermark (acme + ctl)

Layout: test/ctl/tmp/ (isolated FACADE_HOME) and test/ctl/log/ (AGENTS.md).
"""

import json
import os
import select
import shutil
import signal
import sqlite3
import subprocess
import sys
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
TMP = HERE / "tmp"
LOG = HERE / "log"

FACADED = ROOT / "facade/src/broker/facaded"
CTL = ROOT / "faces/facade-ctl/facade-ctl"
ACME = ROOT / "apps/facade-acme/facade-acme"
MOCK_FACE = ROOT / "test/lifecycle/mock_face"
MID_TAKE = TMP / "mid_replace_take"
OBSERVE_CLOSE = TMP / "observe_close"
HELPERS = (MID_TAKE, OBSERVE_CLOSE)

BP = (
    'Window[\n'
    '  title("InitTitle")\n'
    '  width(320)\n'
    '  height(160)\n'
    '  Box[\n'
    '    Title[ text(Var[bind("title") default("InitTitle")]) ]\n'
    '    Label[ text(Var[bind("msg") default("InitMsg")]) ]\n'
    '    Button[ text("Go") onclick("go") ]\n'
    '    Button[ text("Quit") onclick("quit") ]\n'
    '  ]\n'
    ']\n'
)

g_pass = 0
g_fail = 0


def ok(msg: str) -> None:
    global g_pass
    g_pass += 1
    print(f"PASS: {msg}", flush=True)


def bad(msg: str) -> None:
    global g_fail
    g_fail += 1
    print(f"FAIL: {msg}", flush=True)


def check(cond: bool, msg: str) -> bool:
    if cond:
        ok(msg)
    else:
        bad(msg)
    return cond


def build_env() -> dict:
    env = os.environ.copy()
    nng_dir = env.get("NNG_DIR", str(ROOT.parent / "nng"))
    ld_parts = [
        str(ROOT / "facade/lib"),
        str(Path(nng_dir) / "build"),
    ]
    if env.get("LD_LIBRARY_PATH"):
        ld_parts.append(env["LD_LIBRARY_PATH"])
    env["LD_LIBRARY_PATH"] = ":".join(ld_parts)
    env["FACADE_HOME"] = str(TMP)
    env["MOCK_ENV"] = str(TMP / "mock.env")
    env["MOCK_LOG"] = str(LOG / "mock_face.log")
    return env


def write_mock_env(user_close_ms: int = 0, prompt: str = "ok") -> None:
    (TMP / "mock.env").write_text(
        f"MOCK_USER_CLOSE_MS={user_close_ms}\n"
        f"MOCK_PROMPT={prompt}\n"
        f"MOCK_PID={TMP / 'mock_face.pid'}\n"
        f"MOCK_LOG={LOG / 'mock_face.log'}\n"
    )


def read_mock_pid(timeout: float = 5.0) -> int:
    deadline = time.monotonic() + timeout
    pid_file = TMP / "mock_face.pid"
    while time.monotonic() < deadline:
        if pid_file.exists():
            txt = pid_file.read_text().strip()
            if txt.isdigit() and int(txt) > 0:
                return int(txt)
        time.sleep(0.05)
    return -1


def wait_for_file(path: Path, timeout: float = 5.0) -> bool:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if path.exists():
            return True
        time.sleep(0.05)
    return False


def wait_for_log(path: Path, needle: str, offset: int = 0, timeout: float = 5.0) -> bool:
    """Byte-offset search — `offset` is log_size() (st_size), so compare bytes.
    (Slicing a decoded str by byte offset silently skips lines when the log
    contains UTF-8, e.g. FACE_AUTH's '→'.)"""
    deadline = time.monotonic() + timeout
    needle_b = needle.encode()
    while time.monotonic() < deadline:
        if path.exists():
            data = path.read_bytes()
            if needle_b in data[offset:]:
                return True
        time.sleep(0.05)
    return False


def log_size(path: Path) -> int:
    return path.stat().st_size if path.exists() else 0


class JsonLineProc:
    """Interactive JSON-lines subprocess driver (facade-acme / facade-ctl)."""

    def __init__(self, argv: list, env: dict, stderr_path: Path):
        self.stderr_f = open(stderr_path, "wb")
        self.proc = subprocess.Popen(
            argv,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=self.stderr_f,
            env=env,
            text=True,
            bufsize=1,
        )
        self.banner = self.recv(timeout=5.0)

    def send(self, obj: dict) -> None:
        assert self.proc.stdin is not None
        self.proc.stdin.write(json.dumps(obj) + "\n")
        self.proc.stdin.flush()

    def recv(self, timeout: float = 8.0) -> dict:
        assert self.proc.stdout is not None
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            rem = max(0.01, deadline - time.monotonic())
            r, _, _ = select.select([self.proc.stdout], [], [], rem)
            if not r:
                break
            line = self.proc.stdout.readline()
            if not line:
                break
            line = line.strip()
            if not line:
                continue
            return json.loads(line)
        return {"ok": False, "err": "timeout_or_eof"}

    def cmd(self, obj: dict, timeout: float = 8.0) -> dict:
        self.send(obj)
        return self.recv(timeout=timeout)

    def close(self, quit_cmd: bool = True, timeout: float = 3.0) -> int:
        if self.proc.poll() is None:
            if quit_cmd:
                try:
                    self.send({"cmd": "quit"})
                    self.recv(timeout=1.5)
                except Exception:
                    pass
            else:
                try:
                    if self.proc.stdin:
                        self.proc.stdin.close()
                except Exception:
                    pass
            try:
                return self.proc.wait(timeout=timeout)
            except subprocess.TimeoutExpired:
                self.proc.kill()
                return self.proc.wait(timeout=2.0)
        return self.proc.wait()

    def __del__(self):
        try:
            if self.proc.poll() is None:
                self.proc.kill()
                self.proc.wait(timeout=1.0)
        except Exception:
            pass
        try:
            self.stderr_f.close()
        except Exception:
            pass


def ctl_sessions(env: dict) -> dict:
    res = subprocess.run(
        [str(CTL), "--facaded-socket", f"unix://{TMP / 'face.sock'}", "sessions"],
        env=env,
        capture_output=True,
        text=True,
        timeout=8.0,
    )
    for line in res.stdout.splitlines():
        line = line.strip()
        if line.startswith("{"):
            return json.loads(line)
    return {"ok": False, "err": f"no json (rc={res.returncode} out={res.stdout!r})"}


def wait_for_session(env: dict, pred, timeout: float = 8.0) -> dict:
    deadline = time.monotonic() + timeout
    last = {}
    while time.monotonic() < deadline:
        last = ctl_sessions(env)
        if last.get("ok") and pred(last):
            return last
        time.sleep(0.1)
    return last


def start_acme(env: dict, name: str, log_tag: str, bp: str = BP) -> JsonLineProc:
    acme = JsonLineProc(
        [str(ACME), "--facaded-socket", f"unix://{TMP / 'bind.sock'}", "--name", name],
        env,
        LOG / f"acme_{log_tag}.err",
    )
    check(acme.banner.get("ok") is True, f"acme[{name}] ready banner")
    r = acme.cmd({"cmd": "load", "bp": bp})
    check(r.get("ok") is True, f"acme[{name}] load blueprint")
    r = acme.cmd({"cmd": "wait", "ms": 8000, "until": "surface"}, timeout=10.0)
    check(r.get("ok") is True and r.get("surfaces", 0) >= 1
          and r.get("why") == "match",
          f"acme[{name}] surface ready (why={r.get('why')})")
    return acme


def setup_home() -> None:
    for d in (TMP, LOG):
        d.mkdir(parents=True, exist_ok=True)
        for child in d.iterdir():
            if child in HELPERS:
                continue
            if child.is_dir():
                shutil.rmtree(child)
            else:
                child.unlink()
    (TMP / "apps").mkdir(parents=True, exist_ok=True)

    # Seed SQLite faces table so facaded can resolve both mock_face and facade-ctl.
    db_path = TMP / "ctl.db"
    con = sqlite3.connect(str(db_path))
    con.execute(
        "CREATE TABLE faces ("
        "  id TEXT PRIMARY KEY,"
        "  path TEXT NOT NULL,"
        "  name TEXT,"
        "  capabilities_widget BLOB,"
        "  capabilities_props BLOB,"
        "  is_default INTEGER DEFAULT 0,"
        "  created_at TEXT DEFAULT (datetime('now'))"
        ")"
    )
    con.execute(
        "INSERT INTO faces (id, path, name, is_default) VALUES (?, ?, ?, ?)",
        ("mock_face", str(MOCK_FACE), "mock_face", 1),
    )
    con.execute(
        "INSERT INTO faces (id, path, name, is_default) VALUES (?, ?, ?, ?)",
        ("facade-ctl", str(CTL), "facade-ctl", 0),
    )
    # Seed global log policy at INFO(4) before facaded starts.
    # ensure_global() is INSERT OR IGNORE, so level 4 survives; production
    # default stays warn(2). This suite greps INFO lines (seat drop,
    # FACE_AUTH, VAR val=…, CLOSE_ACK) — without level 4 those waits
    # burn 5s each and fail. Isolated to test/ctl/tmp/ctl.db (wiped/run).
    con.execute(
        "CREATE TABLE IF NOT EXISTS log_policy ("
        "  target TEXT PRIMARY KEY,"
        "  level INTEGER NOT NULL DEFAULT 2,"
        "  rollover TEXT NOT NULL DEFAULT 'off',"
        "  retention INTEGER NOT NULL DEFAULT 0,"
        "  created_at TEXT DEFAULT (datetime('now'))"
        ")"
    )
    con.execute(
        "INSERT OR REPLACE INTO log_policy (target, level) VALUES ('global', 4)"
    )
    con.commit()
    con.close()

    cfg = (
        "[broker]\n"
        f"listen = unix://{TMP / 'bind.sock'}\n"
        f"face_listen = unix://{TMP / 'face.sock'}\n"
        f"db_path = {db_path}\n"
        f"blueprint_dir = {TMP / 'apps'}\n"
        "close_grace_ms = 1000\n"
        "prompt_grace_ms = 3000\n"
        "face_kill_ms = 1500\n"
        "[face]\n"
        "default = mock_face\n"
    )
    (TMP / "config").write_text(cfg)
    write_mock_env(user_close_ms=0)


def case1_take_drive_release_and_var_replay(env: dict) -> None:
    print("--- Case 1: take -> set/signal -> release -> prev face + var replay ---", flush=True)
    write_mock_env(user_close_ms=0)
    mock_log = LOG / "mock_face.log"
    mock_off = log_size(mock_log)

    acme = start_acme(env, "ctlcase1", "case1")
    try:
        acme_pid = acme.proc.pid
        sinfo = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING"
            and d["sessions"][0]["surfaces"][0]["face"] == "mock_face",
        )
        if not check(sinfo.get("count") == 1, "case1: session RUNNING on mock_face"):
            return
        sid = sinfo["sessions"][0]["id"]
        mock_pid_1 = read_mock_pid()

        # Push bound vars before TAKE so we can verify replay across FACE_SWAP.
        check(acme.cmd({"cmd": "set", "var": "title", "value": "before-take"}).get("ok") is True,
              "case1: acme set title=before-take")
        check(acme.cmd({"cmd": "set", "var": "msg", "value": "hello-var"}).get("ok") is True,
              "case1: acme set msg=hello-var")
        check(wait_for_log(mock_log, "val='before-take'", offset=mock_off),
              "case1: initial mock_face received title=before-take")
        check(wait_for_log(mock_log, "val='hello-var'", offset=mock_off),
              "case1: initial mock_face received msg=hello-var")

        ctl = JsonLineProc([str(CTL), "--facaded-socket", f"unix://{TMP / 'face.sock'}"], env, LOG / "ctl_case1.err")
        try:
            r = ctl.cmd({"cmd": "take", "session": sid})
            check(r.get("ok") is True and r.get("nodes", 0) > 0,
                  f"case1: ctl take ok (nodes={r.get('nodes')})")

            r = ctl.cmd({"cmd": "tree"})
            widgets = r.get("widgets", [])
            has_win = any(w.get("widget") == "Window" for w in widgets)
            has_bind = any(w.get("bind") == "title" for w in widgets)
            check(r.get("ok") is True and has_win and has_bind,
                  "case1: ctl tree has Window + bound title")

            # FACE_SWAP var replay (take direction): bind replayed cached vars to ctl.
            r = ctl.cmd({"cmd": "vars"})
            vmap = r.get("vars", {})
            check(vmap.get("title") == "before-take" and vmap.get("msg") == "hello-var",
                  f"case1: FACE_SWAP var replay on take (vars={vmap})")

            r = ctl.cmd({"cmd": "set", "var": "title", "value": "from-ctl"})
            check(r.get("ok") is True, "case1: ctl set title=from-ctl")

            r = ctl.cmd({"cmd": "signal", "name": "go"})
            check(r.get("ok") is True, "case1: ctl signal go")

            ctl.cmd({"cmd": "wait", "ms": 300})

            mock_off2 = log_size(mock_log)
            (TMP / "mock_face.pid").unlink(missing_ok=True)
            r = ctl.cmd({"cmd": "release"})
            check(r.get("ok") is True, "case1: ctl release ok")
        finally:
            ctl.close(quit_cmd=True)

        # App never restarted and received the signal.
        check(acme.proc.poll() is None and acme.proc.pid == acme_pid,
              "case1: app never restarted (same pid)")
        sigs = acme.cmd({"cmd": "signals", "clear": True}).get("events", [])
        check(any(e.get("name") == "go" for e in sigs),
              f"case1: acme received signal 'go' (events={sigs})")

        # Previous face restored and RUNNING.
        sinfo2 = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING"
            and d["sessions"][0]["surfaces"][0]["face"] == "mock_face",
        )
        check(sinfo2.get("count") == 1
              and sinfo2["sessions"][0]["surfaces"][0]["face"] == "mock_face",
              "case1: prev face (mock_face) restored and RUNNING")

        mock_pid_2 = read_mock_pid()
        check(mock_pid_2 > 0 and mock_pid_2 != mock_pid_1,
              f"case1: restored mock_face respawned (pid {mock_pid_1} -> {mock_pid_2})")

        # FACE_SWAP var replay (release direction): restored mock_face got updated vars.
        check(wait_for_log(mock_log, "val='from-ctl'", offset=mock_off2),
              "case1: FACE_SWAP var replay on release (title=from-ctl)")
        check(wait_for_log(mock_log, "val='hello-var'", offset=mock_off2),
              "case1: FACE_SWAP var replay on release (msg=hello-var)")
    finally:
        acme.close(quit_cmd=True)
        wait_for_session(env, lambda d: d.get("count") == 0, timeout=5.0)


def case2_app_quit_mid_replace(env: dict, facaded_proc: subprocess.Popen) -> None:
    print("--- Case 2: take -> app QUIT mid-replace ---", flush=True)
    write_mock_env(user_close_ms=0)
    acme = start_acme(env, "ctlcase2", "case2")
    mid = None
    try:
        sinfo = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING",
        )
        if not check(sinfo.get("count") == 1, "case2: session RUNNING"):
            return
        sid = sinfo["sessions"][0]["id"]

        mid = subprocess.Popen(
            [str(MID_TAKE), "--facaded-socket", f"unix://{TMP / 'face.sock'}",
             "--session-id", str(sid)],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            env=env,
            text=True,
            bufsize=1,
        )
        armed_line = mid.stdout.readline().strip() if mid.stdout else ""
        check("ARMED status=0" in armed_line, f"case2: TAKE armed ({armed_line})")

        # Confirm surface is genuinely mid-replace (REPLACING) before app quits.
        srep = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "REPLACING",
        )
        check(srep.get("count") == 1
              and srep["sessions"][0]["surfaces"][0]["state"] == "REPLACING",
              "case2: surface in REPLACING state")

        # App sends QUIT mid-replace.
        acme_rc = acme.close(quit_cmd=True)
        check(acme_rc == 0, f"case2: app quit cleanly mid-replace (rc={acme_rc})")

        # Now let the pending external seat send late FACE_HELLO / FACE_RELEASE.
        assert mid.stdin is not None and mid.stdout is not None
        mid.stdin.write("go\n")
        mid.stdin.flush()
        after_line = mid.stdout.readline().strip()
        mid.wait(timeout=5.0)
        check(mid.returncode == 0, f"case2: late hello/release handled cleanly ({after_line})")

        # Session must be gone and facaded still healthy.
        s0 = wait_for_session(env, lambda d: d.get("count") == 0, timeout=5.0)
        check(s0.get("ok") is True and s0.get("count") == 0,
              "case2: session torn down after mid-replace QUIT")
        check(facaded_proc.poll() is None, "case2: facaded survived mid-replace QUIT")

        # Sanity: a fresh app can still register cleanly afterwards.
        acme2 = start_acme(env, "ctlcase2b", "case2b")
        try:
            s2 = wait_for_session(
                env,
                lambda d: d.get("count") == 1
                and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING",
            )
            check(s2.get("count") == 1, "case2: fresh session works after mid-replace QUIT")
        finally:
            acme2.close(quit_cmd=True)
            wait_for_session(env, lambda d: d.get("count") == 0, timeout=5.0)
    finally:
        if mid and mid.poll() is None:
            mid.kill()
            mid.wait(timeout=2.0)
        acme.close(quit_cmd=True)


def case3_ctl_sigkill_respawns_current_face(env: dict) -> None:
    print("--- Case 3: take -> ctl SIGKILL without release -> prev face restored ---", flush=True)
    write_mock_env(user_close_ms=0)
    facaded_log = TMP / "log/facaded.log"
    log_off = log_size(facaded_log)

    acme = start_acme(env, "ctlcase3", "case3")
    try:
        acme_pid = acme.proc.pid
        sinfo = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING",
        )
        if not check(sinfo.get("count") == 1, "case3: session RUNNING"):
            return
        sid = sinfo["sessions"][0]["id"]

        ctl = JsonLineProc([str(CTL), "--facaded-socket", f"unix://{TMP / 'face.sock'}"], env, LOG / "ctl_case3.err")
        r = ctl.cmd({"cmd": "take", "session": sid})
        check(r.get("ok") is True, "case3: ctl take ok")

        # SIGKILL facade-ctl without release.
        os.kill(ctl.proc.pid, signal.SIGKILL)
        ctl.proc.wait(timeout=3.0)
        ctl.close(quit_cmd=False)

        # A dead taker has no session to resume: restore prev_face_type
        # (mock_face) and spawn THAT, not facade-ctl. A new agent re-TAKEs.
        got_drop = wait_for_log(facaded_log, "seat drop", offset=log_off, timeout=5.0)
        got_spawn = wait_for_log(facaded_log, f"launching FACE '{MOCK_FACE}'",
                                 offset=log_off, timeout=5.0)
        check(got_drop, "case3: broker logged seat-drop restore")
        check(got_spawn, "case3: broker respawned prev face (mock_face)")

        # App must survive; surface must be RUNNING again on mock_face.
        check(acme.proc.poll() is None and acme.proc.pid == acme_pid,
              "case3: app survived ctl SIGKILL")
        sinfo2 = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING"
            and d["sessions"][0]["surfaces"][0]["face"] == "mock_face",
            timeout=5.0,
        )
        check(sinfo2.get("count") == 1
              and sinfo2["sessions"][0]["surfaces"][0]["state"] == "RUNNING"
              and sinfo2["sessions"][0]["surfaces"][0]["face"] == "mock_face",
              f"case3: surface RUNNING on restored mock_face ({sinfo2.get('sessions')})")
    finally:
        acme.close(quit_cmd=True)
        wait_for_session(env, lambda d: d.get("count") == 0, timeout=5.0)


def case4_release_then_user_x(env: dict) -> None:
    print("--- Case 4: release -> user X on restored face ---", flush=True)
    write_mock_env(user_close_ms=0)
    mock_log = LOG / "mock_face.log"

    acme = start_acme(env, "ctlcase4", "case4")
    try:
        sinfo = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING",
        )
        if not check(sinfo.get("count") == 1, "case4: session RUNNING"):
            return
        sid = sinfo["sessions"][0]["id"]

        ctl = JsonLineProc([str(CTL), "--facaded-socket", f"unix://{TMP / 'face.sock'}"], env, LOG / "ctl_case4.err")
        try:
            check(ctl.cmd({"cmd": "take", "session": sid}).get("ok") is True,
                  "case4: ctl take ok")
            # Arm restored mock_face to simulate user clicking X 300ms after FACE_READY.
            write_mock_env(user_close_ms=300)
            mock_off = log_size(mock_log)
            check(ctl.cmd({"cmd": "release"}).get("ok") is True,
                  "case4: ctl release ok")
        finally:
            ctl.close(quit_cmd=True)

        # App must receive _surface_closed (reason=1 USER_CLOSED, remaining=0).
        deadline = time.monotonic() + 6.0
        closed_ev = None
        while time.monotonic() < deadline:
            evs = acme.cmd({"cmd": "signals", "clear": True}).get("events", [])
            for e in evs:
                if e.get("name") == "_surface_closed":
                    closed_ev = e
                    break
            if closed_ev:
                break
            time.sleep(0.1)
        check(closed_ev is not None and "reason=1" in closed_ev.get("payload", "")
              and "remaining=0" in closed_ev.get("payload", ""),
              f"case4: app received _surface_closed USER_CLOSED ({closed_ev})")

        # Broker close_grace_ms=1000 expires -> DEAD -> CMD_CLOSE_ACK -> mock_face exits.
        check(wait_for_log(mock_log, "CLOSE_ACK", offset=mock_off, timeout=5.0),
              "case4: restored mock_face received CLOSE_ACK")
        check(wait_for_log(mock_log, "mock_face: exit", offset=mock_off, timeout=5.0),
              "case4: restored mock_face exited cleanly")
    finally:
        write_mock_env(user_close_ms=0)
        acme.close(quit_cmd=True)
        # Session can only fully tear down after the app disconnects.
        s0 = wait_for_session(env, lambda d: d.get("count") == 0, timeout=5.0)
        check(s0.get("ok") is True and s0.get("count") == 0,
              "case4: session cleanly torn down after user X on restored face")


def case5_double_take_busy(env: dict) -> None:
    print("--- Case 5: double TAKE -> busy ---", flush=True)
    write_mock_env(user_close_ms=0)
    acme = start_acme(env, "ctlcase5", "case5")
    ctl1 = None
    ctl2 = None
    try:
        sinfo = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING",
        )
        if not check(sinfo.get("count") == 1, "case5: session RUNNING"):
            return
        sid = sinfo["sessions"][0]["id"]

        ctl1 = JsonLineProc([str(CTL), "--facaded-socket", f"unix://{TMP / 'face.sock'}"], env, LOG / "ctl_case5_1.err")
        r1 = ctl1.cmd({"cmd": "take", "session": sid})
        check(r1.get("ok") is True, "case5: first ctl take ok")

        # Same-process double take -> already seated.
        r1_dup = ctl1.cmd({"cmd": "take", "session": sid})
        check(r1_dup.get("ok") is False and "already seated" in r1_dup.get("err", ""),
              f"case5: same-process double take refused ({r1_dup})")

        # Concurrent second ctl -> busy.
        ctl2 = JsonLineProc([str(CTL), "--facaded-socket", f"unix://{TMP / 'face.sock'}"], env, LOG / "ctl_case5_2.err")
        r2 = ctl2.cmd({"cmd": "take", "session": sid})
        check(r2.get("ok") is False and r2.get("err") == "busy",
              f"case5: concurrent second ctl take -> busy ({r2})")

        # First ctl still owns the seat and can release cleanly.
        st1 = ctl1.cmd({"cmd": "state"})
        check(st1.get("ok") is True and st1.get("seated") is True,
              "case5: first ctl still seated after busy rejection")
        check(ctl1.cmd({"cmd": "release"}).get("ok") is True,
              "case5: first ctl release ok")

        sinfo2 = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING"
            and d["sessions"][0]["surfaces"][0]["face"] == "mock_face",
        )
        check(sinfo2.get("count") == 1
              and sinfo2["sessions"][0]["surfaces"][0]["face"] == "mock_face",
              "case5: session restored to mock_face after release")
    finally:
        if ctl2:
            ctl2.close(quit_cmd=True)
        if ctl1:
            ctl1.close(quit_cmd=True)
        acme.close(quit_cmd=True)
        wait_for_session(env, lambda d: d.get("count") == 0, timeout=5.0)


def case6_take_prehello_disconnect_restores_prev_face(env: dict) -> None:
    print("--- Case 6: TAKE pre-hello disconnect restores prev face ---", flush=True)
    write_mock_env(user_close_ms=0)
    facaded_log = TMP / "log/facaded.log"
    log_off = log_size(facaded_log)

    acme = start_acme(env, "ctlcase6", "case6")
    try:
        sinfo = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING"
            and d["sessions"][0]["surfaces"][0]["face"] == "mock_face",
        )
        if not check(sinfo.get("count") == 1, "case6: session RUNNING on mock_face"):
            return
        sid = sinfo["sessions"][0]["id"]

        # Arm TAKE then drop the socket without FACE_HELLO.
        mid = subprocess.run(
            [str(MID_TAKE), "--facaded-socket", f"unix://{TMP / 'face.sock'}",
             "--session-id", str(sid), "--mode", "arm-disconnect"],
            capture_output=True, text=True, timeout=8.0, env=env,
        )
        check(mid.returncode == 0 and "ARMED status=0" in mid.stdout,
              f"case6: TAKE armed then disconnected ({mid.stdout.strip()})")

        # Broker must restore the pre-TAKE face and keep it the seat.
        sinfo2 = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING",
            timeout=6.0,
        )
        face2 = (sinfo2["sessions"][0]["surfaces"][0]["face"]
                 if sinfo2.get("count") == 1 else "?")
        check(face2 == "mock_face",
              f"case6: prev face (mock_face) restored after pre-hello cancel (face={face2})")

        # facade-ctl must never have been launched as the respawn target.
        data = facaded_log.read_bytes() if facaded_log.exists() else b""
        check(f"launching FACE '{CTL}'".encode() not in data[log_off:],
              "case6: facade-ctl not spawned after pre-hello cancel")
        check(acme.proc.poll() is None, "case6: app survived pre-hello cancel")
    finally:
        acme.close(quit_cmd=True)
        wait_for_session(env, lambda d: d.get("count") == 0, timeout=5.0)


def case7_observe_close_ignored(env: dict) -> None:
    print("--- Case 7: OBSERVE CMD_CLOSE ignored (read-only seat guard) ---", flush=True)
    write_mock_env(user_close_ms=0)
    mock_log = LOG / "mock_face.log"
    mock_off = log_size(mock_log)

    acme = start_acme(env, "ctlcase7", "case7")
    try:
        sinfo = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING"
            and d["sessions"][0]["surfaces"][0]["face"] == "mock_face",
        )
        if not check(sinfo.get("count") == 1, "case7: session RUNNING on mock_face"):
            return
        sid = sinfo["sessions"][0]["id"]

        # Observer attaches read-only and tries to close the window.
        probe = subprocess.run(
            [str(OBSERVE_CLOSE), "--facaded-socket", f"unix://{TMP / 'face.sock'}",
             "--session-id", str(sid)],
            capture_output=True, text=True, timeout=8.0, env=env,
        )
        check(probe.returncode == 0 and "OBSERVED status=0" in probe.stdout
              and "CLOSE_SENT" in probe.stdout,
              f"case7: observer sent CMD_CLOSE ({probe.stdout.strip()})")

        # Seat untouched: still RUNNING, still mock_face, no close cascade.
        sinfo2 = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING",
            timeout=3.0,
        )
        check(sinfo2.get("count") == 1
              and sinfo2["sessions"][0]["surfaces"][0]["face"] == "mock_face",
              "case7: seat survived observer CMD_CLOSE")
        check(not wait_for_log(mock_log, "CLOSE_ACK", offset=mock_off, timeout=1.0),
              "case7: mock_face did not get CLOSE_ACK from observer close")
        check(acme.proc.poll() is None, "case7: app still running after observer close")
    finally:
        acme.close(quit_cmd=True)
        wait_for_session(env, lambda d: d.get("count") == 0, timeout=5.0)


def case8_wheel_delegate_forward_and_exclusivity(env: dict) -> None:
    print("--- Case 8: WHEEL take -> set reaches app -> busy -> release ---", flush=True)
    write_mock_env(user_close_ms=0)
    mock_log = LOG / "mock_face.log"
    mock_off = log_size(mock_log)
    acme = start_acme(env, "ctlcase8", "case8")
    ctl1 = None
    ctl2 = None
    try:
        sinfo = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING"
            and d["sessions"][0]["surfaces"][0]["face"] == "mock_face",
        )
        if not check(sinfo.get("count") == 1, "case8: session RUNNING on mock_face"):
            return
        sid = sinfo["sessions"][0]["id"]

        # Wheel without observe is denied (blind writer).
        ctl1 = JsonLineProc([str(CTL), "--facaded-socket", f"unix://{TMP / 'face.sock'}"], env, LOG / "ctl_case8_1.err")
        r_blind = ctl1.cmd({"cmd": "wheel"})
        check(r_blind.get("ok") is False
              and ("observe first" in r_blind.get("err", "")
                   or "not connected" in r_blind.get("err", "")),
              f"case8: wheel without observe refused ({r_blind})")

        # Compose: observe (tree) + wheel (write).
        check(ctl1.cmd({"cmd": "observe", "session": sid}).get("ok") is True,
              "case8: ctl observe ok")
        check(ctl1.cmd({"cmd": "wheel"}).get("ok") is True,
              "case8: ctl wheel take ok")

        # The holder's set goes FACE_VAR -> facaded -> bind socket -> app.
        # Poll: forwarding is async across facaded's and acme's poll loops.
        check(ctl1.cmd({"cmd": "set", "var": "title", "value": "agent-wrote"}).get("ok") is True,
              "case8: wheel holder set ok")
        got = False
        for _ in range(40):
            ev = acme.cmd({"cmd": "signals", "clear": True})
            if any(e.get("type") == "var" and e.get("name") == "title"
                   and e.get("payload") == "agent-wrote"
                   for e in ev.get("events", [])):
                got = True
                break
            time.sleep(0.05)
        check(got, "case8: app received wheel holder's FACE_VAR (broker forwarded)")

        # Seat untouched: still mock_face RUNNING, no REPLACE / no hide.
        sinfo2 = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING",
            timeout=3.0,
        )
        check(sinfo2.get("count") == 1
              and sinfo2["sessions"][0]["surfaces"][0]["face"] == "mock_face",
              "case8: seat stayed mock_face (wheel never touches seat)")

        # Second wheel while held -> busy.
        ctl2 = JsonLineProc([str(CTL), "--facaded-socket", f"unix://{TMP / 'face.sock'}"], env, LOG / "ctl_case8_2.err")
        check(ctl2.cmd({"cmd": "observe", "session": sid}).get("ok") is True,
              "case8: second ctl observe ok")
        r_busy = ctl2.cmd({"cmd": "wheel"})
        check(r_busy.get("ok") is False and r_busy.get("err") == "busy",
              f"case8: second wheel -> busy ({r_busy})")

        # Release: seat resumes; set now refused (no seat, no wheel).
        check(ctl1.cmd({"cmd": "wheel-release"}).get("ok") is True,
              "case8: ctl wheel-release ok")
        r_denied = ctl1.cmd({"cmd": "set", "var": "title", "value": "after-release"})
        check(r_denied.get("ok") is False and "not seated" in r_denied.get("err", ""),
              f"case8: set after wheel-release refused ({r_denied})")

        # Wheel is free again after release.
        check(ctl2.cmd({"cmd": "wheel"}).get("ok") is True,
              "case8: second ctl wheel ok after release")
    finally:
        if ctl2:
            ctl2.close(quit_cmd=True)
        if ctl1:
            ctl1.close(quit_cmd=True)
        acme.close(quit_cmd=True)
        wait_for_session(env, lambda d: d.get("count") == 0, timeout=5.0)


def case9_wheel_auto_return_on_disconnect(env: dict) -> None:
    print("--- Case 9: wheel holder disconnects -> wheel auto-returns ---", flush=True)
    write_mock_env(user_close_ms=0)
    acme = start_acme(env, "ctlcase9", "case9")
    ctl1 = None
    ctl2 = None
    try:
        sinfo = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING",
        )
        if not check(sinfo.get("count") == 1, "case9: session RUNNING"):
            return
        sid = sinfo["sessions"][0]["id"]

        ctl1 = JsonLineProc([str(CTL), "--facaded-socket", f"unix://{TMP / 'face.sock'}"], env, LOG / "ctl_case9_1.err")
        check(ctl1.cmd({"cmd": "observe", "session": sid}).get("ok") is True,
              "case9: ctl1 observe ok")
        check(ctl1.cmd({"cmd": "wheel"}).get("ok") is True,
              "case9: ctl1 wheel ok")

        # Kill the holder without wheel-release — like a crashed agent.
        ctl1.proc.kill()
        ctl1.proc.wait(timeout=3.0)
        ctl1 = None

        # Broker must have cleared the wheel: a fresh ctl can take it.
        ctl2 = JsonLineProc([str(CTL), "--facaded-socket", f"unix://{TMP / 'face.sock'}"], env, LOG / "ctl_case9_2.err")
        check(ctl2.cmd({"cmd": "observe", "session": sid}).get("ok") is True,
              "case9: ctl2 observe ok")
        check(ctl2.cmd({"cmd": "wheel"}).get("ok") is True,
              "case9: ctl2 wheel ok after holder disconnect (auto-return)")

        # Seat survived the holder's drop (no crash respawn needed).
        sinfo2 = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING"
            and d["sessions"][0]["surfaces"][0]["face"] == "mock_face",
            timeout=3.0,
        )
        check(sinfo2.get("count") == 1
              and sinfo2["sessions"][0]["surfaces"][0]["face"] == "mock_face",
              "case9: seat and app survived holder disconnect")
    finally:
        if ctl2:
            ctl2.close(quit_cmd=True)
        if ctl1:
            ctl1.close(quit_cmd=True)
        acme.close(quit_cmd=True)
        wait_for_session(env, lambda d: d.get("count") == 0, timeout=5.0)


def case10_multi_surface_attach_state(env: dict) -> None:
    print("--- Case 10: multi-surface observe on one conn (no clobber) ---", flush=True)
    write_mock_env(user_close_ms=0)
    acme1 = start_acme(env, "ctlcase10a", "case10a")
    acme2 = start_acme(env, "ctlcase10b", "case10b")
    ctl = None
    try:
        sinfo = wait_for_session(
            env,
            lambda d: d.get("count") == 2
            and all(x["surfaces"][0]["state"] == "RUNNING" for x in d["sessions"]),
        )
        if not check(sinfo.get("count") == 2, "case10: two sessions RUNNING"):
            return
        sids = sorted(x["id"] for x in sinfo["sessions"])
        sid_a, sid_b = sids[0], sids[1]

        # One conn, two observes — the second must NOT tear down the first.
        ctl = JsonLineProc([str(CTL), "--facaded-socket", f"unix://{TMP / 'face.sock'}"], env, LOG / "ctl_case10.err")
        check(ctl.cmd({"cmd": "observe", "session": sid_a}).get("ok") is True,
              "case10: observe session A ok")
        check(ctl.cmd({"cmd": "observe", "session": sid_b}).get("ok") is True,
              "case10: observe session B ok (one conn, no reconnect)")

        st = ctl.cmd({"cmd": "state"})
        tgts = st.get("targets", [])
        check(len(tgts) == 2, f"case10: state shows 2 targets ({tgts})")

        # Release A by explicit id — B's attach must survive (the clobber bug).
        r = ctl.cmd({"cmd": "release", "session": sid_a, "surface": 1})
        check(r.get("ok") is True, f"case10: release A ok ({r})")
        st2 = ctl.cmd({"cmd": "state"})
        tgts2 = st2.get("targets", [])
        check(len(tgts2) == 1 and tgts2[0]["session"] == sid_b,
              f"case10: B survived release of A ({tgts2})")

        # B is still attached: wheel + set reach acme2 via the broker.
        check(ctl.cmd({"cmd": "wheel", "session": sid_b, "surface": 1}).get("ok") is True,
              "case10: wheel on B ok after A released")
        check(ctl.cmd({"cmd": "set", "session": sid_b, "surface": 1,
                      "var": "title", "value": "b-driven"}).get("ok") is True,
              "case10: set on B ok")
        got = False
        for _ in range(40):
            ev = acme2.cmd({"cmd": "signals", "clear": True})
            if any(e.get("type") == "var" and e.get("name") == "title"
                   and e.get("payload") == "b-driven"
                   for e in ev.get("events", [])):
                got = True
                break
            time.sleep(0.05)
        check(got, "case10: acme B received set on B (per-surface wheel targeting)")

        # A is gone — set on A must refuse, not silently hit B.
        r_a = ctl.cmd({"cmd": "set", "session": sid_a, "surface": 1,
                       "var": "title", "value": "a-ghost"})
        check(r_a.get("ok") is False and "not attached" in r_a.get("err", ""),
              f"case10: set on released A refused ({r_a})")
    finally:
        if ctl:
            ctl.close(quit_cmd=True)
        acme2.close(quit_cmd=True)
        acme1.close(quit_cmd=True)
        wait_for_session(env, lambda d: d.get("count") == 0, timeout=5.0)


def ctl_wait_var(ctl: "JsonLineProc", name: str, value: str, timeout: float = 3.0) -> bool:
    """Block on the ctl wait sink until name==value (no poll loop)."""
    r = ctl.cmd({
        "cmd": "wait",
        "until": {"var": name, "eq": value},
        "timeout_ms": int(timeout * 1000),
    }, timeout=timeout + 2.0)
    return r.get("ok") is True and r.get("why") == "match"


def case11_observer_var_fanout(env: dict) -> None:
    print("--- Case 11: observer var snapshot + live fan-out (gated-mirror) ---", flush=True)
    write_mock_env(user_close_ms=0)
    acme = start_acme(env, "ctlcase11", "case11")
    ctl1 = None
    ctl2 = None
    try:
        sinfo = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING",
        )
        if not check(sinfo.get("count") == 1, "case11: session RUNNING"):
            return
        sid = sinfo["sessions"][0]["id"]

        # Seed bind's var_cache before anyone observes.
        check(acme.cmd({"cmd": "set", "var": "title", "value": "snap-before"}).get("ok") is True,
              "case11: acme seeded title=snap-before")

        ctl1 = JsonLineProc([str(CTL), "--facaded-socket", f"unix://{TMP / 'face.sock'}"], env, LOG / "ctl_case11_1.err")
        check(ctl1.cmd({"cmd": "observe", "session": sid}).get("ok") is True,
              "case11: ctl1 observe ok")
        check(ctl_wait_var(ctl1, "title", "snap-before"),
              "case11: ctl1 got late-join snapshot (title=snap-before)")

        # Live: App → bind mirror → broker fan-out → observer (no wheel).
        check(acme.cmd({"cmd": "set", "var": "title", "value": "live-after"}).get("ok") is True,
              "case11: acme set title=live-after")
        check(ctl_wait_var(ctl1, "title", "live-after"),
              "case11: ctl1 got live VAR_SET (title=live-after)")

        # Second observer late-joins and must see current state.
        ctl2 = JsonLineProc([str(CTL), "--facaded-socket", f"unix://{TMP / 'face.sock'}"], env, LOG / "ctl_case11_2.err")
        check(ctl2.cmd({"cmd": "observe", "session": sid}).get("ok") is True,
              "case11: ctl2 observe ok")
        check(ctl_wait_var(ctl2, "title", "live-after"),
              "case11: ctl2 snapshot has current state (title=live-after)")

        check(acme.cmd({"cmd": "set", "var": "title", "value": "after-two"}).get("ok") is True,
              "case11: acme set title=after-two")
        check(ctl_wait_var(ctl1, "title", "after-two") and ctl_wait_var(ctl2, "title", "after-two"),
              "case11: both observers got live update")

        # Release ctl1: its only target → conn tears down (stops receiving).
        # Gate stays open for ctl2 because an observer remains.
        check(ctl1.cmd({"cmd": "release"}).get("ok") is True,
              "case11: ctl1 release ok")
        st1 = ctl1.cmd({"cmd": "state"})
        check(st1.get("connected") in (False, 0, None)
              and not st1.get("targets"),
              f"case11: ctl1 torn down after last release ({st1})")
        check(acme.cmd({"cmd": "set", "var": "title", "value": "only-b"}).get("ok") is True,
              "case11: acme set title=only-b after ctl1 left")
        check(ctl_wait_var(ctl2, "title", "only-b"),
              "case11: ctl2 still receives after ctl1 released")
    finally:
        if ctl2:
            ctl2.close(quit_cmd=True)
        if ctl1:
            ctl1.close(quit_cmd=True)
        acme.close(quit_cmd=True)
        wait_for_session(env, lambda d: d.get("count") == 0, timeout=5.0)


def case12_auth_plug_consulted(env: dict) -> None:
    print("--- Case 12: A7 FACE_AUTH plug at observe + wheel ---", flush=True)
    write_mock_env(user_close_ms=0)
    acme = start_acme(env, "ctlcase12", "case12")
    ctl = None
    try:
        sinfo = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING",
        )
        if not check(sinfo.get("count") == 1, "case12: session RUNNING"):
            return
        sid = sinfo["sessions"][0]["id"]

        facaded_log = TMP / "log/facaded.log"
        log_off = log_size(facaded_log)

        ctl = JsonLineProc([str(CTL), "--facaded-socket", f"unix://{TMP / 'face.sock'}"], env, LOG / "ctl_case12.err")
        check(ctl.cmd({"cmd": "observe", "session": sid}).get("ok") is True,
              "case12: observe ok (local trust)")
        check(ctl.cmd({"cmd": "wheel"}).get("ok") is True,
              "case12: wheel ok (local trust)")

        # Plug must run at both entries and log real peer identity.
        got_obs = wait_for_log(facaded_log, "FACE_AUTH: observe",
                               offset=log_off, timeout=5.0)
        got_wheel = wait_for_log(facaded_log, "FACE_AUTH: wheel",
                                 offset=log_off, timeout=5.0)
        check(got_obs, "case12: FACE_AUTH consulted at FACE_ATTACH/observe")
        check(got_wheel, "case12: FACE_AUTH consulted at WHEEL_TAKE")

        data = facaded_log.read_bytes() if facaded_log.exists() else b""
        tail = data[log_off:].decode(errors="replace")
        line = next((ln for ln in tail.splitlines()
                     if "FACE_AUTH: observe" in ln), "")
        check("pid=" in line and "uid=" in line and "→ allow" in line,
              f"case12: observe auth logged identity + allow ({line!r})")
    finally:
        if ctl:
            ctl.close(quit_cmd=True)
        acme.close(quit_cmd=True)
        wait_for_session(env, lambda d: d.get("count") == 0, timeout=5.0)


# Two top-level Windows → two surfaces, each with its own declared title.
BP_TWO_WIN = (
    'App[\n'
    '  Window[\n'
    '    title("Left Window")\n'
    '    width(200)\n'
    '    height(120)\n'
    '    Box[ Label[ text("L") ] ]\n'
    '  ]\n'
    '  Window[\n'
    '    title("Right Window")\n'
    '    width(200)\n'
    '    height(120)\n'
    '    Box[ Label[ text("R") ] ]\n'
    '  ]\n'
    ']\n'
)


def case13_declared_window_titles(env: dict) -> None:
    print("--- Case 13: declared Window titles captured at REGISTER ---", flush=True)
    write_mock_env(user_close_ms=0)
    acme1 = None
    acme2 = None
    try:
        acme1 = start_acme(env, "ctlcase13a", "case13a")
        sinfo = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING",
        )
        s = sinfo.get("sessions", [{}])[0].get("surfaces", [{}])[0]
        check(s.get("title") == "InitTitle",
              f"case13: single-window declared title ({s.get('title')!r})")

        acme2 = start_acme(env, "ctlcase13b", "case13b", bp=BP_TWO_WIN)
        sinfo2 = wait_for_session(
            env,
            lambda d: d.get("count") == 2
            and any(
                x["app"] == "ctlcase13b" and len(x["surfaces"]) == 2
                and all(sf["state"] == "RUNNING" for sf in x["surfaces"])
                for x in d["sessions"]
            ),
        )
        sess_b = next((x for x in sinfo2.get("sessions", [])
                       if x.get("app") == "ctlcase13b"), {})
        titles = sorted(sf.get("title", "") for sf in sess_b.get("surfaces", []))
        check(titles == ["Left Window", "Right Window"],
              f"case13: per-surface titles from fan-out ({titles})")
        ids = [sf.get("id") for sf in sess_b.get("surfaces", [])]
        check(len(ids) == 2 and ids[0] != ids[1],
              f"case13: distinct surface ids for the two windows ({ids})")
    finally:
        if acme2:
            acme2.close(quit_cmd=True)
        if acme1:
            acme1.close(quit_cmd=True)
        wait_for_session(env, lambda d: d.get("count") == 0, timeout=5.0)


def case14_wait_sink(env: dict) -> None:
    print("--- Case 14: wait sink (until / silence / deadline / tail) ---", flush=True)
    write_mock_env(user_close_ms=0)
    acme = start_acme(env, "ctlcase14", "case14")
    ctl = None
    try:
        sinfo = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING",
        )
        if not check(sinfo.get("count") == 1, "case14: session RUNNING"):
            return
        sid = sinfo["sessions"][0]["id"]

        # already-true var eq → immediate match, no pump needed
        check(acme.cmd({"cmd": "set", "var": "title", "value": "ready"}).get("ok") is True,
              "case14: acme set title=ready")
        r = acme.cmd({"cmd": "wait", "until": {"var": "title", "eq": "ready"}, "timeout_ms": 100})
        check(r.get("why") == "match" and r.get("match_kind") == "var",
              f"case14: already-true var eq matches immediately ({r})")

        # deadline: the signal never comes
        r = acme.cmd({"cmd": "wait", "until": {"signal": "never"}, "timeout_ms": 300})
        check(r.get("ok") is True and r.get("why") == "deadline",
              f"case14: deadline when signal never arrives ({r.get('why')})")

        # silence: nothing happens at all
        r = acme.cmd({"cmd": "wait", "until": {"next": True},
                      "silence_ms": 400, "timeout_ms": 5000})
        check(r.get("why") == "silence",
              f"case14: silence fires on idle ({r.get('why')}, {r.get('ms')}ms)")

        # blocking match: a second ctl clicks "go" mid-wait
        fire_err = []

        def fire() -> None:
            try:
                c2 = JsonLineProc(
                    [str(CTL), "--facaded-socket", f"unix://{TMP / 'face.sock'}"],
                    env, LOG / "ctl_case14_fire.err")
                c2.cmd({"cmd": "take", "session": sid})
                c2.cmd({"cmd": "signal", "name": "go"})
                # Explicit release: a bare quit drops the seat and the
                # broker respawns facade-ctl as the face, which never
                # FACE_HELLOs — surface sticks in REPLACING.
                c2.cmd({"cmd": "release"})
                c2.close(quit_cmd=True)
            except Exception as e:  # noqa: BLE001 — surface in check()
                fire_err.append(e)

        t = threading.Timer(0.25, fire)
        t.start()
        r = acme.cmd({"cmd": "wait", "until": {"signal": "go"}, "timeout_ms": 5000},
                     timeout=7.0)
        t.join(timeout=5.0)
        check(not fire_err, f"case14: fire thread ok ({fire_err[:1]})")
        check(r.get("why") == "match" and r.get("match_kind") == "signal"
              and (r.get("event") or {}).get("name") == "go",
              f"case14: blocking wait matched signal go ({r.get('event')})")

        # tail rides along with the match
        r = acme.cmd({"cmd": "wait", "until": {"next": True},
                      "silence_ms": 300, "timeout_ms": 2000, "tail": 8})
        names = [e.get("name") for e in (r.get("tail") or [])]
        check("go" in names or "_surface_ready" in names,
              f"case14: tail carries recent context ({names})")

        # seq watermark: event_after replays events still in the ring
        r = acme.cmd({"cmd": "signals"})
        seq = int(r.get("seq") or 0)
        check(seq > 0, f"case14: signals reports monotonic seq ({seq})")
        r = acme.cmd({"cmd": "wait", "until": {"event_after": max(seq - 2, 0)},
                      "timeout_ms": 100})
        check(r.get("why") == "match" and r.get("match_kind") == "event",
              f"case14: event_after replays from ring ({r.get('event')})")

        # clear drops ring contents — next must NOT resurrect them
        acme.cmd({"cmd": "signals", "clear": True})
        r = acme.cmd({"cmd": "wait", "until": {"next": True},
                      "silence_ms": 300, "timeout_ms": 2000})
        check(r.get("why") == "silence",
              f"case14: signals clear does not resurrect events ({r.get('why')})")

        # ctl-side: wait for seat restore before observing (fire closed mid-REPLACE)
        sinfo = wait_for_session(
            env,
            lambda d: d.get("count") == 1
            and d["sessions"][0]["surfaces"][0]["state"] == "RUNNING",
        )
        check(sinfo.get("count") == 1, "case14: surface RUNNING after seat restore")

        ctl = JsonLineProc([str(CTL), "--facaded-socket", f"unix://{TMP / 'face.sock'}"],
                           env, LOG / "ctl_case14.err")
        r = ctl.cmd({"cmd": "observe", "session": sid})
        check(r.get("ok") is True, f"case14: ctl observe ok ({r})")
        r = ctl.cmd({"cmd": "wait", "until": {"var": "title", "eq": "ready"},
                     "timeout_ms": 2000})
        check(r.get("why") == "match",
              f"case14: ctl wait matches snapshot var ({r.get('why')})")

        # ctl blocking: acme sets a new value mid-wait (face←app mirror)
        def acme_set_late() -> None:
            acme.cmd({"cmd": "set", "var": "title", "value": "late-arrival"})

        t = threading.Timer(0.25, acme_set_late)
        t.start()
        r = ctl.cmd({"cmd": "wait", "until": {"var": "title", "eq": "late-arrival"},
                     "timeout_ms": 5000}, timeout=7.0)
        t.join(timeout=5.0)
        check(r.get("why") == "match" and r.get("match_kind") == "var",
              f"case14: ctl blocking wait matched live var ({r.get('event')})")
    finally:
        if ctl:
            ctl.close(quit_cmd=True)
        acme.close(quit_cmd=True)
        wait_for_session(env, lambda d: d.get("count") == 0, timeout=5.0)


def main() -> int:
    for p in (FACADED, CTL, ACME, MOCK_FACE, MID_TAKE, OBSERVE_CLOSE):
        if not p.exists():
            print(f"FAIL: missing binary {p}", flush=True)
            return 1

    setup_home()
    env = build_env()

    facaded_out = open(LOG / "facaded.out", "wb")
    facaded = subprocess.Popen(
        [str(FACADED), "--config", str(TMP / "config")],
        stdin=subprocess.DEVNULL,
        stdout=facaded_out,
        stderr=subprocess.STDOUT,
        env=env,
    )
    try:
        if not (wait_for_file(TMP / "bind.sock", 5.0) and wait_for_file(TMP / "face.sock", 5.0)):
            bad("facaded sockets did not appear")
            return 1
        ok("facaded started (isolated test/ctl/tmp)")

        case1_take_drive_release_and_var_replay(env)
        case2_app_quit_mid_replace(env, facaded)
        case3_ctl_sigkill_respawns_current_face(env)
        case4_release_then_user_x(env)
        case5_double_take_busy(env)
        case6_take_prehello_disconnect_restores_prev_face(env)
        case7_observe_close_ignored(env)
        case8_wheel_delegate_forward_and_exclusivity(env)
        case9_wheel_auto_return_on_disconnect(env)
        case10_multi_surface_attach_state(env)
        case11_observer_var_fanout(env)
        case12_auth_plug_consulted(env)
        case13_declared_window_titles(env)
        case14_wait_sink(env)
    finally:
        if facaded.poll() is None:
            facaded.terminate()
            try:
                facaded.wait(timeout=3.0)
            except subprocess.TimeoutExpired:
                facaded.kill()
                facaded.wait(timeout=2.0)
        facaded_out.close()

    print(f"RESULT: {g_pass} passed, {g_fail} failed", flush=True)
    return 0 if g_fail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
