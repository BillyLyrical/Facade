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
import shutil
import signal
import subprocess
import sys
import time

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


# ── skins: mtime hot-reload (no seat, no daemon) ─────────────────

DEFAULT_SKINS = [
    os.path.join(REPO, "faces", "veneer", n)
    for n in (
        "gtk-aqua.css",
        "gtk-bakelite.css",
        "gtk-blacklight.css",
        "gtk-neuromance.css",
    )
]


def write_skin(live_css, src, stamp):
    """Copy skin bytes and force a strictly increasing mtime.

    surface_style_watch compares st_mtime in whole seconds and skips
    unless strictly newer — a same-second rewrite is invisible. Stamp
    with an explicit increasing integer so the beat never drops a skin.
    """
    os.makedirs(os.path.dirname(live_css), exist_ok=True)
    shutil.copyfile(src, live_css)
    os.utime(live_css, (stamp, stamp))


class SkinFlicker:
    """Cycle CSS skins on a live stylesheet file.

    start() begins the loop; tick() advances on the interval; stop()
    freezes whatever skin is currently on disk — the window keeps it.
    This never touches an app seat: it only rewrites a file the broker
    is already watching.
    """

    def __init__(self, live_css, skins=None, interval=2.0):
        self.live_css = live_css
        self.skins = list(skins) if skins else list(DEFAULT_SKINS)
        self.interval = interval
        self.active = False
        self.i = 0
        self.next_at = 0.0
        self.t0 = 0

    def start(self):
        for path in self.skins:
            if not os.path.isfile(path):
                term(f"  ERROR: missing skin {path}")
                return
        self.t0 = int(time.time())
        self.i = 1
        write_skin(self.live_css, self.skins[0], self.t0)
        self.next_at = time.time() + self.interval
        self.active = True
        term(f"  skin flick: {self.interval:g}s each, loops until Next")
        for path in self.skins:
            term(f"    {os.path.basename(path)}")
        term(f"  live stylesheet: {self.live_css}")

    def stop(self):
        if not self.active:
            return
        self.active = False
        last = self.skins[(self.i - 1) % len(self.skins)]
        term(f"  skin flick: stopped — window stays on {os.path.basename(last)}")

    def tick(self, now=None):
        if not self.active:
            return
        if now is None:
            now = time.time()
        if now < self.next_at:
            return
        skin = self.skins[self.i % len(self.skins)]
        write_skin(self.live_css, skin, self.t0 + 1 + self.i)
        term(f"  [{time.strftime('%H:%M:%S')}] {os.path.basename(skin)}")
        self.i += 1
        self.next_at = now + self.interval


# ── process adapter: countdown lives in its own squiz ────────────

class Countdown:
    """Star app under a second squiz. Start/stop only — never its UI."""

    def __init__(self, live_css):
        self.p = None
        self.live_css = live_css
        self.log_path = os.path.join(FACADE_HOME, "log", "squiz-countdown.log")

    def ensure(self):
        if self.p is not None and self.p.poll() is None:
            return
        os.makedirs(os.path.dirname(self.log_path), exist_ok=True)
        # Seed a stylesheet so -s is live from the first surface emit
        # (mtime watch is armed even before the skin beat starts).
        if not os.path.isfile(self.live_css):
            write_skin(self.live_css, DEFAULT_SKINS[0], int(time.time()))
        argv = [
            SQUIZ,
            "-f", FACE_BIN,
            "-b", COUNTDOWN_BP,
            "-l", COUNTDOWN,
            "-s", self.live_css,
            "--", "--blueprint", COUNTDOWN_BP,
        ]
        term(f"$ {' '.join(argv)}")
        log = open(self.log_path, "ab")
        # Own session: XFCE force-quit on a hung demo window cannot eat
        # the launcher (or whatever else is in our process group).
        self.p = subprocess.Popen(
            argv,
            stdout=log,
            stderr=subprocess.STDOUT,
            env={**os.environ, "FACADE_HOME": FACADE_HOME},
            start_new_session=True,
        )
        term(f"  countdown is up (its own squiz, wire in {self.log_path})")
        term("  Start / Stop / Reset / Toggle View are yours — this guide will not click.")

    def stop(self):
        if self.p is None or self.p.poll() is not None:
            return
        try:
            os.killpg(self.p.pid, signal.SIGTERM)
        except (ProcessLookupError, PermissionError):
            self.p.terminate()
        try:
            self.p.wait(timeout=3)
        except subprocess.TimeoutExpired:
            try:
                os.killpg(self.p.pid, signal.SIGKILL)
            except (ProcessLookupError, PermissionError):
                self.p.kill()
            self.p.wait(timeout=3)
        term("  countdown stopped")


# ── beats (Phase A: 1–5) ─────────────────────────────────────────
# Each beat: (title, window narration, terminal detail).
# Detail may spawn processes and print; it never touches another seat.

class Ctx:
    def __init__(self):
        self.live_css = os.path.join(FACADE_HOME, "live.css")
        self.skins = SkinFlicker(self.live_css)
        self.countdown = Countdown(self.live_css)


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


def beat_skin(ctx):
    ctx.countdown.ensure()
    term("")
    term("Same tree, four skins. Structure is the contract; colour is the face.")
    term("The broker watches the stylesheet mtime and pushes CMD_CONFIG.")
    term("veneer swaps its GtkCssProvider live. flint would ignore this file —")
    term("skin is face policy, not structure.")
    term("")
    ctx.skins.start()


def beat_close(ctx):
    term("")
    term("    X11/VNC ship pixels. Facade ships structure.")
    term("    Phase A proved it with no daemon: two one-shot squiz processes.")
    term("")
    term("    You already did the hands-on part:")
    term("      Start / Stop / Reset / Toggle View — same file, no rebuild.")
    term("      Skin flick — same tree, live recolor, last skin stays.")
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
    ("Skin is face policy",
     "Four skins, one tree. Next stops the flick — the window keeps the last one.",
     beat_skin),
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
        # Entering a new beat ends the previous one. For the skin beat
        # that means: stop cycling, leave the last CSS on the window.
        self.ctx.skins.stop()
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
                self.ctx.skins.tick()
                self.bind.poll(200)
        except KeyboardInterrupt:
            pass
        finally:
            self.ctx.skins.stop()
            self.ctx.countdown.stop()
            self.bind.disconnect()
        return 0


if __name__ == "__main__":
    sys.exit(Tour().main())
