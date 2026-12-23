#!/usr/bin/env python3
"""test_open.py — how brochure handles file selection.

Two channels into the viewer:
  pick  — ComboBox catalog selection (index or key)
  open  — FilePicker path (may be outside the catalog)

Layout: test/brochure/tmp/ (squiz sockets) and test/brochure/log/.
"""

from __future__ import annotations

import json
import os
import re
import select
import shutil
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
TMP = HERE / "tmp"
LOG = HERE / "log"
REPO = ROOT

SQUIZ = REPO / "facade/src/squiz/squiz"
VENEER = REPO / "faces/veneer/veneer"
BROCHURE = REPO / "apps/brochure/brochure"
BP = REPO / "apps/brochure/brochure.face"
DOCS = REPO / "facade/doc"
CTL = REPO / "faces/facade-ctl/facade-ctl"

OUTSIDE_MD = REPO / "_tmp/brochure_open/outside.md"
NOTES_TXT = REPO / "_tmp/brochure_open/notes.txt"
MISSING = REPO / "_tmp/brochure_open/no_such_file.md"
DIR_PATH = REPO / "_tmp/brochure_open"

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
    env["LD_LIBRARY_PATH"] = ":".join(
        [str(REPO / "facade/lib"), env.get("LD_LIBRARY_PATH", "")]
    ).rstrip(":")
    env["FACADE_HOME"] = str(TMP)
    env.setdefault("DISPLAY", "localhost:11.0")
    return env


class JsonLineProc:
    def __init__(self, argv, env, stderr_path: Path):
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
            try:
                return json.loads(line)
            except json.JSONDecodeError:
                continue
        return {"ok": False, "err": "timeout_or_eof"}

    def cmd(self, obj: dict, timeout: float = 8.0) -> dict:
        self.send(obj)
        return self.recv(timeout=timeout)

    def close(self) -> None:
        try:
            if self.proc.poll() is None:
                self.send({"cmd": "quit"})
                self.recv(timeout=1.5)
        except Exception:
            pass
        try:
            if self.proc.poll() is None:
                self.proc.kill()
            self.proc.wait(timeout=2.0)
        except Exception:
            pass
        try:
            self.stderr_f.close()
        except Exception:
            pass


def wait_for(pat: str, path: Path, timeout: float = 8.0) -> str | None:
    deadline = time.monotonic() + timeout
    rx = re.compile(pat)
    while time.monotonic() < deadline:
        if path.is_file():
            text = path.read_text(errors="replace")
            m = rx.search(text)
            if m:
                return m.group(1) if m.lastindex else m.group(0)
        time.sleep(0.05)
    return None


def read_log(path: Path) -> str:
    return path.read_text(errors="replace") if path.is_file() else ""


def brochure_opens(log_text: str) -> list[str]:
    return re.findall(r"^brochure: open (.+)$", log_text, re.M)


