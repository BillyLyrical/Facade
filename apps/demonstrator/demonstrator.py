#!/usr/bin/env python3
"""Facade demonstrator — a tour guide that demonstrates Facade.

The narrator window is a real bind session. Clicking Next advances a
beat: the window demonstrates, the terminal logs the underneath. The
guide starts processes and narrates — it never drives an app's UI.

Script of record: apps/demonstrator/script.md. When they disagree,
the script wins and this file follows.

Stage A (squiz): A1–A9.
Stage B (facaded): B1–B4, then C stubs. A9 re-execs this file with
DEMO_STAGE=B after starting sandbox facaded.

Run via apps/demonstrator/run.sh.
"""

import json
import os
import shutil
import signal
import sqlite3
import subprocess
import sys
import time

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(REPO, "bindings", "python"))
from facade import Bind  # noqa: E402


def env(name, default):
    return os.environ.get(name, default)

FACADE_HOME = env("FACADE_HOME", os.path.join(REPO, "test", "demonstrator", "tmp"))
FACE_BIN = env("DEMO_FACE", os.path.join(REPO, "faces", "veneer", "veneer"))
SQUIZ = env("DEMO_SQUIZ", os.path.join(REPO, "facade", "src", "squiz", "squiz"))
FACADED = env("DEMO_FACADED", os.path.join(REPO, "facade", "src", "broker", "facaded"))
COUNTDOWN = env("DEMO_COUNTDOWN", os.path.join(REPO, "apps", "countdown", "countdown"))
COUNTDOWN_BP = env(
    "DEMO_COUNTDOWN_BP", os.path.join(REPO, "apps", "countdown", "countdown.face")
)
VISAGE = env("DEMO_VISAGE", os.path.join(REPO, "apps", "visage", "visage"))
BROCHURE = env("DEMO_BROCHURE", os.path.join(REPO, "apps", "brochure", "brochure"))
BROCHURE_BP = env(
    "DEMO_BROCHURE_BP", os.path.join(REPO, "apps", "brochure", "brochure.face")
)
BROCHURE_DOCS = os.path.join(REPO, "facade", "doc")
VISION_MD = os.path.join(BROCHURE_DOCS, "vision.md")
# Not under facade/doc — brochure takes it as --landing (key "landing").
AI_SETUP_MD = os.path.join(REPO, "apps", "demonstrator", "ai-setup-network-demo.md")
TOUR_FACE = os.path.join(os.path.dirname(__file__), "demonstrator.face")
# Corpus packs at {REPO}/i18n/. Stage B stages one into
# {FACADE_HOME}/apps/demonstrator/i18n/ and imports it into the broker DB.
I18N_DIR = os.path.join(REPO, "i18n")
LIVE_CSS = os.path.join(FACADE_HOME, "live.css")
STAGE = env("DEMO_STAGE", "A")

# The guide is spawned by squiz and has died silently before (no traceback
# in tour.out). Pin every failure to a file: C-level stderr, faulthandler
# (SIGSEGV/SIGABRT), and uncaught Python exceptions all land here.
CRASH_LOG = os.path.join(FACADE_HOME, "log", "guide-crash.log")


def install_crash_log():
    import faulthandler
    import traceback
    os.makedirs(os.path.dirname(CRASH_LOG), exist_ok=True)
    f = open(CRASH_LOG, "a", buffering=1)
    os.dup2(f.fileno(), 2)          # C-level stderr → crash log
    faulthandler.enable(file=f)     # segv / abort / stack overflow
    sys.stderr = f

    def hook(exc_type, exc, tb):
        # Both: the crash file survives, tour.out stays readable.
        tb_txt = "".join(traceback.format_exception(exc_type, exc, tb))
        f.write(tb_txt)
        f.write(f"\n=== guide exit (stage {STAGE}) at "
                f"{time.strftime('%H:%M:%S')} ===\n")
        sys.stdout.write(tb_txt)
        sys.stdout.flush()

    sys.excepthook = hook
    return f


install_crash_log()

# Peer demo (Phase C). One box, two brokers. Human starts B — never the guide.
PEER_PSK = "demo-tour-psk"
PEER_PORT = 4433

# Fancy skins only — opening skin is gtk-bluepencil (run.sh seeds live.css);
# A6 flick is the dull→technicolor reveal, so never lead with bluepencil here.
SKINS = [
    os.path.join(REPO, "faces", "veneer", "styles", n)
    for n in (
        "gtk-aqua.css",
        "gtk-bakelite.css",
        "gtk-blacklight.css",
        "gtk-neuromance.css",
    )
]


def term(line=""):
    print(line, flush=True)


def show_json(prefix, obj):
    term(f"  {prefix} {json.dumps(obj, separators=(',', ':'))}")


def capture_surface_to(bind, sid, path):
    """Toolkit surface grab (never X11 root). Saves the PNG the face sends."""
    got = {}

    def on_cap(surface_id, png):
        got["png"] = png
        term(f"  capture: surface {surface_id} {len(png) if png else 0} bytes")

    bind.on_capture(on_cap)
    bind.capture_surface(sid)
    for _ in range(30):
        bind.poll(50)
        if "png" in got:
            break
    png = got.get("png")
    if not png:
        term("  capture: no image")
        return None
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(png)
    term(f"  capture: wrote {path}")
    return path


def safe_var(tour, name, val):
    """Send a string var, or defer it until a surface exists.

    Tricky: this runs inside signal callbacks (on_next → run_scene →
    say), and bind.poll from a callback is fatal (FACADE_BIND_ERR_
    REENTRANT). bind.reload() also leaves a no-surface gap where
    send_var_string raises 'connection failed'. So: never poll here —
    send if a surface is up, else queue and let the main loop drain.
    """
    tour._last_vars[name] = val
    if tour.bind.surface_id:
        try:
            tour.bind.send_var_string(name, val)
            return True
        except Exception as e:
            term(f"  WARN: var {name!r}: {e}")
            return False
    tour._var_queue.append((name, val))
    return False


# ── skins: mtime hot-reload on this window ───────────────────────

def write_skin(live_css, src, stamp):
    """Copy skin bytes and force a strictly increasing mtime.

    surface_style_watch compares st_mtime in whole seconds and skips
    unless strictly newer. Stamp with an explicit increasing integer.
    """
    os.makedirs(os.path.dirname(live_css), exist_ok=True)
    shutil.copyfile(src, live_css)
    os.utime(live_css, (stamp, stamp))


