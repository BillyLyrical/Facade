#!/usr/bin/env python3
"""flick_css.py — cycle veneer GTK skins live via stylesheet mtime hot-reload.

Opens countdown under squiz (Phase A, no daemon) with a live .css file,
then overwrites that file with each skin once per interval. The broker's
mtime watch pushes CMD_CONFIG; veneer swaps its GtkCssProvider. flintlock
ignores CSS — that asymmetry is the point (skin is face policy).

  apps/demonstrator/flick_css.py              # 4 skins, 1s each, loop
  apps/demonstrator/flick_css.py -n 1 --sec 2 # one pass, 2s per skin
  apps/demonstrator/flick_css.py skins/gtk-aqua.css skins/gtk-neuromance.css

Design rule #1 still holds: this starts processes and recolors faces.
It never drives the app's UI seat.
"""

import argparse
import os
import shutil
import signal
import subprocess
import sys
import time

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
VENeer_CSS = os.path.join(REPO, "faces", "veneer", "styles")
DEFAULT_SKINS = [
    os.path.join(VENeer_CSS, name)
    for name in (
        "gtk-aqua.css",
        "gtk-bakelite.css",
        "gtk-blacklight.css",
        "gtk-neuromance.css",
    )
]


def term(line=""):
    print(line, flush=True)


def resolve_skins(args):
    if args.skins:
        out = []
        for s in args.skins:
            path = s if os.path.isabs(s) else os.path.join(REPO, s)
            if not os.path.isfile(path):
                raise SystemExit(f"no such skin: {s}")
            out.append(path)
        return out
    for p in DEFAULT_SKINS:
        if not os.path.isfile(p):
            raise SystemExit(f"missing built-in skin: {p}")
    return list(DEFAULT_SKINS)


def write_skin(live_css, src, stamp):
    """Copy skin bytes and force a strictly increasing mtime.

    surface_style_watch compares st_mtime in whole seconds and skips
    if not strictly newer — a same-second rewrite is invisible. Stamp
    with an explicit increasing integer so 1 Hz flick never drops a beat.
    """
    shutil.copyfile(src, live_css)
    os.utime(live_css, (stamp, stamp))


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--sec", type=float, default=1.0,
                    help="seconds per skin (default 1.0)")
    ap.add_argument("--passes", type=int, default=0,
                    help="0 = loop forever; N = stop after N passes")
    ap.add_argument("--face", default=os.path.join(REPO, "faces", "veneer", "veneer"))
    ap.add_argument("--bp", default=os.path.join(REPO, "apps", "countdown", "countdown.face"))
    ap.add_argument("--logic", default=os.path.join(REPO, "apps", "countdown", "countdown"))
    ap.add_argument("--squiz", default=os.path.join(REPO, "facade", "src", "squiz", "squiz"))
    ap.add_argument("skins", nargs="*",
                    help="css files to cycle (default: faces/veneer/styles/gtk-*.css)")
    args = ap.parse_args()

    skins = resolve_skins(args)
    home = os.path.join(REPO, "test", "demonstrator", "tmp")
    logd = os.path.join(REPO, "test", "demonstrator", "log")
    live_css = os.path.join(home, "flick.css")
    squiz_log = os.path.join(logd, "squiz-flick.log")

    for b in (args.squiz, args.face, args.logic):
        if not os.path.isfile(b) or not os.access(b, os.X_OK):
            raise SystemExit(f"missing executable: {b} (make it first)")

    shutil.rmtree(home, ignore_errors=True)
    shutil.rmtree(logd, ignore_errors=True)
    os.makedirs(os.path.join(home, "apps", "countdown"), exist_ok=True)
    os.makedirs(os.path.join(home, "log"), exist_ok=True)
    os.makedirs(logd, exist_ok=True)
    shutil.copyfile(args.bp, os.path.join(home, "apps", "countdown",
                                          os.path.basename(args.bp)))

    t0 = int(time.time())
    write_skin(live_css, skins[0], t0)

    env = {**os.environ,
           "FACADE_HOME": home,
           "LD_LIBRARY_PATH": os.path.join(REPO, "facade", "lib")
                              + ":" + os.environ.get("LD_LIBRARY_PATH", "")}

    argv = [args.squiz, "-f", args.face, "-b", args.bp, "-l", args.logic,
            "-s", live_css, "--", "--blueprint", args.bp]
    term(f"$ {' '.join(argv)}")
    term(f"  skins: {len(skins)}  interval: {args.sec}s  live: {live_css}")
    for s in skins:
        term(f"    {os.path.basename(s)}")

    log = open(squiz_log, "wb")
    proc = subprocess.Popen(argv, stdout=log, stderr=subprocess.STDOUT, env=env)

    def stop(*_):
        if proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait(timeout=3)
        log.close()
        term("flick_css: stopped")

    signal.signal(signal.SIGINT, stop)
    signal.signal(signal.SIGTERM, stop)

    # Give the surface a moment to land before the first hot-reload.
    time.sleep(1.0)
    if proc.poll() is not None:
        term(f"ERROR: squiz exited rc={proc.returncode} — see {squiz_log}")
        return 1

    i = 0
    passes = 0
    try:
        while proc.poll() is None:
            skin = skins[i % len(skins)]
            # +1 so the stamp is always > the previous one and > t0.
            write_skin(live_css, skin, t0 + 1 + i)
            term(f"  [{time.strftime('%H:%M:%S')}] {os.path.basename(skin)}")
            i += 1
            if i % len(skins) == 0:
                passes += 1
                if args.passes and passes >= args.passes:
                    break
            time.sleep(args.sec)
    except KeyboardInterrupt:
        pass
    stop()
    return 0


if __name__ == "__main__":
    sys.exit(main())
