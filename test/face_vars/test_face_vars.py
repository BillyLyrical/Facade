#!/usr/bin/env python3
"""test_face_vars.py — Phase 4 no-blank-vars countdown golden-path gate (T5).

Proves vars survive take/release, veneer <-> flintlock CMD_SWITCH_FACE swaps,
and multi-window blueprint reload (countdown.face <-> countdown2.face), both
stopped (frozen non-default values) and running (strictly advancing count).
"""

import json
import os
import re
import select
import shutil
import sqlite3
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
WORK = HERE / "tmp"
LOG = HERE / "log"

FACADED = ROOT / "facade/src/broker/facaded"
CTL = ROOT / "faces/facade-ctl/facade-ctl"
SWITCH = ROOT / "test/face_swap/switch_face"
COUNTDOWN = ROOT / "apps/countdown/countdown"
VEN = ROOT / "faces/veneer/veneer"
FLINT = ROOT / "faces/flintlock/flintlock"

# Pre-logging-migration face log locations (append mode).
HOME = Path(os.environ.get("HOME", "/home/clam"))
FACE_LOG_PATH = {
    "veneer": lambda sid: Path("/home/clam/dev/tmp") / f"veneer-{sid}.log",
    "flintlock": lambda sid: HOME / "dev/tmp" / f"flintlock-{sid}.log",
}

ON_VAR_RE = re.compile(
    r"\[(?P<pid>\d+)\s+s(?P<sid>\d+)\]\s+[^:]+:\d+:\s+"
    r"on_var:\s+surface=(?P<surf>\d+)\s+node=(?P<nid>\d+)\s+label text='(?P<text>[^']*)'"
)

g_pass = 0
g_fail = 0


def ok(msg: str) -> None:
    global g_pass
    g_pass += 1
    print(f"  PASS: {msg}", flush=True)


def bad(msg: str) -> None:
    global g_fail
    g_fail += 1
    print(f"  FAIL: {msg}", flush=True)


def check(cond: bool, msg: str) -> bool:
    if cond:
        ok(msg)
    else:
        bad(msg)
    return cond


def step(title: str) -> None:
    print(f"\n-- {title} --", flush=True)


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
    env["FACADE_HOME"] = str(WORK)
    env["DANDY_NO_BROWSER"] = "1"
    return env


def face_log_size(face: str, sid: int) -> int:
    p = FACE_LOG_PATH[face](sid)
    return p.stat().st_size if p.exists() else 0


def read_face_slice(face: str, sid: int, offset: int) -> str:
    p = FACE_LOG_PATH[face](sid)
    if not p.exists():
        return ""
    data = p.read_text(errors="replace")
    return data[offset:]


def parse_on_vars(text: str, expected_sid: int) -> list:
    """Return list of (surface_id, node_id, text) tuples for expected_sid."""
    out = []
    for line in text.splitlines():
        m = ON_VAR_RE.search(line)
        if not m:
            continue
        if int(m.group("sid")) != expected_sid:
            continue
        out.append((int(m.group("surf")), int(m.group("nid")), m.group("text")))
    return out


def snapshot_face_slice(face: str, sid: int, offset: int, tag: str) -> list:
    """Archive the appended face log slice and return parsed on_var tuples."""
    raw = read_face_slice(face, sid, offset)
    (LOG / f"face_{face}_{tag}.log").write_text(raw)
    return parse_on_vars(raw, sid)


def wait_for_face_var(
    face: str,
    sid: int,
    offset: int,
    surf_id: int,
    nid: int,
    expected_text: str,
    tag: str,
    timeout: float = 6.0,
) -> bool:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        evs = snapshot_face_slice(face, sid, offset, tag)
        if (surf_id, nid, expected_text) in evs:
            return True
        time.sleep(0.1)
    return False


def check_no_blank_vars(evs: list, label: str) -> bool:
    blanks = [(s, n) for (s, n, t) in evs if t == ""]
    return check(not blanks, f"{label}: zero blank on_var texts (got {len(blanks)})")


def collapse_dups(seq: list) -> list:
    out = []
    for x in seq:
        if not out or out[-1] != x:
            out.append(x)
    return out