class SkinFlicker:
    """Cycle CSS skins. stop() freezes the last one — no revert."""

    def __init__(self, live_css, skins=None, interval=2.0):
        self.live_css = live_css
        self.skins = list(skins) if skins else list(SKINS)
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


# ── i18n packs ───────────────────────────────────────────────────

LANGS = [
    ("en", "English", "Start"),
    ("fr", "French", "Début"),
    ("ru", "Russian", "Начало"),
    ("en-DisneyVillain", "Disney Villain", "My reign!"),
]


def apply_lang(tour, code):
    """Flip language — Stage B only, and only on Countdown.

    The narrator never flips: CMD_SET_LANGUAGE re-emits via REPLACE and
    the window rebuilds (see facade/doc/i18n.md). That rebuild is worth
    watching on an app window and fatal on the tour window — it eats the
    narration. Countdown is the demo target; its words come from two
    writers (packs for @start/@reset, its own Translate[] for the rest)
    and one resolver.

    Stage the corpus pack under blueprint_dir, import into the broker
    DB, then CMD_SET_LANGUAGE. There is no i18n under squiz.
    """
    src = os.path.join(I18N_DIR, f"{code}.i18n")
    if not os.path.isfile(src):
        term(f"  ERROR: missing pack {src}")
        return
    if STAGE != "B":
        term("  (i18n is a facaded/broker-DB beat — skipped in stage A)")
        return
    # Facaded lookup is broker DB. Packs live under blueprint_dir:
    #   {FACADE_HOME}/apps/countdown/i18n/{lang}.i18n
    app_i18n = os.path.join(FACADE_HOME, "apps", "countdown", "i18n")
    os.makedirs(app_i18n, exist_ok=True)
    shutil.copyfile(src, os.path.join(app_i18n, f"{code}.i18n"))
    try:
        tour.bind.cmd_import_i18n("countdown")
        # pref key is app name (bp_pref_get: name → hashed identity → face)
        tour.bind.cmd_set_language("countdown", code)
        term(f"  CMD_IMPORT_I18N + CMD_SET_LANGUAGE(countdown, {code!r})"
             "  [broker re-emits]")
    except Exception as e:
        term(f"  WARN: i18n flip failed: {e}")
        return
    # Arm the pacing gate: Next is ignored (and the walk holds) until
    # both acks land + the face settle window passes (issue 10).
    tour.flip_begin()
    # CMD_SET_LANGUAGE re-emits (REPLACE). Do not wait/poll here
    # (callback) — the main loop repaints once the replacement
    # surface is up. This is Countdown's window, not ours, so the
    # narrator text stays put.
    tour._pending_repaint = True


# ── process adapter: countdown (stage B) ─────────────────────────

class Countdown:
    """Star app. Start/stop only — never its UI."""

    def __init__(self):
        self.p = None
        self.log_path = os.path.join(FACADE_HOME, "log", "squiz-countdown.log")

    def ensure(self):
        if self.p is not None and self.p.poll() is None:
            return
        os.makedirs(os.path.dirname(self.log_path), exist_ok=True)
        os.makedirs(os.path.join(FACADE_HOME, "apps", "countdown"), exist_ok=True)
        shutil.copyfile(COUNTDOWN_BP,
                        os.path.join(FACADE_HOME, "apps", "countdown",
                                     os.path.basename(COUNTDOWN_BP)))
        uri = os.environ.get("FACADE_BROKER_URI", "")
        if STAGE == "B":
            argv = [COUNTDOWN, "--blueprint", COUNTDOWN_BP]
            envp = {**os.environ, "FACADE_HOME": FACADE_HOME}
        else:
            argv = [SQUIZ, "-f", FACE_BIN, "-b", COUNTDOWN_BP, "-l", COUNTDOWN,
                    "--", "--blueprint", COUNTDOWN_BP]
            envp = {**os.environ, "FACADE_HOME": FACADE_HOME}
        term(f"$ {' '.join(argv)}")
        if uri:
            term(f"  FACADE_BROKER_URI={uri}")
        log = open(self.log_path, "ab")
        self.p = subprocess.Popen(
            argv, stdout=log, stderr=subprocess.STDOUT,
            env=envp, start_new_session=True,
        )
        term("  countdown is up. Start / Stop / Reset / Toggle are yours.")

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


class Visage:
    def __init__(self):
        self.p = None

    def ensure(self):
        if self.p is not None and self.p.poll() is None:
            return
        # visage defaults to $FACADE_HOME/sock/facaded.sock. The sandbox
        # facaded listens on bind.sock — pass the URI or it dies on connect.
        uri = os.environ.get("FACADE_BROKER_URI") or facaded_paths()["bind"]
        argv = [VISAGE, "--facaded-socket", uri]
        term(f"$ {' '.join(argv)}")
        log = open(os.path.join(FACADE_HOME, "log", "visage.log"), "ab")
        self.p = subprocess.Popen(
            argv,
            stdout=log, stderr=subprocess.STDOUT,
            env={**os.environ, "FACADE_HOME": FACADE_HOME},
            start_new_session=True,
        )
        term("  visage is up. Pick an app + a face → Try.")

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
            self.p.kill()
            self.p.wait(timeout=3)


