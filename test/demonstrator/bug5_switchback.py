#!/usr/bin/env python3
"""Bug 5 human-tour verify (automated): Stage B narrator switch-back.

Repro (was documented in bug_analysis.md — file removed):
  visage/CMD_SWITCH_FACE away from veneer → switch back →
  is the narration still on the TextArea?

Drives the same wire path visage Try uses (switch_face admin driver),
against a real Stage B tour guide (demonstrator.py) on a sandbox facaded.
Observes veneer's on_var textarea log lines — ground truth for what the
face actually applied, not what the app sent.
"""
from __future__ import annotations

import os
import re
import shutil
import signal
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
WORK = HERE / "tmp"
LOGD = HERE / "log"
REPO = ROOT

FACADED = REPO / "facade/src/broker/facaded"
SWITCH = REPO / "test/face_swap/switch_face"
GUIDE = REPO / "apps/demonstrator/demonstrator.py"
VEN_LOG = Path("/home/clam/dev/tmp/veneer-1.log")

TEXTAREA_RE = re.compile(
    r"on_var:\s+surface=\d+\s+node=\d+\s+textarea text='(?P<text>.*)'",
    re.S,
)
# Welcome Stage B narration (first say after open)
WELCOME_SNIP = "Welcome to Stage 2"
# Also accept a later beat if welcome already scrolled — Page label is enough
PAGE_RE = re.compile(r"on_var:.*label text='Page \d+/19")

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
    ok(msg) if cond else bad(msg)
    return cond


def step(title: str) -> None:
    print(f"\n-- {title} --", flush=True)


def env() -> dict:
    e = os.environ.copy()
    e["LD_LIBRARY_PATH"] = (
        str(REPO / "facade/lib")
        + ":"
        + e.get("LD_LIBRARY_PATH", "")
    )
    e["FACADE_HOME"] = str(WORK)
    e["DANDY_NO_BROWSER"] = "1"
    # DISPLAY must already be set (GUI faces)
    return e


def veneer_log_offset() -> int:
    return VEN_LOG.stat().st_size if VEN_LOG.exists() else 0


def veneer_slice(off: int) -> str:
    if not VEN_LOG.exists():
        return ""
    data = VEN_LOG.read_text(errors="replace")
    return data[off:]


def wait_textarea(off: int, needle: str, timeout: float = 8.0) -> str | None:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        sl = veneer_slice(off)
        # textarea text='...' may span lines until closing '
        for m in TEXTAREA_RE.finditer(sl):
            if needle in m.group("text"):
                return m.group("text")
        time.sleep(0.15)
    return None


def wait_face_state(face: str, timeout: float = 10.0) -> bool:
    """Poll facade-ctl sessions until surfaces[0].face == face."""
    ctl = REPO / "faces/facade-ctl/facade-ctl"
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        try:
            out = subprocess.run(
                [
                    str(ctl),
                    "--facaded-socket",
                    f"unix://{WORK / 'face.sock'}",
                ],
                input='{"cmd":"sessions"}\n',
                capture_output=True,
                text=True,
                timeout=5,
                env=env(),
            )
        except (OSError, subprocess.TimeoutExpired):
            time.sleep(0.3)
            continue
        # last JSON line
        lines = [ln for ln in out.stdout.splitlines() if ln.strip().startswith("{")]
        if not lines:
            time.sleep(0.3)
            continue
        import json

        try:
            rep = json.loads(lines[-1])
        except json.JSONDecodeError:
            time.sleep(0.3)
            continue
        sess = (rep.get("sessions") or [{}])[0]
        surf = ((sess.get("surfaces") or [{}])[0])
        if surf.get("face") == face and surf.get("state") == "RUNNING":
            return True
        time.sleep(0.3)
    return False


def do_switch(face: str) -> bool:
    r = subprocess.run(
        [str(SWITCH), f"unix://{WORK / 'bind.sock'}", face],
        capture_output=True,
        text=True,
        timeout=15,
        env=env(),
    )
    (LOGD / f"switch_{face}.out").write_text(r.stdout + r.stderr)
    return r.returncode == 0


