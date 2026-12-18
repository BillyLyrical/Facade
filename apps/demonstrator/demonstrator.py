#!/usr/bin/env python3
"""Facade demonstrator — a tour guide that demonstrates Facade.

The narrator window is a real bind session. Clicking Next advances a
scene: the window narrates the pitch while the user drives the apps
on screen. The demonstrator never drives an app's UI itself — it only
starts processes and narrates. JSON traffic is echoed to the terminal.

Run via apps/demonstrator/run.sh (sandbox facaded + faces DB), or
directly against a live facaded with FACADE_HOME set.

NOTE: the scene list below is first-draft scaffolding (acme/ctl
agent scenes) — to be rewritten to the countdown + visage + CSS
run-of-show in plan.md.
"""

import json
import os
import subprocess
import sys

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(REPO, "bindings", "python"))
from facade import Bind  # noqa: E402


# ── environment ─────────────────────────────────────────────────

def env(name, default):
    return os.environ.get(name, default)


HOME = env("FACADE_HOME", os.path.join(REPO, "test", "tour", "tmp"))
BIND_URI = env("FACADE_BIND_URI", f"unix://{HOME}/bind.sock")
FACE_URI = env("FACADE_FACE_URI", f"unix://{HOME}/face.sock")
ACME = env("FACADE_ACME", os.path.join(REPO, "apps", "facade-acme", "facade-acme"))
CTL = env("FACADE_CTL", os.path.join(REPO, "faces", "facade-ctl", "facade-ctl"))
TOUR_FACE = os.path.join(os.path.dirname(__file__), "demonstrator.face")


# ── terminal narration (the wire show) ──────────────────────────

def term(line=""):
    print(line, flush=True)


def show_json(prefix, obj):
    term(f"  {prefix} {json.dumps(obj, separators=(',', ':'))}")


# ── tool adapters: one JSON object per line, one reply per line ──

def ctl_lines(lines, timeout=20):
    """One-shot facade-ctl: send JSON lines, echo every reply, return them."""
    argv = [CTL, "--facaded-socket", FACE_URI]
    term(f"$ {' '.join(os.path.basename(a) for a in argv)}")
    for ln in lines:
        show_json("→", ln)
    p = subprocess.run(argv, input="".join(json.dumps(ln) + "\n" for ln in lines),
                       capture_output=True, text=True, timeout=timeout,
                       env={**os.environ, "FACADE_HOME": HOME})
    replies = []
    for out in p.stdout.splitlines():
        try:
            replies.append(json.loads(out))
        except ValueError:
            term(f"  | {out}")
    for rep in replies:
        show_json("←", rep)
    return replies


class Acme:
    """Long-lived facade-acme child: the app seat for the demo UI."""

    def __init__(self, name="tour-demo"):
        argv = [ACME, "--facaded-socket", BIND_URI, "--name", name]
        term(f"$ {' '.join(os.path.basename(a) for a in argv)}")
        self.p = subprocess.Popen(
            argv, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            text=True, bufsize=1, env={**os.environ, "FACADE_HOME": HOME})
        self.ready = self._read()

    def _read(self):
        line = self.p.stdout.readline()
        try:
            rep = json.loads(line)
        except ValueError:
            rep = {"ok": False, "err": line.strip()}
        show_json("←", rep)
        return rep

    def send(self, cmd):
        show_json("→", cmd)
        self.p.stdin.write(json.dumps(cmd) + "\n")
        self.p.stdin.flush()
        return self._read()

    def close(self):
        if self.p.poll() is None:
            try:
                self.send({"cmd": "quit"})
            except OSError:
                pass
            self.p.wait(timeout=5)


# ── scenes ──────────────────────────────────────────────────────
# Each scene: (title, narration shown in window, detail fn).
# detail fn prints the wire show and runs the scene's actions.

class Ctx:
    def __init__(self, bind):
        self.bind = bind
        self.acme = None
        self.session_ids_before = set()


def scene_structure(ctx):
    src = open(TOUR_FACE).read()
    term("This window is this text file:")
    term("")
    for line in src.rstrip().splitlines():
        term(f"    {line}")
    term("")
    term("No GUI builder. No layout code. A parser and a renderer.")


def scene_session(ctx):
    reps = ctl_lines([{"cmd": "sessions"}])
    for rep in reps:
        for s in rep.get("sessions", []):
            ctx.session_ids_before.add(s.get("id"))
    term("The broker turned that file into a live session — seat, state, face.")


def scene_author(ctx):
    term("An agent is about to author a window over stdin JSON.")
    ctx.acme = Acme()
    bp = os.path.join(os.path.dirname(__file__), "demo_a.face")
    ctx.acme.send({"cmd": "load", "path": bp})
    ctx.acme.send({"cmd": "wait", "ms": 8000, "until": "surface"})
    ctx.acme.send({"cmd": "set", "var": "msg", "value": "hello from an agent"})
    term("The agent set a var; the label updated. No rebuild, no GUI code.")