class Brochure:
    """Companion reader — one squiz instance per landing doc.

    Stage A page 2 opens vision.md; the network beat opens a *second*
    instance on ai-setup-network-demo.md (guide starts processes only —
    never drives brochure UI; human picks docs — design rule #1).
    start_new_session + per-tag pidfile so instances survive the A9
    rebirth (new guide process, same FACADE_HOME).
    """

    def __init__(self):
        # tag → {"p": Popen|None, "pid_path": str, "log_path": str}
        self.instances = {}

    def _paths(self, tag):
        return (
            os.path.join(FACADE_HOME, f"brochure-{tag}.pid"),
            os.path.join(FACADE_HOME, "log", f"squiz-brochure-{tag}.log"),
        )

    def ensure(self, tag="vision", landing=VISION_MD):
        inst = self.instances.get(tag)
        if inst and inst["p"] is not None and inst["p"].poll() is None:
            return
        pid_path, log_path = self._paths(tag)
        if self._pid_alive(pid_path):
            term(f"  brochure[{tag}] already up (pidfile)")
            self.instances.setdefault(tag, {
                "p": None, "pid_path": pid_path, "log_path": log_path,
            })
            return
        if not (os.path.isfile(BROCHURE) and os.access(BROCHURE, os.X_OK)):
            term(f"  ERROR: missing binary: {BROCHURE} (make -C apps/brochure)")
            return
        if not os.path.isfile(landing):
            term(f"  ERROR: missing landing doc: {landing}")
            return
        os.makedirs(os.path.dirname(log_path), exist_ok=True)
        argv = [
            SQUIZ, "-f", FACE_BIN,
            "-b", BROCHURE_BP,
            "-l", BROCHURE,
            "--",
            "--docs", BROCHURE_DOCS,
            "--landing", landing,
        ]
        term(f"$ {' '.join(argv)}")
        log = open(log_path, "ab")
        p = subprocess.Popen(
            argv, stdout=log, stderr=subprocess.STDOUT,
            env={**os.environ, "FACADE_HOME": FACADE_HOME},
            start_new_session=True,
        )
        self.instances[tag] = {
            "p": p, "pid_path": pid_path, "log_path": log_path,
        }
        try:
            with open(pid_path, "w") as f:
                f.write(str(p.pid))
        except OSError as e:
            term(f"  WARN: brochure[{tag}] pidfile: {e}")
        term(f"  brochure[{tag}] is up — {os.path.basename(landing)} "
             "(stays for the tour)")

    @staticmethod
    def _pid_alive(pid_path):
        try:
            with open(pid_path) as f:
                pid = int(f.read().strip())
        except (OSError, ValueError):
            return False
        try:
            os.kill(pid, 0)
            return True
        except (ProcessLookupError, PermissionError):
            return False

    def stop(self):
        # Union of live handles and leftover pidfiles (A9 handoff).
        tags = set(self.instances)
        try:
            for name in os.listdir(FACADE_HOME):
                if name.startswith("brochure-") and name.endswith(".pid"):
                    tags.add(name[len("brochure-"):-len(".pid")])
        except OSError:
            pass
        for tag in sorted(tags):
            self._stop_one(tag)

    def _stop_one(self, tag):
        inst = self.instances.get(tag, {})
        pid_path = inst.get("pid_path") or self._paths(tag)[0]
        pid = None
        p = inst.get("p")
        if p is not None and p.poll() is None:
            pid = p.pid
        else:
            try:
                with open(pid_path) as f:
                    pid = int(f.read().strip())
            except (OSError, ValueError):
                pid = None
        if pid is None:
            return
        try:
            os.killpg(pid, signal.SIGTERM)
        except (ProcessLookupError, PermissionError):
            try:
                os.kill(pid, signal.SIGTERM)
            except (ProcessLookupError, PermissionError):
                pass
        if p is not None:
            try:
                p.wait(timeout=3)
            except subprocess.TimeoutExpired:
                try:
                    os.killpg(pid, signal.SIGKILL)
                except (ProcessLookupError, PermissionError):
                    try:
                        os.kill(pid, signal.SIGKILL)
                    except (ProcessLookupError, PermissionError):
                        pass
                try:
                    p.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    pass
        try:
            os.remove(pid_path)
        except OSError:
            pass
        term(f"  brochure[{tag}] stopped")


# ── facaded sandbox (A9) ─────────────────────────────────────────

def detect_lan_ip():
    """Non-loopback IPv4 for QUIC. Empty if this host has none."""
    try:
        out = subprocess.check_output(
            ["ip", "-4", "-o", "addr", "show", "scope", "global"],
            text=True, stderr=subprocess.DEVNULL,
        )
    except (OSError, subprocess.CalledProcessError):
        return ""
    for line in out.splitlines():
        parts = line.split()
        if len(parts) < 4:
            continue
        name = parts[1]
        if name.startswith(("lxcbr", "virbr", "docker", "br-", "cni", "flannel")):
            continue
        addr = parts[3].split("/")[0]
        if addr and not addr.startswith("127."):
            return addr
    return ""


def facaded_paths():
    work = FACADE_HOME
    return {
        "work": work,
        "bind": f"unix://{work}/bind.sock",
        "face": f"unix://{work}/face.sock",
        "db": os.path.join(work, "faces.db"),
        "config": os.path.join(work, "config"),
        "log": os.path.join(work, "log", "facaded.log"),
        "peer_home": os.path.join(work, "peer"),
    }


def write_facaded_sandbox():
    p = facaded_paths()
    os.makedirs(os.path.join(p["work"], "log"), exist_ok=True)
    os.makedirs(os.path.join(p["work"], "apps", "countdown"), exist_ok=True)
    shutil.copyfile(COUNTDOWN_BP,
                    os.path.join(p["work"], "apps", "countdown",
                                 os.path.basename(COUNTDOWN_BP)))
    # Toggle reloads from blueprint_dir, so both faces must be there.
    shutil.copyfile(os.path.join(os.path.dirname(COUNTDOWN_BP), "countdown2.face"),
                    os.path.join(p["work"], "apps", "countdown", "countdown2.face"))
    # visage reads $FACADE_HOME/apps/visage/visage.face before REGISTER.
    # The sandbox FACADE_HOME is wiped per run — seed it or visage dies.
    os.makedirs(os.path.join(p["work"], "apps", "visage"), exist_ok=True)
    shutil.copyfile(os.path.join(REPO, "apps", "visage", "visage.face"),
                    os.path.join(p["work"], "apps", "visage", "visage.face"))
    # Packs stage for countdown — that is who we flip (see apply_lang).
    app_i18n = os.path.join(p["work"], "apps", "countdown", "i18n")
    os.makedirs(app_i18n, exist_ok=True)
    for code, _n, _b in LANGS:
        srcp = os.path.join(I18N_DIR, f"{code}.i18n")
        if os.path.isfile(srcp):
            shutil.copyfile(srcp, os.path.join(app_i18n, f"{code}.i18n"))

    faces = {
        "veneer": os.path.join(REPO, "faces", "veneer", "veneer"),
        "flintlock": os.path.join(REPO, "faces", "flintlock", "flintlock"),
    }
    db = sqlite3.connect(p["db"])
    db.executescript(
        """
        CREATE TABLE IF NOT EXISTS faces (
          id TEXT PRIMARY KEY, path TEXT NOT NULL, name TEXT,
          capabilities_widget BLOB, capabilities_props BLOB,
          is_default INTEGER DEFAULT 0,
          created_at TEXT DEFAULT (datetime('now'))
        );
        """
    )
    db.execute("DELETE FROM faces")
    for i, (fid, path) in enumerate(faces.items()):
        db.execute(
            "INSERT INTO faces (id, path, name, is_default) VALUES (?,?,?,?)",
            (fid, path, fid, 1 if fid == "veneer" else 0),
        )
    db.commit()
    db.close()

    with open(p["config"], "w") as f:
        # [peers] is armed from A9 so A can redial once the human starts B
        # in Phase C (peer_poll_out redial; see facade/src/broker/peer.c).
        lan = detect_lan_ip()
        peer_uri = f"quic://{lan or '127.0.0.1'}:{PEER_PORT}"
        f.write(
            f"""[broker]
listen = {p['bind']}
face_listen = {p['face']}
db_path = {p['db']}
close_grace_ms = 1000
prompt_grace_ms = 3000
face_kill_ms = 1500
[face]
default = veneer
[prefs]
admin = visage,demonstrator
[transport]
quic_psk = {PEER_PSK}
[peers]
peer = {peer_uri}
share = brochure
"""
        )
    return p