def main() -> int:
    print("=== Bug 5 tour verify: switch-back to veneer ===", flush=True)

    if not os.environ.get("DISPLAY"):
        print("ERROR: DISPLAY unset — veneer needs a display", file=sys.stderr)
        return 2
    for b in (FACADED, SWITCH, GUIDE):
        if not os.access(b, os.X_OK if b != GUIDE else os.R_OK):
            print(f"ERROR: missing {b}", file=sys.stderr)
            return 2

    # Clean slate (AGENTS: clear logs before test; kill leftovers by PID only)
    if WORK.exists():
        shutil.rmtree(WORK)
    LOGD.mkdir(parents=True, exist_ok=True)
    for p in (LOGD.glob("*")):
        p.unlink(missing_ok=True)
    if VEN_LOG.exists():
        VEN_LOG.unlink()

    e = env()
    # Seed via guide's sandbox writer by importing write_facaded_sandbox
    sys.path.insert(0, str(REPO / "apps/demonstrator"))
    # demonstrator.py runs side effects? It only under __main__ — safe import
    import demonstrator as demo

    demo.FACADE_HOME = str(WORK)
    p = demo.write_facaded_sandbox()

    # Allow switch_face admin (visage path equivalent for automation)
    cfg = Path(p["config"])
    text = cfg.read_text()
    text = text.replace(
        "admin = visage,demonstrator",
        "admin = visage,demonstrator,switch-face",
    )
    cfg.write_text(text)

    step("start facaded")
    facaded_log = open(LOGD / "facaded.log", "ab")
    facaded = subprocess.Popen(
        [str(FACADED), "--config", p["config"]],
        stdout=facaded_log,
        stderr=subprocess.STDOUT,
        env=e,
        start_new_session=True,
    )
    bind_path = WORK / "bind.sock"
    for _ in range(50):
        if bind_path.exists():
            break
        time.sleep(0.1)
    check(bind_path.exists(), f"bind socket up (pid {facaded.pid})")
    if not bind_path.exists():
        return 1

    step("start Stage B tour guide")
    guide_env = {
        **e,
        "DEMO_STAGE": "B",
        "FACADE_BROKER_URI": p["bind"],
        "FACADE_HOME": str(WORK),
        "LD_LIBRARY_PATH": e["LD_LIBRARY_PATH"],
    }
    guide_out = open(LOGD / "guide.out", "wb")
    guide = subprocess.Popen(
        [sys.executable, str(GUIDE)],
        stdout=guide_out,
        stderr=subprocess.STDOUT,
        env=guide_env,
        start_new_session=True,
    )

    # Wait for welcome narration on veneer
    step("wait for welcome narration on veneer")
    # session id is 1 for first session
    off = 0
    # give veneer time to spawn and log
    welcome = None
    deadline = time.monotonic() + 20.0
    while time.monotonic() < deadline and welcome is None:
        # off stays 0 until first appearance — we want first textarea
        welcome = wait_textarea(0, WELCOME_SNIP, timeout=2.0)
        if guide.poll() is not None:
            bad(f"guide exited early rc={guide.returncode}")
            break
    check(welcome is not None, f"welcome narration applied on veneer ({WELCOME_SNIP!r})")
    if welcome is None:
        # dump diagnostics
        sl = veneer_slice(0)
        (LOGD / "veneer_full.log").write_text(sl)
        print("  veneer log tail:", flush=True)
        print("\n".join(sl.splitlines()[-30:]), flush=True)
        return 1
    ok(f"textarea snippet: {welcome[:80]!r}")

    # Capture offset after welcome so post-switch lines are new
    off = veneer_log_offset()
    # Also ensure a distinctive narration is current: guide already said welcome.
    # Optionally advance one beat via signal? Keep welcome — it's the open say.

    step("switch veneer → flintlock")
    check(do_switch("flintlock"), "switch_face flintlock send rc=0")
    check(wait_face_state("flintlock", 10.0), "session RUNNING on flintlock")

    step("switch flintlock → veneer (the Bug 5 repro)")
    off2 = veneer_log_offset()
    check(do_switch("veneer"), "switch_face veneer send rc=0")
    check(wait_face_state("veneer", 10.0), "session RUNNING on veneer")

    # After switch-back, face must receive (or stash-flush) narration.
    # App-side repaint also re-sends on surface_ready — both paths count
    # for the tour verify: is the text ON the face?
    step("check narration after switch-back")
    # Wait for rebuild + var apply
    got = wait_textarea(off2, WELCOME_SNIP, timeout=8.0)
    if got is None:
        # Maybe face got tree but vars only from stash without new log if
        # unchanged? veneer always logs on_var apply. Also check full log
        # for any textarea with welcome after off2.
        got = wait_textarea(off2, WELCOME_SNIP, timeout=3.0)
    check(
        got is not None,
        "narration textarea re-applied on veneer after switch-back",
    )
    if got is None:
        sl = veneer_slice(off2)
        (LOGD / "veneer_after_switch.log").write_text(sl)
        full = veneer_slice(0)
        (LOGD / "veneer_full.log").write_text(full)
        print("  --- veneer slice after switch ---", flush=True)
        print(sl[-2000:] if len(sl) > 2000 else sl, flush=True)
        # Was welcome ever applied pre-switch only?
        if WELCOME_SNIP in full:
            print("  NOTE: welcome present earlier in log but not after switch", flush=True)
    else:
        ok(f"post-switch textarea: {got[:80]!r}")
        # Must not be empty / default-only
        check(got.strip() != "", "post-switch narration non-empty")

    # Cleanup: kill by PID only
    step("cleanup")
    for proc, name in ((guide, "guide"), (facaded, "facaded")):
        if proc.poll() is None:
            try:
                os.killpg(proc.pid, signal.SIGTERM)
            except (ProcessLookupError, PermissionError):
                proc.terminate()
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                try:
                    os.killpg(proc.pid, signal.SIGKILL)
                except (ProcessLookupError, PermissionError):
                    proc.kill()
            print(f"  stopped {name} pid={proc.pid}", flush=True)
    # Kill any veneer spawned for session 1 (by pid from log if present)
    # Do not pkill -f. Leave other-checkout facadeds alone.
    # veneer pid from log lines: [NNNN s1]
    if VEN_LOG.exists():
        m = re.search(r"\[(\d+) s1\]", VEN_LOG.read_text(errors="replace"))
        if m:
            vpid = int(m.group(1))
            try:
                os.kill(vpid, signal.SIGTERM)
            except ProcessLookupError:
                pass

    print(
        f"\n=== Bug 5 switch-back verify: {g_pass} passed, {g_fail} failed ===",
        flush=True,
    )
    return 0 if g_fail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