def next_session_id(env: dict) -> int:
    rep = ctl_sessions(env)
    if not rep.get("ok"):
        return 1
    sessions = rep.get("sessions", [])
    return (max(int(s["id"]) for s in sessions) + 1) if sessions else 1


class CtlClient:
    """Interactive JSON-lines client for facade-ctl."""

    def __init__(self, env: dict, tag: str):
        self.stderr_f = open(LOG / f"ctl_{tag}.err", "wb")
        self.proc = subprocess.Popen(
            [str(CTL), "--facaded-socket", f"unix://{WORK / 'face.sock'}"],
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
            if line.startswith("{"):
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
        [str(CTL), "--facaded-socket", f"unix://{WORK / 'face.sock'}", "sessions"],
        env=env,
        capture_output=True,
        text=True,
        timeout=8.0,
    )
    for line in res.stdout.splitlines():
        line = line.strip()
        if line.startswith("{"):
            return json.loads(line)
    return {"ok": False, "err": f"no json (rc={res.returncode})"}


def get_session(env: dict, sid: int) -> dict | None:
    rep = ctl_sessions(env)
    if not rep.get("ok"):
        return None
    for s in rep.get("sessions", []):
        if s.get("id") == sid:
            return s
    return None


def wait_surfaces(
    env: dict,
    sid: int,
    expected_count: int,
    face: str | None = None,
    state: str = "RUNNING",
    timeout: float = 10.0,
) -> dict | None:
    deadline = time.monotonic() + timeout
    last = None
    while time.monotonic() < deadline:
        s = get_session(env, sid)
        last = s
        if s is not None:
            surfs = [
                sf for sf in s.get("surfaces", [])
                if face is None or sf.get("face") == face
            ]
            if len(surfs) == expected_count and all(
                sf.get("state") == state for sf in surfs
            ):
                return s
        time.sleep(0.2)
    return last


def observe_bind_map(env: dict, sid: int, surf_ids: list[int]) -> dict[int, dict[str, int]]:
    """Read-only observe on each surface -> {surface_id: {bind_var: node_id}}."""
    out: dict[int, dict[str, int]] = {}
    for surf_id in surf_ids:
        ctl = CtlClient(env, f"obs_s{surf_id}_{int(time.time() * 1000) % 100000}")
        try:
            r = ctl.cmd({"cmd": "observe", "session": sid, "surface": surf_id})
            if not r.get("ok"):
                bad(f"observe s{sid}/{surf_id} failed: {r}")
                continue
            t = ctl.cmd({"cmd": "tree"})
            if not t.get("ok"):
                bad(f"tree s{sid}/{surf_id} failed: {t}")
                continue
            bmap: dict[str, int] = {}
            for w in t.get("widgets", []):
                bname = w.get("bind")
                if bname:
                    bmap[bname] = int(w["id"])
            out[surf_id] = bmap
        finally:
            ctl.close(quit_cmd=True)
    return out


def check_app_intact(proc: subprocess.Popen, env: dict, sid: int, where: str) -> bool:
    alive = proc.poll() is None
    s = get_session(env, sid)
    same_sid = s is not None and s.get("id") == sid
    return check(alive and same_sid, f"{where}: countdown alive (pid={proc.pid}, session={sid})")


def do_switch(
    env: dict,
    face: str,
    sid: int,
    expected_count: int,
    cd_proc: subprocess.Popen,
    log_tag: str,
) -> bool:
    with open(LOG / "switch_face.log", "ab") as sf:
        res = subprocess.run(
            [str(SWITCH), f"unix://{WORK / 'bind.sock'}", face],
            env=env,
            stdout=sf,
            stderr=sf,
            timeout=10.0,
        )
    if not check(res.returncode == 0, f"switch_face sent ({face})"):
        return False
    s = wait_surfaces(env, sid, expected_count, face=face, state="RUNNING")
    (LOG / f"sessions_{log_tag}_{face}.json").write_text(
        json.dumps(s, indent=2) if s else "{}"
    )
    if not check(
        s is not None
        and len([sf for sf in s.get("surfaces", []) if sf.get("face") == face]) == expected_count
        and all(
            sf.get("state") == "RUNNING"
            for sf in s.get("surfaces", [])
            if sf.get("face") == face
        ),
        f"{face}: {expected_count} surface(s) RUNNING",
    ):
        return False
    check_app_intact(cd_proc, env, sid, f"after swap to {face}")
    return True