def write_peer_sandbox():
    """Broker B (face host). Written here, started by the human in C1.

    The guide never starts or stops B or brochure — design rule #1.
    """
    p = facaded_paths()
    b = p["peer_home"]
    lan = detect_lan_ip()
    ip = lan or "127.0.0.1"
    peer_uri = f"quic://{ip}:{PEER_PORT}"
    for sub in ("log", "sock", "db", "certs"):
        os.makedirs(os.path.join(b, sub), exist_ok=True)

    cert = os.path.join(b, "certs", "cert.pem")
    key = os.path.join(b, "certs", "key.pem")
    if not (os.path.isfile(cert) and os.path.isfile(key)):
        envp = {**os.environ, "FACADE_HOME": b}
        try:
            subprocess.run(
                [os.path.join(REPO, "tools", "quic_certs.sh")],
                env=envp, check=True, capture_output=True,
            )
        except (OSError, subprocess.CalledProcessError) as e:
            term(f"  WARN: quic certs failed: {e}")

    faces_db = os.path.join(b, "db", "faces.db")
    db = sqlite3.connect(faces_db)
    db.executescript(
        """
        CREATE TABLE IF NOT EXISTS faces (
          id TEXT PRIMARY KEY, path TEXT NOT NULL, name TEXT,
          capabilities_widget BLOB, capabilities_props BLOB,
          is_default INTEGER DEFAULT 0,
          created_at TEXT DEFAULT (datetime('now'))
        );
        """
    )
    db.execute("DELETE FROM faces")
    veneer = os.path.join(REPO, "faces", "veneer", "veneer")
    db.execute(
        "INSERT INTO faces (id, path, name, is_default) VALUES (?,?,?,?)",
        ("veneer", veneer, "veneer", 1),
    )
    db.commit()
    db.close()

    cfg = os.path.join(b, "config")
    with open(cfg, "w") as f:
        f.write(
            f"""[broker]
listen = unix://{b}/sock/facaded.sock
face_listen = unix://{b}/sock/face.sock
db_path = {faces_db}
blueprint_dir = {b}/apps
close_grace_ms = 2000
prompt_grace_ms = 3000
face_kill_ms = 2000
[face]
default = veneer
[transport]
quic_listen = {peer_uri}
quic_cert = {cert}
quic_key = {key}
quic_psk = {PEER_PSK}
[peers]
share = *
"""
        )

    # One copyable launcher — human runs it, guide never does.
    start = os.path.join(b, "start_peer.sh")
    lib = os.path.join(REPO, "facade", "lib")
    with open(start, "w") as f:
        f.write(
            f"""#!/bin/sh
# Start broker B (face host) and print the brochure command.
# You run this. The tour guide never does.
set -e
REPO="{REPO}"
export LD_LIBRARY_PATH="$REPO/facade/lib:${{LD_LIBRARY_PATH:-}}"
export FACADE_HOME="{b}"
BROKER="$REPO/facade/src/broker/facaded"
[ -x "$BROKER" ] || {{ echo "missing $BROKER — make -C facade/src/broker"; exit 1; }}

echo "starting broker B (QUIC listen {peer_uri}, share=*)"
echo "  config {cfg}"
"$BROKER" --config "{cfg}" >> "{b}/log/facaded.out" 2>&1 &
echo $! > "{b}/facaded.pid"
sleep 0.4

cat <<EOF

broker B is up (pid $(cat "{b}/facaded.pid")).

Now start the companion app (app on A, window via B):

  FACADE_HOME="{p['work']}" \\
  FACADE_BROKER_URI="{p['bind']}" \\
  LD_LIBRARY_PATH="{lib}:\\$LD_LIBRARY_PATH" \\
  "$REPO/apps/brochure/brochure" --docs "$REPO/facade/doc"

Honest non-claim: both brokers are on this machine. The window is on
this desktop. What is real: two facadeds, QUIC + PSK, share=brochure.
Prove it:  facade-ctl --facaded-socket {p['face']} sessions
           facade-ctl --facaded-socket {b}/sock/face.sock sessions

EOF
"""
        )
    os.chmod(start, 0o755)

    term(f"  peer sandbox  {b}")
    term(f"  quic_listen   {peer_uri}")
    term(f"  psk           {PEER_PSK}")
    if not lan:
        term("  WARN: no non-loopback IP — loopback is a test, not the LAN proof")
    return {"b": b, "uri": peer_uri, "start": start, "config": cfg}


def start_facaded():
    p = write_facaded_sandbox()
    log = open(p["log"], "ab")
    argv = [FACADED, "--config", p["config"]]
    term(f"$ {' '.join(argv)}")
    proc = subprocess.Popen(
        argv, stdout=log, stderr=subprocess.STDOUT,
        env={**os.environ, "FACADE_HOME": p["work"], "LD_LIBRARY_PATH":
             os.path.join(REPO, "facade", "lib") + ":"
             + os.environ.get("LD_LIBRARY_PATH", "")},
        start_new_session=True,
    )
    # Wait for the bind socket
    bind_path = os.path.join(p["work"], "bind.sock")
    for _ in range(50):
        if os.path.exists(bind_path):
            break
        time.sleep(0.1)
    term(f"  facaded pid={proc.pid}  bind={p['bind']}")
    return p, proc


# ── context ──────────────────────────────────────────────────────

class Ctx:
    def __init__(self):
        self.skins = SkinFlicker(LIVE_CSS)
        self.countdown = Countdown()
        self.visage = Visage()
        self.brochure = Brochure()
        self.we_have = ""
        self.lang_step = 0
        self.cool_shown = False
        self.exit_after = False
        self.exit_pending = False
        self.facaded_uri = None
        self.facaded_proc = None
        self.peer_info = None

    def say_we_have(self, tour):
        parts = [f'"{name}"' for _c, name, _b in LANGS[: self.lang_step + 1]]
        if len(parts) == 1:
            self.we_have = f'we have {parts[0]}'
        elif len(parts) == 2:
            self.we_have = f'we have {parts[0]}, {parts[1]}'
        else:
            self.we_have = f'we have {", ".join(parts[:-1])}, and {parts[-1]}'
        safe_var(tour, "we_have", self.we_have)