def scene_swap(ctx):
    term("Same session — different blueprint.")
    bp = os.path.join(os.path.dirname(__file__), "demo_b.face")
    ctx.acme.send({"cmd": "reload", "path": bp})
    ctx.acme.send({"cmd": "wait", "ms": 8000, "until": "surface"})
    ctx.acme.send({"cmd": "set", "var": "msg", "value": "the UI changed"})
    term("The app logic kept running. Only the declared UI changed.")


def scene_drive(ctx):
    term("Finding the agent's session, then taking its seat...")
    reps = ctl_lines([{"cmd": "sessions"}])
    sid = None
    for rep in reps:
        for s in rep.get("sessions", []):
            if s.get("id") not in ctx.session_ids_before:
                sid = s.get("id")
    if sid is None:
        term("  (no new session found — skipping the drive)")
        return
    term(f"Taking session {sid} — the demo window hides while the agent holds the seat.")
    ctl_lines([
        {"cmd": "take", "session": sid},
        {"cmd": "tree"},
        {"cmd": "set", "var": "msg", "value": "driven by facade-ctl"},
        {"cmd": "signal", "name": "poke"},
        {"cmd": "wait", "ms": 300},
        {"cmd": "release"},
    ])
    term("Released: the previous face came back with the state the agent left behind.")


def scene_close(ctx):
    term("")
    term("    X11/VNC ship pixels. Facade ships structure.")
    term("    acme authors apps; ctl drives them — by name, not by coordinates.")
    term("")
    term("    Your turn (same sandbox is still running):")
    term(f"      {ACME} --facaded-socket {BIND_URI}")
    term(f"      {CTL} --facaded-socket {FACE_URI} sessions")
    term("")


SCENES = [
    ("Structure is data",
     "This window is a text file. No GUI builder, no layout code.",
     scene_structure),
    ("That file became a session",
     "The broker gave it a seat, a state machine, and a face.",
     scene_session),
    ("An agent authored that window",
     "facade-acme loaded a blueprint over JSON lines. Click Next.",
     scene_author),
    ("Same session, new UI",
     "The agent reloaded a different blueprint. Nothing rebuilt.",
     scene_swap),
    ("An agent drove the UI",
     "facade-ctl took the seat, set vars, fired a signal, released.",
     scene_drive),
    ("Structure in, structure out",
     "Agents welcome. Quit when you have seen enough.",
     scene_close),
]


# ── narrator app ────────────────────────────────────────────────

class Tour:
    def __init__(self):
        self.bind = Bind(BIND_URI)
        self.ctx = Ctx(self.bind)
        self.scene = 0
        self.busy = False
        self.running = True
        self.bind.on_signal("next", self.on_next)
        self.bind.on_signal("quit", self.on_quit)

    def say(self, scene_no, narration):
        self.bind.send_var_string("scene", scene_no)
        self.bind.send_var_string("narration", narration)

    def run_scene(self, i):
        title, narration, detail = SCENES[i]
        self.say(f"Scene {i + 1}/{len(SCENES)} · {title}", narration)
        term("")
        term(f"── Scene {i + 1}/{len(SCENES)} · {title} ──")
        detail(self.ctx)
        term("")

    def on_next(self, surface_id, name, val):
        if self.busy:
            return
        self.busy = True
        try:
            if self.scene < len(SCENES):
                self.run_scene(self.scene)
                self.scene += 1
            if self.scene >= len(SCENES):
                self.say("The End", "That is the whole story. Quit when ready.")
            else:
                self.say(f"Scene {self.scene + 1}/{len(SCENES)} next",
                         "Click Next for the next scene.")
        finally:
            self.busy = False

    def on_quit(self, surface_id, name, val):
        # Flag only: exceptions raised inside the C-extension callback
        # get swallowed by the trampoline. The main loop sees the flag.
        self.running = False

    def main(self):
        self.bind.hello("tour")
        self.bind.register(open(TOUR_FACE).read())
        for _ in range(50):
            self.bind.poll(200)
            if self.bind.surface_id:
                break
        if not self.bind.surface_id:
            term("ERROR: no surface — is facaded running? (see apps/demonstrator/run.sh)")
            return 1
        self.say("Welcome", "Click Next to start the tour.")
        term("Facade tour — click Next in the tour window.")
        try:
            while self.running:
                self.bind.poll(200)
        except KeyboardInterrupt:
            pass
        finally:
            if self.ctx.acme:
                self.ctx.acme.close()
            self.bind.disconnect()
        return 0


if __name__ == "__main__":
    sys.exit(Tour().main())