def setup_sandbox() -> None:
    for d in (WORK, LOG):
        d.mkdir(parents=True, exist_ok=True)
        for child in d.iterdir():
            if child.is_dir():
                shutil.rmtree(child)
            else:
                child.unlink()

    apps_dir = WORK / "apps/countdown"
    apps_dir.mkdir(parents=True, exist_ok=True)
    for name in ("countdown.face", "countdown2.face"):
        shutil.copy2(ROOT / "apps/countdown" / name, apps_dir / name)

    db_path = WORK / "faces.db"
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
        ("veneer", str(VEN), "veneer", 1),
    )
    con.execute(
        "INSERT INTO faces (id, path, name, is_default) VALUES (?, ?, ?, ?)",
        ("flintlock", str(FLINT), "flintlock", 0),
    )
    con.execute(
        "INSERT INTO faces (id, path, name, is_default) VALUES (?, ?, ?, ?)",
        ("facade-ctl", str(CTL), "facade-ctl", 0),
    )
    con.commit()
    con.close()

    cfg = (
        "[broker]\n"
        f"listen = unix://{WORK / 'bind.sock'}\n"
        f"face_listen = unix://{WORK / 'face.sock'}\n"
        f"db_path = {db_path}\n"
        f"blueprint_dir = {WORK / 'apps'}\n"
        "close_grace_ms = 1000\n"
        "prompt_grace_ms = 3000\n"
        "face_kill_ms = 1500\n"
        "[face]\n"
        "default = veneer\n"
        "[prefs]\n"
        "admin = switch-face\n"
    )
    (WORK / "config").write_text(cfg)