# ── Phase A beats ────────────────────────────────────────────────

def beat_who(ctx, tour):
    term("  blueprint  apps/demonstrator/demonstrator.face")
    with open(TOUR_FACE) as f:
        src = f.read()
    term("")
    for line in src.rstrip().splitlines():
        term(f"    {line}")


def beat_squiz(ctx, tour):
    term(f"$ squiz -f veneer -b demonstrator.face -l demonstrator.py")
    # Page 2: second squiz window — companion reader, not the narrator.
    ctx.brochure.ensure(tag="vision", landing=VISION_MD)


def beat_veneer(ctx, tour):
    term("faces/veneer/veneer")


def beat_css(ctx, tour):
    term("faces/veneer/styles/gtk-*.css")
    term("aqua / bakelite / blacklight / neuromance")


def beat_skin_flick(ctx, tour):
    ctx.skins.start()


def beat_skin_hold(ctx, tour):
    ctx.skins.stop()


def beat_one_css(ctx, tour):
    # Just-saying beat after CSS: window carries the idea, terminal stays quiet.
    pass


def beat_i18n(ctx, tour):
    ctx.lang_step = 0
    ctx.cool_shown = False
    ctx.say_we_have(tour)
    code, name, btn = LANGS[0]
    term(f"i18n pack  {os.path.join(I18N_DIR, code)}.i18n")
    term(f'  @start("{btn}")  ← from the pack')
    term('  @toggle_view("Toggle View")  ← from countdown.face')
    term("each Next click: stage pack → import → set language (countdown)")
    term("words are data — no recompile, no new binary")
    tour.i18n_active = True


def beat_i18n_files(ctx, tour):
    safe_var(tour, "we_have", "")
    pack = os.path.join(I18N_DIR, "en-DisneyVillain.i18n")
    term(f"{pack}")
    if os.path.isfile(pack):
        with open(pack) as f:
            for line in f.read().splitlines():
                term(f"  {line}")


def beat_to_facaded(ctx, tour):
    """Narrate only. The rebirth is a separate, human-confirmed click —
    otherwise this window dies before the copy can be read."""
    term("^C squiz — this window closes")
    term(f"$ facaded --config {FACADE_HOME}/config")
    term("  (Next makes the switch — read this first)")
    ctx.exit_pending = True


def do_rebirth(ctx, tour):
    """The A9 transition: start facaded, rebind this guide as stage B."""
    try:
        p, proc = start_facaded()
    except Exception as e:
        term(f"  ERROR starting facaded: {e}")
        ctx.exit_pending = False
        return
    ctx.facaded_uri = p["bind"]
    ctx.facaded_proc = proc
    # Rebirth this guide as stage B against facaded, then exit stage A.
    envp = {
        **os.environ,
        "DEMO_STAGE": "B",
        "FACADE_BROKER_URI": p["bind"],
        "FACADE_HOME": FACADE_HOME,
        "LD_LIBRARY_PATH": os.path.join(REPO, "facade", "lib") + ":"
                            + os.environ.get("LD_LIBRARY_PATH", ""),
    }
    term("  rebinding guide onto facaded (stage B)…")
    subprocess.Popen(
        [sys.executable, os.path.abspath(__file__)],
        env=envp, start_new_session=True,
    )
    ctx.exit_pending = False
    ctx.exit_after = True


# ── Phase B beats ────────────────────────────────────────────────

def beat_b_facaded(ctx, tour):
    term(f"  bind  {os.environ.get('FACADE_BROKER_URI', '?')}")
    term("  REGISTER demonstrator → session 1")


def beat_b_countdown_intro(ctx, tour):
    pass


def beat_b_countdown(ctx, tour):
    ctx.countdown.ensure()
    term("")
    term("$ countdown --blueprint countdown.face")
    term("  REGISTER countdown → session 2")


def beat_b_visage(ctx, tour):
    ctx.visage.ensure()
    term("")
    term("  veneer (GTK3) · flintlock (FLTK)")
    term("  CMD_SWITCH_FACE  —  count keeps running through the swap")


def beat_b_network(ctx, tour):
    term("QUIC + PSK.")
    # Stage 2 ends: second brochure lands on the network setup guide.
    # Separate squiz instance — do not poke the vision window's UI.
    ctx.brochure.ensure(tag="ai-setup", landing=AI_SETUP_MD)


def beat_c_network(ctx, tour):
    term("")
    try:
        info = write_peer_sandbox()
    except Exception as e:
        term(f"  ERROR preparing peer sandbox: {e}")
        info = None
    ctx.peer_info = info
    if not info:
        term("  (skip to Next — no peer sandbox)")
        return
    term("")
    term("You start these. I never do.")
    term("")
    term(f"$ {info['start']}")
    term("")
    term("# or by hand:")
    term(f"$ FACADE_HOME={info['b']} \\")
    term(f"    {FACADED} --config {info['config']}")
    term(f"$ FACADE_HOME={FACADE_HOME} \\")
    term(f"    FACADE_BROKER_URI={facaded_paths()['bind']} \\")
    term(f"    {os.path.join(REPO, 'apps', 'brochure', 'brochure')} --docs {os.path.join(REPO, 'facade', 'doc')}")
    term("")
    term(f"  peer = {info['uri']}   psk = {PEER_PSK}")
    term("  share = brochure   →  B spawns veneer  →  window via B")
    term("")
    term("Prove the topology, not a second screen:")
    term(f"  facade-ctl --facaded-socket {facaded_paths()['face']} sessions")
    term(f"  facade-ctl --facaded-socket {os.path.join(info['b'], 'sock', 'face.sock')} sessions")


def beat_c_real(ctx, tour):
    term("")
    term("  # We are so confident network Facade works — you choose how to test it.")
    term("  # The guide never copies, never ssh's, never starts your second host.")
    term("  # Tier 1 (start here): YOU copy the payload — new account on this box,")
    term("  #   or another machine with the same architecture and OS.")
    term("  #   apps/demonstrator/StageC.md → \"Tier 1: copy payload\"")
    term("  # Tier 2: YOU clone + build on the second host → StageC.md")
    term("  # Tier 3: point YOUR agent at apps/demonstrator/ai-setup-network-demo.md")
    term("  #   (also open now in the second brochure window)")
    term("  # Optional internal helper (not required): tools/deploy.sh user@host")
    term("  # Proof: facade-ctl sessions on A vs B")
    term("")


