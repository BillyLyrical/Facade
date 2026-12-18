#!/usr/bin/env python3
"""Facade demonstrator — a tour guide that demonstrates Facade.

The narrator window is a real bind session. Clicking Next advances a
beat: the window carries the pitch, the terminal carries the wire show
and page detail. The demonstrator never drives an app's UI — it only
starts processes and narrates. The human clicks.

Phase A (this slice): dual squiz, no daemon. The guide is the logic of
squiz #1 (narrator). Countdown is an independent squiz #2 the guide
may start/stop. There is no path from the guide to countdown's seat —
design rule #1 is structural.

Run via apps/demonstrator/run.sh.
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


FACADE_HOME = env("FACADE_HOME", os.path.join(REPO, "test", "demonstrator", "tmp"))
FACE_BIN = env("DEMO_FACE", os.path.join(REPO, "faces", "veneer", "veneer"))
SQUIZ = env("DEMO_SQUIZ", os.path.join(REPO, "facade", "src", "squiz", "squiz"))
COUNTDOWN = env("DEMO_COUNTDOWN", os.path.join(REPO, "apps", "countdown", "countdown"))
COUNTDOWN_BP = env(
    "DEMO_COUNTDOWN_BP", os.path.join(REPO, "apps", "countdown", "countdown.face")
)
TOUR_FACE = os.path.join(os.path.dirname(__file__), "demonstrator.face")


# ── terminal narration (the wire show) ──────────────────────────

def term(line=""):
    print(line, flush=True)


def show_json(prefix, obj):
    term(f"  {prefix} {json.dumps(obj, separators=(',', ':'))}")


# ── pure: blueprint walk ─────────────────────────────────────────

def walk_blueprint(text):
    """Split a .face body into the four things a reader should notice.

    Returns (tree, var, onclick, key) lists of stripped lines.
    """
    tree, var, onclick, key = [], [], [], []
    for raw in text.splitlines():
        s = raw.strip()
        if not s:
            continue
        if s.endswith("[") or s in ("]", "][]"):
            tree.append(s)
        elif s.startswith("Var[") or "Var[" in s:
            var.append(s)
        elif s.startswith("onclick(") or "onclick(" in s:
            onclick.append(s)
        elif s.startswith("@"):
            key.append(s)
        else:
            tree.append(s)
    return tree, var, onclick, key


# ── process adapter: countdown lives in its own squiz ────────────

class Countdown:
    """Star app under a second squiz. Start/stop only — never its UI."""

    def __init__(self):
        self.p = None
        self.log_path = os.path.join(FACADE_HOME, "log", "squiz-countdown.log")

    def ensure(self):
        if self.p is not None and self.p.poll() is None:
            return
        os.makedirs(os.path.dirname(self.log_path), exist_ok=True)
        argv = [
            SQUIZ,
            "-f", FACE_BIN,
            "-b", COUNTDOWN_BP,
            "-l", COUNTDOWN,
            "--", "--blueprint", COUNTDOWN_BP,
        ]
        term(f"$ {' '.join(argv)}")
        log = open(self.log_path, "ab")
        self.p = subprocess.Popen(
            argv,
            stdout=log,
            stderr=subprocess.STDOUT,
            env={**os.environ, "FACADE_HOME": FACADE_HOME},
        )
        term(f"  countdown is up (its own squiz, wire in {self.log_path})")
        term("  Start / Stop / Reset / Toggle View are yours — this guide will not click.")

    def stop(self):
        if self.p is None or self.p.poll() is not None:
            return
        self.p.terminate()
        try:
            self.p.wait(timeout=3)
        except subprocess.TimeoutExpired:
            self.p.kill()
            self.p.wait(timeout=3)
        term("  countdown stopped")


# ── beats (Phase A: 1–5) ─────────────────────────────────────────
# Each beat: (title, window narration, terminal detail).
# Detail may spawn processes and print; it never touches another seat.

class Ctx:
    def __init__(self):
        self.countdown = Countdown()


def beat_intro(ctx):
    term("X11 and VNC ship pixels. Facade ships structure.")
    term("")
    term("  structure is a file → agents author it → it outlives the skin")
    term("  → it crosses machines → agents drive seats, not pixels.")
    term("")
    term("This window is that idea eating its own cooking.")


def beat_read_blueprint(ctx):
    with open(COUNTDOWN_BP) as f:
        src = f.read()
    term("The countdown UI is this text file:")
    term("")
    for line in src.rstrip().splitlines():
        term(f"    {line}")
    term("")
    tree, var, onclick, key = walk_blueprint(src)
    term("Four things in there:")
    term("")
    term(f"  tree     {tree[0] if tree else '(none)'}")
    term(f"  var      {var[0] if var else '(none)'}")
    term(f"  onclick  {onclick[0] if onclick else '(none)'}")
    term(f"  @keys    {key[0] if key else '(none)'}")
    term("")
    term("No GUI builder. No layout code. A parser and a renderer.")


def beat_drive(ctx):
    ctx.countdown.ensure()
    term("")
    term("That window is the same file you just read.")
    term("Click Start, Stop, Reset — we are not touching it.")


def beat_toggle(ctx):
    ctx.countdown.ensure()
    term("")
    term("Click Toggle View: one window becomes two.")
    term("The count never stops. The app declared a new shape — it did not rebuild a UI.")


def beat_strings(ctx):
    term("That Translate[@key] block you just read is the i18n preview.")
    term("Labels are data. The tree stays. A language pack is another file.")
    term("")
    term("  @start(\"Start\")  →  @start(\"Iniciar\")  —  no code change.")


def beat_close(ctx):
    term("")
    term("    X11/VNC ship pixels. Facade ships structure.")
    term("    Phase A proved it with no daemon: two one-shot squiz processes.")
    term("")
    term("    You already did the hands-on part:")
    term("      Start / Stop / Reset / Toggle View — same file, no rebuild.")
    term("")
    term("    Quit when ready. Countdown stays until then.")


BEATS = [
    ("Pixels vs structure",
     "X11 ships pixels. Facade ships structure. Next walks the claim.",
     beat_intro),
    ("The UI is a file",
     "countdown.face is the whole UI. The terminal has the text.",
     beat_read_blueprint),
    ("Drive it — your hands",
     "Start / Stop / Reset are yours. We only started the process.",
     beat_drive),
    ("One file, two windows",
     "Toggle View swaps 1↔2 while it counts. The app declared a new shape.",
     beat_toggle),
    ("Strings are data",
     "The @keys you just read are translation slots. Labels change; code doesn't.",
     beat_strings),
    ("Phase A: no daemon",
     "Structure in, structure out. Quit when you have seen enough.",
     beat_close),
]


# ── narrator app ────────────────────────────────────────────────

class Tour:
    def __init__(self):
        uri = os.environ.get("FACADE_BROKER_URI") or os.environ.get("FACADE_BIND_URI")
        if not uri:
            term("ERROR: FACADE_BROKER_URI is not set (run via apps/demonstrator/run.sh)")
            raise SystemExit(1)
        self.uri = uri
        self.bind = Bind(uri)
        self.ctx = Ctx()
        self.scene = 0
        self.busy = False
        self.running = True
        self.bind.on_signal("next", self.on_next)
        self.bind.on_signal("quit", self.on_quit)

    def say(self, scene_no, narration):
        self.bind.send_var_string("scene", scene_no)
        self.bind.send_var_string("narration", narration)

    def run_scene(self, i):
        title, narration, detail = BEATS[i]
        self.say(f"Scene {i + 1}/{len(BEATS)} · {title}", narration)
        term("")
        term(f"── Scene {i + 1}/{len(BEATS)} · {title} ──")
        detail(self.ctx)
        term("")

    def on_next(self, surface_id, name, val):
        if self.busy:
            return
        self.busy = True
        try:
            if self.scene < len(BEATS):
                self.run_scene(self.scene)
                self.scene += 1
            if self.scene >= len(BEATS):
                self.say("The End", "That is the whole story. Quit when ready.")
            else:
                self.say(f"Scene {self.scene + 1}/{len(BEATS)} next",
                         "Click Next for the next scene.")
        finally:
            self.busy = False

    def on_quit(self, surface_id, name, val):
        # Flag only: exceptions inside the C-extension callback get
        # swallowed by the trampoline. The main loop sees the flag.
        self.running = False

    def main(self):
        self.bind.hello("demonstrator")
        self.bind.register(open(TOUR_FACE).read())
        for _ in range(50):
            self.bind.poll(200)
            if self.bind.surface_id:
                break
        if not self.bind.surface_id:
            term("ERROR: no surface — see apps/demonstrator/run.sh")
            return 1
        self.say("Welcome", "Click Next to start the tour.")
        term(f"Facade tour — bound to {self.uri}")
        term("Click Next in the tour window.")
        try:
            while self.running:
                self.bind.poll(200)
        except KeyboardInterrupt:
            pass
        finally:
            self.ctx.countdown.stop()
            self.bind.disconnect()
        return 0


if __name__ == "__main__":
    sys.exit(Tour().main())