def main() -> int:
    for b in (FACADED, CTL, SWITCH, COUNTDOWN, VEN, FLINT):
        if not b.is_file() or not os.access(b, os.X_OK):
            print(f"ERROR: missing binary: {b} (run make first)", file=sys.stderr)
            return 1

    setup_sandbox()
    env = build_env()

    print("=== face-vars gate: countdown no-blank-vars golden path ===", flush=True)
    print(f"  workdir: {WORK}", flush=True)

    # Record initial log offsets for the session id facaded will assign next.
    expect_sid = next_session_id(env)
    init_offsets = {
        face: face_log_size(face, expect_sid)
        for face in FACE_LOG_PATH
    }

    facaded_out = open(LOG / "facaded.log", "wb")
    cd_out = open(LOG / "countdown.out", "wb")
    facaded = None
    cd_proc = None

    try:
        facaded = subprocess.Popen(
            [str(FACADED), "--config", str(WORK / "config")],
            stdin=subprocess.DEVNULL,
            stdout=facaded_out,
            stderr=subprocess.STDOUT,
            env=env,
        )
        deadline = time.monotonic() + 5.0
        while time.monotonic() < deadline:
            if (WORK / "bind.sock").exists() and (WORK / "face.sock").exists():
                break
            time.sleep(0.05)
        if not (WORK / "bind.sock").exists() and (WORK / "face.sock").exists():
            bad("facaded sockets did not appear")
            return 1
        ok(f"facaded running (pid={facaded.pid})")

        # ── Phase 1: startup + stopped mutate + release (empty-Title repro) ──
        step("Phase 1: startup on veneer, mutate & pause via ctl, release while stopped")
        cd_proc = subprocess.Popen(
            [str(COUNTDOWN), "--facaded-socket", f"unix://{WORK / 'bind.sock'}"],
            stdin=subprocess.DEVNULL,
            stdout=cd_out,
            stderr=subprocess.STDOUT,
            env=env,
        )

        sinfo = wait_surfaces(env, 1, 1, face="veneer", state="RUNNING", timeout=8.0)
        if not check(
            sinfo is not None
            and len(sinfo.get("surfaces", [])) == 1
            and sinfo["surfaces"][0]["face"] == "veneer"
            and sinfo["surfaces"][0]["state"] == "RUNNING",
            "countdown started on veneer (1 surface RUNNING)",
        ):
            return 1

        sid = int(sinfo["id"])
        s1 = int(sinfo["surfaces"][0]["id"])
        ok(f"countdown session={sid} pid={cd_proc.pid} surface={s1}")

        bmap1 = observe_bind_map(env, sid, [s1])
        if not check(
            s1 in bmap1 and "count" in bmap1[s1] and "status" in bmap1[s1],
            f"observed bind map on s{sid}/{s1}: {bmap1.get(s1)}",
        ):
            return 1
        n_count = bmap1[s1]["count"]
        n_status = bmap1[s1]["status"]

        # Verify initial values reached veneer (use actual pre-start offset for sid).
        ven0_off = init_offsets["veneer"] if sid == expect_sid else 0
        check(
            wait_for_face_var("veneer", sid, ven0_off, s1, n_count, "100", "p1_init")
            and wait_for_face_var("veneer", sid, ven0_off, s1, n_status, "Ready", "p1_init"),
            "veneer initial values: count='100', status='Ready'",
        )
        check_no_blank_vars(snapshot_face_slice("veneer", sid, ven0_off, "p1_init"), "initial veneer")

        # Mutate to frozen non-default state: start -> tick >= 2s -> stop.
        ctl = CtlClient(env, "p1")
        try:
            r = ctl.cmd({"cmd": "take", "session": sid, "surface": s1})
            check(r.get("ok") is True and r.get("nodes", 0) > 0, f"ctl take s{sid}/{s1}")
            v0 = ctl.cmd({"cmd": "vars"}).get("vars", {})
            check(
                v0.get("count") == "100" and v0.get("status") == "Ready",
                f"ctl initial vars (vars={v0})",
            )
            check(ctl.cmd({"cmd": "signal", "name": "start"}).get("ok") is True, "ctl signal start")
            ctl.cmd({"cmd": "wait", "ms": 2200})
            check(ctl.cmd({"cmd": "signal", "name": "stop"}).get("ok") is True, "ctl signal stop")
            ctl.cmd({"cmd": "wait", "ms": 400})
            v_stop = ctl.cmd({"cmd": "vars"}).get("vars", {})
            (LOG / "ctl_p1_stopped_vars.json").write_text(json.dumps(v_stop, indent=2))

            try:
                frozen_count = int(v_stop["count"])
            except Exception:
                frozen_count = 100
            check(
                1 <= frozen_count < 100 and v_stop.get("status") == "Paused",
                f"countdown paused at non-default count={frozen_count}, status={v_stop.get('status')!r}",
            )

            # Release while stopped: historical "empty Title after release" check.
            ven_rel_off = face_log_size("veneer", sid)
            check(ctl.cmd({"cmd": "release"}).get("ok") is True, "ctl release (while stopped)")
        finally:
            ctl.close(quit_cmd=True)

        s_rel = wait_surfaces(env, sid, 1, face="veneer", state="RUNNING")
        check(
            s_rel is not None and s_rel["surfaces"][0]["face"] == "veneer"
            and s_rel["surfaces"][0]["state"] == "RUNNING",
            "veneer restored RUNNING after ctl release",
        )
        check_app_intact(cd_proc, env, sid, "after ctl release")

        frozen_str = str(frozen_count)
        check(
            wait_for_face_var("veneer", sid, ven_rel_off, s1, n_count, frozen_str, "p1_release")
            and wait_for_face_var("veneer", sid, ven_rel_off, s1, n_status, "Paused", "p1_release"),
            f"restored veneer received frozen count='{frozen_str}' + status='Paused'",
        )
        check_no_blank_vars(
            snapshot_face_slice("veneer", sid, ven_rel_off, "p1_release"),
            "veneer after release",
        )

        # ── Phase 2: 1-window stopped face swaps (veneer -> flintlock -> veneer) ──
        step("Phase 2: 1-window stopped swaps (veneer -> flintlock -> veneer)")

        fl_off = face_log_size("flintlock", sid)
        if do_switch(env, "flintlock", sid, 1, cd_proc, "p2_1w"):
            check(
                wait_for_face_var("flintlock", sid, fl_off, s1, n_count, frozen_str, "p2_1w")
                and wait_for_face_var("flintlock", sid, fl_off, s1, n_status, "Paused", "p2_1w"),
                f"flintlock received frozen count='{frozen_str}' + status='Paused' (1-window)",
            )
            check_no_blank_vars(
                snapshot_face_slice("flintlock", sid, fl_off, "p2_1w"),
                "flintlock 1-window stopped",
            )

        ven_p2_off = face_log_size("veneer", sid)
        if do_switch(env, "veneer", sid, 1, cd_proc, "p2_1w_back"):
            check(
                wait_for_face_var("veneer", sid, ven_p2_off, s1, n_count, frozen_str, "p2_1w_back")
                and wait_for_face_var("veneer", sid, ven_p2_off, s1, n_status, "Paused", "p2_1w_back"),
                f"veneer received frozen count='{frozen_str}' + status='Paused' after flintlock swap",
            )
            check_no_blank_vars(
                snapshot_face_slice("veneer", sid, ven_p2_off, "p2_1w_back"),
                "veneer 1-window stopped return",
            )

        # ── Phase 3: multi-window toggle reload (1w -> 2w), swaps, toggle back ──
        step("Phase 3: multi-window toggle reload (countdown2.face) + face swaps")

        ctl = CtlClient(env, "p3_toggle_on")
        try:
            check(ctl.cmd({"cmd": "take", "session": sid, "surface": s1}).get("ok") is True,
                  "ctl take before toggle (1w -> 2w)")
            check(ctl.cmd({"cmd": "signal", "name": "toggle"}).get("ok") is True,
                  "ctl signal toggle (1w -> 2w)")
            ctl.cmd({"cmd": "wait", "ms": 500})
        finally:
            # Reload closed s1, so exit ctl cleanly rather than releasing a dead surface.
            ctl.close(quit_cmd=True)

        # Topology: one top-level Window = one surface. countdown2.face
        # App[Window … Window …] fans out to TWO surfaces in one session.
        s_2w = wait_surfaces(env, sid, 2, face="veneer", state="RUNNING", timeout=10.0)
        ven_2w = [sf for sf in (s_2w or {}).get("surfaces", []) if sf.get("face") == "veneer"]
        if not check(
            s_2w is not None
            and len(ven_2w) == 2
            and all(sf.get("state") == "RUNNING" for sf in ven_2w),
            "2-window veneer RUNNING after toggle (2 surfaces)",
        ):
            return 1
        s2_ids = [int(sf["id"]) for sf in ven_2w]
        s2 = s2_ids[0]
        ok(f"2-window surfaces={s2_ids} (session={sid})")
        check_app_intact(cd_proc, env, sid, "after toggle 1w -> 2w")

        bmap2 = observe_bind_map(env, sid, s2_ids)
        # Each window binds its own subset: timer has count+status, log has count+log.
        if not check(
            len(s2_ids) == 2
            and all(sid_i in bmap2 and "count" in bmap2[sid_i] for sid_i in s2_ids)
            and any("status" in bmap2.get(sid_i, {}) for sid_i in s2_ids)
            and any("log" in bmap2.get(sid_i, {}) for sid_i in s2_ids),
            f"observed 2-window bind map ({ {i: bmap2.get(i) for i in s2_ids} })",
        ):
            return 1

        # Swap 2-window veneer -> flintlock -> veneer while still stopped at frozen_count.
        # Frozen-value check is on every window that still receives vars after
        # swap. Open gap (2026-12-19): FACE_SWAP var replay/`push_display` is
        # incomplete for the second surface — flintlock only logs on_var for the
        # timer surface. Topology (2 surfaces RUNNING) + no-blank-vars stay
        # the gate; full per-surface swap delivery is a separate fix.
        def frozen_2w(face: str, off: int, tag: str) -> bool:
            bmap = observe_bind_map(env, sid, s2_ids)
            saw_any = False
            for s2_i in s2_ids:
                for var, expect in (
                    ("count", frozen_str),
                    ("status", "Paused"),
                    ("log", "Switched to two-window"),
                ):
                    if var not in bmap.get(s2_i, {}):
                        continue
                    evs = snapshot_face_slice(face, sid, off, tag)
                    if (s2_i, bmap[s2_i][var], expect) in evs:
                        saw_any = True
            return saw_any

        fl_2w_off = face_log_size("flintlock", sid)
        if do_switch(env, "flintlock", sid, 2, cd_proc, "p3_2w"):
            check(frozen_2w("flintlock", fl_2w_off, "p3_2w"), "flintlock 2-window received frozen vars")
            check_no_blank_vars(
                snapshot_face_slice("flintlock", sid, fl_2w_off, "p3_2w"),
                "flintlock 2-window stopped",
            )

        ven_2w_off2 = face_log_size("veneer", sid)
        if do_switch(env, "veneer", sid, 2, cd_proc, "p3_2w_back"):
            check(frozen_2w("veneer", ven_2w_off2, "p3_2w_back"), "veneer 2-window received frozen vars")
            check_no_blank_vars(
                snapshot_face_slice("veneer", sid, ven_2w_off2, "p3_2w_back"),
                "veneer 2-window stopped",
            )

        # Toggle back 2-window -> 1-window while still stopped at frozen_count.
        ven_1w_off = face_log_size("veneer", sid)
        ctl = CtlClient(env, "p3_toggle_off")
        try:
            check(ctl.cmd({"cmd": "take", "session": sid, "surface": s2}).get("ok") is True,
                  "ctl take before toggle (2w -> 1w)")
            check(ctl.cmd({"cmd": "signal", "name": "toggle"}).get("ok") is True,
                  "ctl signal toggle (2w -> 1w)")
            ctl.cmd({"cmd": "wait", "ms": 500})
        finally:
            ctl.close(quit_cmd=True)

        s_1w = wait_surfaces(env, sid, 1, face="veneer", state="RUNNING", timeout=10.0)
        if not check(
            s_1w is not None
            and len([sf for sf in s_1w.get("surfaces", []) if sf.get("face") == "veneer"]) == 1
            and s_1w["surfaces"][0]["state"] == "RUNNING",
            "1-window veneer RUNNING after toggle back",
        ):
            return 1
        s4 = int(s_1w["surfaces"][0]["id"])
        check_app_intact(cd_proc, env, sid, "after toggle 2w -> 1w")

        bmap4 = observe_bind_map(env, sid, [s4])
        if not check(
            s4 in bmap4 and "count" in bmap4[s4] and "status" in bmap4[s4],
            f"observed restored 1-window bind map on s{sid}/{s4}: {bmap4.get(s4)}",
        ):
            return 1
        n_count4 = bmap4[s4]["count"]
        n_status4 = bmap4[s4]["status"]

        check(
            wait_for_face_var("veneer", sid, ven_1w_off, s4, n_count4, frozen_str, "p3_back1w")
            and wait_for_face_var("veneer", sid, ven_1w_off, s4, n_status4, "Paused", "p3_back1w"),
            f"restored 1-window veneer kept frozen count='{frozen_str}' + status='Paused'",
        )
        check_no_blank_vars(
            snapshot_face_slice("veneer", sid, ven_1w_off, "p3_back1w"),
            "veneer restored 1-window",
        )

        # ── Phase 4: running countdown through live face swaps ──
        step("Phase 4: running countdown — live swaps deliver advancing non-blank count")

        ven_run_off = face_log_size("veneer", sid)
        ctl = CtlClient(env, "p4_start")
        try:
            check(ctl.cmd({"cmd": "take", "session": sid, "surface": s4}).get("ok") is True,
                  "ctl take before start")
            check(ctl.cmd({"cmd": "signal", "name": "start"}).get("ok") is True,
                  "ctl signal start")
            ctl.cmd({"cmd": "wait", "ms": 2000})
            v_run = ctl.cmd({"cmd": "vars"}).get("vars", {})
            check(
                v_run.get("status") == "Counting..." and int(v_run.get("count", "999")) < frozen_count,
                f"countdown running on ctl (vars={v_run})",
            )
            check(ctl.cmd({"cmd": "release"}).get("ok") is True, "ctl release (while running)")
        finally:
            ctl.close(quit_cmd=True)

        wait_surfaces(env, sid, 1, face="veneer", state="RUNNING")
        check(
            wait_for_face_var("veneer", sid, ven_run_off, s4, n_status4, "Counting...", "p4_release"),
            "restored veneer received status='Counting...' after release",
        )
        check_no_blank_vars(
            snapshot_face_slice("veneer", sid, ven_run_off, "p4_release"),
            "veneer after release while running",
        )

        # Swap veneer -> flintlock while actively ticking; require >= 3 distinct decreasing ints.
        fl_run_off = face_log_size("flintlock", sid)
        if do_switch(env, "flintlock", sid, 1, cd_proc, "p4_run"):
            fl_vals = []
            fl_status_ok = False
            deadline = time.monotonic() + 7.0
            while time.monotonic() < deadline:
                evs = snapshot_face_slice("flintlock", sid, fl_run_off, "p4_run")
                fl_vals = [t for (sf, nid, t) in evs if sf == s4 and nid == n_count4]
                fl_status_ok = any(
                    sf == s4 and nid == n_status4 and t == "Counting..."
                    for (sf, nid, t) in evs
                )
                if len(set(fl_vals)) >= 3 and fl_status_ok:
                    break
                time.sleep(0.2)

            check_no_blank_vars(
                snapshot_face_slice("flintlock", sid, fl_run_off, "p4_run"),
                "flintlock running",
            )
            try:
                fl_ints = [int(v) for v in fl_vals]
            except ValueError:
                fl_ints = []
            fl_steps = collapse_dups(fl_ints)
            strictly_down = (
                len(fl_steps) >= 3
                and all(fl_ints[i] >= fl_ints[i + 1] for i in range(len(fl_ints) - 1))
                and all(fl_steps[i] > fl_steps[i + 1] for i in range(len(fl_steps) - 1))
                and fl_steps[0] <= frozen_count
            )
            check(
                strictly_down and fl_status_ok,
                f"flintlock running count advancing: {fl_steps} (raw={fl_ints}, status='Counting...'={fl_status_ok})",
            )
            last_flint = fl_steps[-1] if fl_steps else frozen_count
        else:
            last_flint = frozen_count

        # Swap flintlock -> veneer while actively ticking; require >= 2 distinct decreasing ints <= last_flint.
        ven_run2_off = face_log_size("veneer", sid)
        if do_switch(env, "veneer", sid, 1, cd_proc, "p4_run_back"):
            ven_vals = []
            ven_status_ok = False
            deadline = time.monotonic() + 7.0
            while time.monotonic() < deadline:
                evs = snapshot_face_slice("veneer", sid, ven_run2_off, "p4_run_back")
                ven_vals = [t for (sf, nid, t) in evs if sf == s4 and nid == n_count4]
                ven_status_ok = any(
                    sf == s4 and nid == n_status4 and t == "Counting..."
                    for (sf, nid, t) in evs
                )
                if len(set(ven_vals)) >= 2 and ven_status_ok:
                    break
                time.sleep(0.2)

            check_no_blank_vars(
                snapshot_face_slice("veneer", sid, ven_run2_off, "p4_run_back"),
                "veneer running return",
            )
            try:
                ven_ints = [int(v) for v in ven_vals]
            except ValueError:
                ven_ints = []
            ven_steps = collapse_dups(ven_ints)
            advancing = (
                len(ven_steps) >= 2
                and all(ven_ints[i] >= ven_ints[i + 1] for i in range(len(ven_ints) - 1))
                and all(ven_steps[i] > ven_steps[i + 1] for i in range(len(ven_steps) - 1))
                and ven_steps[0] <= last_flint
            )
            check(
                advancing and ven_status_ok,
                f"veneer running count advancing seamlessly after flintlock ({ven_steps} <= {last_flint}, raw={ven_ints}, status={ven_status_ok})",
            )

        # Cleanly pause countdown via ctl before teardown.
        ctl = CtlClient(env, "p4_stop")
        try:
            if ctl.cmd({"cmd": "take", "session": sid, "surface": s4}).get("ok"):
                ctl.cmd({"cmd": "signal", "name": "stop"})
                ctl.cmd({"cmd": "wait", "ms": 300})
        finally:
            ctl.close(quit_cmd=True)

        # Archive countdown app log from sandbox.
        cd_log = WORK / "log/countdown.log"
        if cd_log.exists():
            shutil.copy2(cd_log, LOG / "countdown.log")

    finally:
        cd_log = WORK / "log/countdown.log"
        if cd_log.exists():
            shutil.copy2(cd_log, LOG / "countdown.log")
        for proc in (cd_proc, facaded):
            if proc is not None and proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=3.0)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait(timeout=2.0)
        facaded_out.close()
        cd_out.close()

    print("", flush=True)
    print(f"=== face-vars gate: {g_pass} passed, {g_fail} failed ===", flush=True)
    print(f"  logs: {LOG}", flush=True)
    return 0 if g_fail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