def beat_c_close(ctx, tour):
    term("")
    term("  -- Facade vision (companion brochure; Stage C runbook is C2)")
    term(f"$ {os.path.join(REPO, 'apps', 'brochure', 'brochure')} "
         f"--docs {os.path.join(REPO, 'facade', 'doc')} "
         f"--landing {os.path.join(REPO, 'facade', 'doc', 'vision.md')}")
    term("")
    term("Quit when ready.")


# ── beat tables ───────────────────────────────────────────────────

BEATS_A = [
    ("This window is a Facade app\n",
     "Everything you see is declared in one Blueprint file:\n"
     "`apps/demonstrator/demonstrator.face`\n"
     "That file is the whole UI description.\n"
     "You can edit it ...but not right now please.",
     beat_who),
    ("squiz",
     'This demo runs on "squiz", a simple test harness.\n'
     "One App, One Blueprint. One face.\n"
     "No daemon. No database. Nothing installed.\n"
     "Brochure is reading our vision.",
     beat_squiz),
    ("veneer / Face",
     'This app is rendered in "Veneer" a GTK Face.\n'
     "A Face is a Facade renderer. It reads the Blueprint and draws it.\n"
     "The App knows nothing about GTK. It only speaks Facade protocol.\n",
     beat_veneer),
    ("CSS",
     "Facade does not style like HTML, the structure is declared, not "
     "decorated.\n"
     "But some Faces accept CSS styles. Veneer does.\n"
     "The next page will hot-reload some stylesheets, Watch.",
     beat_css),
    ("Skin flick",
     "Cool, huh?\n"
     "Same App. Same Face. Only the stylesheet changed.",
     beat_skin_flick),
    ("Skin holds",
     "That was CSS.\n"
     "Same App, same Blueprint new Skin\n."
     "Nothing was rebuilt or repainted by the App",
     beat_skin_hold),
    ("One CSS, whole desktop",
     "Imagine all your Apps used Facade and Veneer,\n"
     "then one CSS file could (re)style your entire desktop.\n"
     "(and you could randomly evolve that style every minute, forever!)",
     beat_one_css),
    ("facaded",
     "That was squiz, a simple harness, not the Full Facade.\n"
     "Now the real thing... facaded is a daemon\n"
     "When you click Next this window closes\n"
     "and a new one opens, running in facaded",
     beat_to_facaded),
]

BEATS_B = [
    ("now in facaded",
     "This is a new window, the squiz one just closed.\n"
     "Same app. Same `demonstrator.face`. But the process that drew the "
     "old window is gone, and this one is now here.\n"
     "Apps register. Faces attach. facaded manages it",
     beat_b_facaded),
    ("next is Countdown",
     "Next we'll load Countdown. A real app for you to play with.\n"
     "You can start and stop the counter while reloading Blueprints",
     beat_b_countdown_intro),
    ("Countdown is Live",
     "Play with it, start and stop it (we have ToolTips!).",
     beat_b_countdown),
    ("Toggle it",
     "[Toggle View] hot reloads a new Blueprint\n"
     "Not a new process. One App. Two Blueprints.\n"
     "Don't close Countdown yet, we can also change its Language!",
     beat_b_countdown_intro),
    ("i18n",
     "The UI is a file and so is every language pack.\n"
     "The packs live in `i18n/` as plain text.\n"
     "A translation is a file drop, not a feature request.\n"
     "Click Next to walk the languages, and watch Countdown's Buttons change",
     beat_i18n),
    ("i18n files are text",
     "Currently Countdown is using i18n/en.i18n\n"
     "Import loads them into the broker DB; every lookup is a query.\n"
     "The UI is data: every language is a file you can edit.",
     beat_i18n_files),
    ("Visage / Faces",
     "This is Visage — a Face explorer.\n"
     "Pick a running App, pick a Face, hot-swap the renderer.\n"
     "Veneer is GTK. Flintlock is FLTK.\n"
     "Swap Countdown's Face as the count keeps running.",
     beat_b_visage),
    ("networked Facade",
     "Everything so far has been local to one user on one machine.\n"
     "But Facade moves structure, not pixels. The wire carries the "
     "blueprint and its events, a window can be drawn anywhere\n",
     beat_b_network),
    ("Network, simulated",
     "Two brokers, one box. Real QUIC + PSK.\n"
     "Window on A, App on B. \n"
     "Blueprints sent over the wire. Not a tunnel for pixels.\n"
     "Run the commands below yourself, or click Next to skip.",
     beat_c_network),
    ("You choose how to test it",
     "You decide how to test network Facade\n"
     "Tier 1 (start here): copy the payload yourself to a new account "
     "on this machine, or to another machine with the same architecture and OS.\n"
     "Tier 2: clone and build. Tier 3: point your AI agent at "
     "`ai-setup-network-demo.md`.\n",
     beat_c_real),
    ("Close",
     "X11 ships pixels. Facade ships structure.\n"
     "That is the whole story. One file is the UI. A Face draws it. "
     "A session keeps it alive. The wire carries it anywhere.\n"
     "Facade is bigger than me, I need a community to decide the protocol",
     beat_c_close),
]

BEATS = BEATS_A if STAGE == "A" else BEATS_B

# One contiguous Page range across both stages: stage A shows pages
# 1..len(BEATS_A), stage B continues (never restarts) through the
# full tour. "Page" not "Scene" — a report like "Page 13" is unique
# across stages (user: easier error reporting).
PAGE_OFFSET = 0 if STAGE == "A" else len(BEATS_A)
PAGE_TOTAL = len(BEATS_A) + len(BEATS_B)

# Walk auto-advance hold (seconds) after entering a beat. Skin flick needs
# several 2s skin intervals so the cycle is actually visible in the capture.
WALK_HOLD_DEFAULT_S = 0.6
WALK_HOLD_S = {
    "Skin flick": 10.0,
    # Language steps are gated on flip settle first (flip_in_flight);
    # this is the viewing time on the settled window before moving on.
    "i18n": 3.0,
}