def main() -> int:
    shutil.rmtree(TMP, ignore_errors=True)
    shutil.rmtree(LOG, ignore_errors=True)
    TMP.mkdir(parents=True)
    LOG.mkdir(parents=True)

    env = build_env()
    squiz_err = LOG / "squiz.err"
    ctl_err = LOG / "ctl.err"

    # Ensure sample files exist
    OUTSIDE_MD.parent.mkdir(parents=True, exist_ok=True)
    if not OUTSIDE_MD.is_file():
        OUTSIDE_MD.write_text("# Outside catalog doc\n\nHello from outside.\n")
    if not NOTES_TXT.is_file():
        NOTES_TXT.write_text("plain text, not markdown\nno heading here\n")

    print("=== start squiz + brochure ===", flush=True)
    squiz = subprocess.Popen(
        [
            str(SQUIZ),
            "-f", str(VENEER),
            "-b", str(BP),
            "-l", str(BROCHURE),
            "--",
            "--docs", str(DOCS),
        ],
        env=env,
        stderr=open(squiz_err, "wb"),
        stdout=open(LOG / "squiz.out", "wb"),
    )

    try:
        # squiz logs: face-uri: unix:///abs/path.sock
        face_uri = wait_for(r"face-uri:\s*(unix://\S+)", squiz_err, 10.0)
        bind_uri = wait_for(r"bind-uri:\s*(unix://\S+)", squiz_err, 10.0)
        if not face_uri or not bind_uri:
            text = read_log(squiz_err)
            m_f = re.search(r"face-uri:\s*(unix://\S+)", text)
            m_b = re.search(r"bind-uri:\s*(unix://\S+)", text)
            face_uri = m_f.group(1) if m_f else None
            bind_uri = m_b.group(1) if m_b else None
        if not face_uri or not bind_uri:
            bad(f"squiz sockets not found in squiz.err:\n{read_log(squiz_err)[:2000]}")
            return 1
        print(f"  face={face_uri}\n  bind={bind_uri}", flush=True)

        # brochure stdout is squiz's stdout
        bound = wait_for(r"brochure: bound to", LOG / "squiz.out", 10.0)
        if not check(bool(bound), "brochure bound to squiz"):
            bad(f"squiz.out:\n{read_log(LOG / 'squiz.out')[:1500]}")
            bad(f"squiz.err:\n{read_log(squiz_err)[:1500]}")
            return 1

        ctl = JsonLineProc(
            [str(CTL), "--facaded-socket", face_uri],
            env,
            ctl_err,
        )
        # If banner was a timeout, still proceed — cmds have their own timeouts.
        print(f"  ctl banner: {ctl.banner}", flush=True)
        # banner may be an error reply; still try commands

        # list sessions
        sess = ctl.cmd({"cmd": "sessions"}, timeout=8.0)
        print(f"  sessions: {sess}", flush=True)
        sessions = sess.get("sessions") or []
        sid = None
        if isinstance(sessions, list):
            for s in sessions:
                if not isinstance(s, dict):
                    continue
                name = str(s.get("app") or "")
                if "brochure" in name:
                    sid = s.get("id")
                    break
            if sid is None and sessions:
                sid = sessions[0].get("id")
        if not check(sid is not None, f"found brochure session (sid={sid}) raw={sess}"):
            ctl.close()
            return 1

        take = ctl.cmd({"cmd": "take", "session": sid}, timeout=8.0)
        print(f"  take: {take}", flush=True)
        if not check(take.get("ok") is True, f"take session {sid}: {take}"):
            ctl.close()
            return 1

        def fire(name: str, payload: str) -> dict:
            return ctl.cmd({"cmd": "signal", "name": name, "payload": payload}, timeout=5.0)

        def vars_snapshot() -> dict:
            r = ctl.cmd({"cmd": "vars"}, timeout=5.0)
            if isinstance(r.get("vars"), dict):
                return r["vars"]
            return r

        def var_val(v: dict, key: str):
            if key in v:
                return v[key]
            # nested {name: {value: ...}}
            for k, val in v.items():
                if k == key or (isinstance(val, dict) and val.get("name") == key):
                    if isinstance(val, dict):
                        return val.get("value", val)
                    return val
            return None

        # --- pick tests ---
        print("\n=== pick (ComboBox) ===", flush=True)
        r = fire("pick", "0")
        time.sleep(0.2)
        v = vars_snapshot()
        title = var_val(v, "title")
        body = var_val(v, "body")
        pickv = var_val(v, "pick")
        print(f"  pick=0 → title={title!r} pick={pickv!r}", flush=True)
        check(title == "After the tour", f"pick 0 loads landing title (got {title!r})")
        check(pickv in ("0", 0, "0"), f"pick var echoes index 0 (got {pickv!r})")

        # pick by key
        r = fire("pick", "vision")
        time.sleep(0.2)
        v = vars_snapshot()
        title = var_val(v, "title")
        pickv = var_val(v, "pick")
        print(f"  pick=vision → title={title!r} pick={pickv!r}", flush=True)
        check(title == "Facade Vision", f"pick key vision loads title (got {title!r})")

        # out-of-range index
        r = fire("pick", "9999")
        time.sleep(0.2)
        v = vars_snapshot()
        title = var_val(v, "title")
        print(f"  pick=9999 → title={title!r}", flush=True)
        check(title == "After the tour", f"OOB index falls back to landing (got {title!r})")

        # unknown key
        r = fire("pick", "no-such-doc")
        time.sleep(0.2)
        v = vars_snapshot()
        title = var_val(v, "title")
        print(f"  pick=no-such-doc → title={title!r}", flush=True)
        check(title == "After the tour", f"unknown key falls back to landing (got {title!r})")

        # --- open tests ---
        print("\n=== open (FilePicker) ===", flush=True)
        # reset to known pick first
        fire("pick", "0")
        time.sleep(0.15)

        # 1. outside catalog .md
        fire("open", str(OUTSIDE_MD))
        time.sleep(0.25)
        v = vars_snapshot()
        title = var_val(v, "title")
        body = var_val(v, "body")
        pickv = var_val(v, "pick")
        print(f"  open outside.md → title={title!r} pick={pickv!r} body[:60]={str(body)[:60]!r}", flush=True)
        check(title == "Outside catalog doc", f"open outside .md loads its H1 (got {title!r})")
        check("Hello from outside" in str(body or ""), "open outside .md body contains text")
        check(pickv in ("0", 0), f"open does NOT move combo pick (still 0, got {pickv!r})")

        # 2. non-md file (filter is face-side only; signal still arrives)
        fire("open", str(NOTES_TXT))
        time.sleep(0.25)
        v = vars_snapshot()
        title = var_val(v, "title")
        body = var_val(v, "body")
        print(f"  open notes.txt → title={title!r} body[:60]={str(body)[:60]!r}", flush=True)
        check("notes" in str(title or "").lower() or title == "notes.txt",
              f"open .txt uses basename fallback title (got {title!r})")
        check("plain text" in str(body or ""), "open .txt body is file contents")

        # 3. missing file
        fire("open", str(MISSING))
        time.sleep(0.25)
        v = vars_snapshot()
        title = var_val(v, "title")
        body = var_val(v, "body")
        print(f"  open missing → title={title!r} body[:80]={str(body)[:80]!r}", flush=True)
        check("Could not read" in str(body or "") or "no_such_file" in str(title or ""),
              f"open missing file surfaces error (title={title!r} body[:60]={str(body)[:60]!r})")

        # 4. empty path — should no-op
        fire("pick", "0")
        time.sleep(0.15)
        v0 = vars_snapshot()
        t0 = var_val(v0, "title")
        fire("open", "")
        time.sleep(0.2)
        v = vars_snapshot()
        t1 = var_val(v, "title")
        print(f"  open '' → title {t0!r} → {t1!r}", flush=True)
        check(t0 == t1, f"open empty path is a no-op (got {t0!r} → {t1!r})")

        # 5. directory
        fire("open", str(DIR_PATH))
        time.sleep(0.25)
        v = vars_snapshot()
        title = var_val(v, "title")
        body = var_val(v, "body")
        print(f"  open dir → title={title!r} body[:80]={str(body)[:80]!r}", flush=True)
        check("Could not read" in str(body or "") or "Is a directory" in str(body or "") or title is not None,
              f"open directory does not crash (title={title!r})")
        # ideally error body
        if "Could not read" in str(body or ""):
            ok("open directory → Could not read error body")
        else:
            # note the behavior
            print(f"  NOTE: directory open body head: {str(body)[:120]!r}", flush=True)

        # 6. catalog file via open (not pick) — combo desync?
        vision = DOCS / "vision.md"
        fire("pick", "0")
        time.sleep(0.15)
        fire("open", str(vision))
        time.sleep(0.25)
        v = vars_snapshot()
        title = var_val(v, "title")
        pickv = var_val(v, "pick")
        print(f"  open vision.md → title={title!r} pick={pickv!r}", flush=True)
        check(title == "Facade Vision", f"open catalog file loads title (got {title!r})")
        check(pickv in ("0", 0), f"combo still on landing after open(vision) — desync? pick={pickv!r}")

        # 7. after open, pick still works
        fire("pick", "vision")
        time.sleep(0.2)
        v = vars_snapshot()
        title = var_val(v, "title")
        pickv = var_val(v, "pick")
        print(f"  pick vision after open → title={title!r} pick={pickv!r}", flush=True)
        check(title == "Facade Vision" and pickv not in (None, ""),
              f"pick after open restores combo+title (title={title!r} pick={pickv!r})")

        # brochure stdout lines (squiz.out)
        out = read_log(LOG / "squiz.out")
        opens = brochure_opens(out)
        print("\n=== brochure open log lines ===", flush=True)
        for line in opens:
            print(f"  {line}", flush=True)
        check(any(str(OUTSIDE_MD) in x for x in opens), "stdout logged open outside.md")
        check(any(str(NOTES_TXT) in x for x in opens), "stdout logged open notes.txt")

        ctl.close()
    finally:
        if squiz.poll() is None:
            squiz.terminate()
            try:
                squiz.wait(timeout=3)
            except subprocess.TimeoutExpired:
                squiz.kill()
                squiz.wait(timeout=2)

    print(f"\n=== RESULT: {g_pass} pass, {g_fail} fail ===", flush=True)
    return 0 if g_fail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