# Language-flip pacing (handoff issue 10): apply_lang arms a gate that
# stays closed until the broker acks both admin cmds (import +
# set_language) and the face has had FLIP_SETTLE_S to rebuild. Acks
# arrive as CMD_STATE_ACK on on_state — facade_bind_on_ack is the typed
# admin path (bind_recv dispatches it when registered); we keep on_state
# so the raw frame fallback covers us without an extra callback.
CMD_STATE_ACK = 0x61
FLIP_ACKS_EXPECTED = 2        # CMD_IMPORT_I18N + CMD_SET_LANGUAGE
FLIP_TIMEOUT_S = float(env("DEMO_FLIP_TIMEOUT_S", "30"))
FLIP_SETTLE_S = float(env("DEMO_FLIP_SETTLE_S", "0.75"))


# ── narrator ─────────────────────────────────────────────────────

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
        self.i18n_active = False
        self.bind.on_signal("next", self.on_next)
        self.bind.on_signal("quit", self.on_quit)
        self._want_cap = False
        self._var_queue = []          # (name, val) waiting for a surface
        self._last_vars = {}          # authoritative snapshot for repaint
        self._pending_repaint = False  # reload()/FACE_SWAP — main loop repaints
        self._pending_capture = None  # say() under DEMO_CAPTURE, deferred
        self._flip_acks = 0           # language-flip gate: acks outstanding
        self._flip_deadline = 0.0     # hard cap so a lost ack can't wedge us
        self._flip_settle_at = 0.0    # face-rebuild grace after last ack
        self.bind.on_surface_ready(self.on_surface_ready)
        self.bind.on_state(self.on_state)
        signal.signal(signal.SIGUSR1, lambda *a: setattr(self, "_want_cap", True))
        # DEMO_WALK_ALL walks through A9 into Stage B; it also enables walk.
        self.walk = (os.environ.get("DEMO_WALK") == "1"
                     or os.environ.get("DEMO_WALK_ALL") == "1")
        self.walk_n = 0

    def say(self, scene_no, narration):
        term(f"  [say] scene={scene_no!r} narration={narration[:60]!r}")
        self._last_say = (scene_no, narration)
        safe_var(self, "scene", scene_no)
        safe_var(self, "narration", narration)
        if os.environ.get("DEMO_CAPTURE"):
            # Deferred: say() runs inside on_next, and capture polls.
            self._pending_capture = os.path.join(FACADE_HOME, "log",
                                                 "surface.png")

    def repaint(self):
        """Re-send last vars after reload()/FACE_SWAP rebuilds the window."""
        for name, val in list(self._last_vars.items()):
            safe_var(self, name, val)

    def on_surface_ready(self, surface_id, reason):
        """Fresh seat — snapshot, even if values are unchanged (H3)."""
        term(f"  surface {surface_id} ready reason={reason} — repaint")
        self._pending_repaint = True

    # ── language-flip pacing gate (handoff issue 10) ──────────────
    # apply_lang arms the gate; CMD_STATE_ACKs from import +
    # set_language tick it down; the last ack opens a short settle
    # window for the face to rebuild. flip_in_flight() is the single
    # read: on_next ignores clicks while it is True, and the walk
    # holds until it goes False. Self-clears on timeout so a lost
    # ack can never deadlock the tour.

    def flip_begin(self):
        self._flip_acks = FLIP_ACKS_EXPECTED
        self._flip_deadline = time.time() + FLIP_TIMEOUT_S
        self._flip_settle_at = 0.0

    def on_state(self, cmd, payload):
        if cmd == CMD_STATE_ACK and self._flip_acks > 0:
            self._flip_acks -= 1
            if self._flip_acks == 0:
                self._flip_settle_at = time.time() + FLIP_SETTLE_S

    def flip_in_flight(self):
        if self._flip_acks <= 0 and self._flip_settle_at <= 0.0:
            return False
        now = time.time()
        if now >= self._flip_deadline:
            term(f"  (flip gate: no acks after {FLIP_TIMEOUT_S:.0f}s — opening)")
            self.flip_end()
            return False
        if self._flip_acks > 0:
            return True
        if now < self._flip_settle_at:
            return True
        self.flip_end()
        return False

    def flip_end(self):
        self._flip_acks = 0
        self._flip_deadline = 0.0
        self._flip_settle_at = 0.0

    def run_scene(self, i):
        self.ctx.skins.stop()
        title, narration, detail = BEATS[i]
        page = PAGE_OFFSET + i + 1
        self.say(f"Page {page}/{PAGE_TOTAL} · {title}", narration)
        term("")
        term(f"── Page {page}/{PAGE_TOTAL} · {title} ──")
        detail(self.ctx, self)
        term("")

    def on_next(self, surface_id, name, val):
        if self.busy:
            return
        if self.flip_in_flight():
            # A language flip is still landing: importing + rebuilding
            # Countdown. Advancing now would race the redraw (issue 10).
            term("  (language flip still landing — Next ignored)")
            return
        self.busy = True
        try:
            if self.i18n_active:
                if self.advance_lang():
                    return
                self.i18n_active = False
            # A9 arms this and waits: the human confirms the transition
            # on the NEXT click, after reading the beat copy.
            if self.ctx.exit_pending:
                do_rebirth(self.ctx, self)
                self.running = False
                return
            if self.scene < len(BEATS):
                self.run_scene(self.scene)
                self.scene += 1
                # Keep this beat's copy. A8 is still waiting for the
                # confirming click (exit_pending) — never overwrite it
                # with "The End"; that is only for walking off C3.
                return
            if self.ctx.exit_after:
                self.running = False
                return
            if not self.ctx.exit_pending:
                self.say("The End", "That is the whole story. Quit when ready.")
        except Exception as e:
            # One bad click must not take the whole tour down.
            term(f"  ERROR in on_next: {e}")
        finally:
            self.busy = False

    def advance_lang(self):
        """One language per click. Returns True while still stepping.

        Enter beat already painted English. Clicks go French → Russian
        → Disney Villain → Cool. → False (tour advances).
        """
        ctx = self.ctx
        if not ctx.cool_shown:
            if ctx.lang_step < len(LANGS) - 1:
                ctx.lang_step += 1
                code, name, btn = LANGS[ctx.lang_step]
                apply_lang(self, code)
                ctx.say_we_have(self)
                term(f"i18n pack  {os.path.join(I18N_DIR, code)}.i18n")
                term(f'  @start("{btn}")  ← from the pack')
                return True
            ctx.cool_shown = True
            apply_lang(self, "en")
            ctx.we_have = ""
            safe_var(self, "we_have", "")
            safe_var(self, "narration", "Cool.")
            term("Cool.")
            return True
        return False

    def on_quit(self, surface_id, name, val):
        self.running = False

    def wait_open(self, timeout_s=None):
        """Phase A open: hello → register → first surface, with a clock.

        squiz (not facaded) owns the open. If the face never attaches,
        fail loudly with elapsed time instead of hanging the tour.
        """
        if timeout_s is None:
            timeout_s = float(env("DEMO_OPEN_TIMEOUT_S", "15"))
        t0 = time.time()
        stage = "connect"
        term(f"  [open] stage={STAGE} uri={self.uri} budget={timeout_s:.0f}s")
        try:
            stage = "hello"
            self.bind.hello("demonstrator", is_admin=(STAGE == "B"))
            stage = "register"
            self.bind.register(open(TOUR_FACE).read())
            stage = "wait-surface"
            term(f"  [open] hello+register sent; waiting for surface…")
            deadline = t0 + timeout_s
            warned = False
            while time.time() < deadline:
                self.bind.poll(200)
                if self.bind.surface_id:
                    term(f"  [open] surface={self.bind.surface_id} "
                         f"in {time.time() - t0:.2f}s")
                    return 0
                if not warned and time.time() - t0 > 5:
                    warned = True
                    term(f"  [open] still waiting for surface "
                         f"({time.time() - t0:.1f}s / {timeout_s:.0f}s) "
                         f"— face may be slow or stuck")
        except Exception as e:
            term(f"  [open] FAILED at {stage} after {time.time() - t0:.2f}s: {e}")
            return 1
        term(f"  [open] TIMEOUT at {stage} after {time.time() - t0:.1f}s "
             f"(budget {timeout_s:.0f}s) — no surface")
        term("  [open] Phase A is squiz-only (no facaded). Check:")
        term(f"    face bin   {FACE_BIN}")
        term(f"    blueprint  {TOUR_FACE}")
        term(f"    DISPLAY    {os.environ.get('DISPLAY', '(unset)')}")
        term(f"    home       {FACADE_HOME}")
        return 1

    def main(self):
        t0 = time.time()
        term(f"  [open] guide start stage={STAGE}")
        # Stage B needs admin for CMD_SET_LANGUAGE / IMPORT_I18N.
        if self.wait_open() != 0:
            return 1
        # Merged welcome (page 1). There is no welcome beat — the tour
        # opens with this say(), page 1 is the first real argument.
        safe_var(self, "we_have", "")
        if STAGE == "B":
            self.say("Welcome to Stage 2 : Facade on facaded",
                     "Same App, new substrate.\n"
                     "The window you just left ran on squiz.\n"
                     "This one lives in a session run by facaded.\n"
                     "Click Next to continue the tour.")
        else:
            self.say("Welcome to the Facade Demonstrator",
                     "Hi, welcome to the Facade demo.\n"
                     "This tour is my sales pitch, built a page at a time\n"
                     "Watch your terminal for commentary\n"
                     "Click Next to start the tour.")
        term(f"Facade tour stage {STAGE} — bound to {self.uri}")
        term(f"  [open] ready in {time.time() - t0:.2f}s "
             f"(squiz open — facaded only at A9)")
        term("Click Next in the tour window.")
        capdir = os.path.join(REPO, "tmp", "tour_walk")
        try:
            while self.running:
                self.ctx.skins.tick()
                if self._want_cap:
                    self._want_cap = False
                    capture_surface_to(
                        self.bind, self.bind.surface_id,
                        os.path.join(REPO, "tmp", "tour_surface.png"))
                elif self.walk:
                    os.makedirs(capdir, exist_ok=True)
                    # advance first so the capture is the beat just entered
                    # Stop before A9 unless DEMO_WALK_ALL=1 (run facaded → B).
                    walk_all = os.environ.get("DEMO_WALK_ALL") == "1"
                    if (not walk_all
                            and self.scene >= len(BEATS) - 1
                            and not self.i18n_active):
                        self.running = False
                        break
                    self.on_next(self.bind.surface_id, "next", "")
                    if self.ctx.exit_after:
                        self.running = False
                        break
                    # on_next may have armed a language flip (advance_lang
                    # → apply_lang). Wait out acks + face settle BEFORE
                    # the hold/capture, or the capture lands mid-rebuild
                    # and the next step double-imports (issue 10).
                    while self.flip_in_flight() and self.running:
                        self.ctx.skins.tick()
                        self.bind.poll(50)
                    label = (BEATS[min(self.scene - 1, len(BEATS) - 1)][0]
                             if self.scene else "start")
                    # Hold on the beat before capturing/advancing. Must keep
                    # ticking skins — a bare sleep freezes the flick cycle.
                    hold = WALK_HOLD_S.get(label, WALK_HOLD_DEFAULT_S)
                    deadline = time.time() + hold
                    while time.time() < deadline:
                        self.ctx.skins.tick()
                        self.bind.poll(50)
                    safe = "".join(c if c.isalnum() else "-" for c in label.lower())
                    path = os.path.join(
                        capdir, f"{self.walk_n:02d}-{safe}.png")
                    capture_surface_to(self.bind, self.bind.surface_id, path)
                    self.walk_n += 1
                    # Hold while A9 is armed: the next on_next fires the
                    # rebirth, which is what walk_all needs to reach B.
                    if (self.scene >= len(BEATS) and not self.i18n_active
                            and not self.ctx.exit_pending):
                        self.running = False
                self.bind.poll(200)
                # Drain what callbacks deferred: never poll inside a
                # signal callback — bind raises ERR_REENTRANT. Order
                # matters: repaint restores the last snapshot, then the
                # queue overrides with newer values ("Cool.", etc.).
                if self.bind.surface_id:
                    if self._pending_repaint:
                        self._pending_repaint = False
                        self.repaint()
                    if self._var_queue:
                        queued, self._var_queue = self._var_queue, []
                        for nm, vl in queued:
                            safe_var(self, nm, vl)
                    if self._pending_capture:
                        cap, self._pending_capture = self._pending_capture, None
                        capture_surface_to(self.bind, self.bind.surface_id, cap)
        except KeyboardInterrupt:
            pass
        finally:
            self.ctx.skins.stop()
            self.ctx.countdown.stop()
            self.ctx.visage.stop()
            # A9 handoff (exit_after): leave brochure up for stage B.
            # Any other exit (mid-A quit, end of tour) stops via pidfile.
            if not self.ctx.exit_after:
                self.ctx.brochure.stop()
            self.bind.disconnect()
        return 0


if __name__ == "__main__":
    sys.exit(Tour().main())
