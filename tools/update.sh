#!/bin/sh
# update.sh — stop, rebuild, install, restart
set -e

REPO="${REPO:-$(cd "$(dirname "$0")/.." && pwd)}"
FACADE_HOME="${FACADE_HOME:-$HOME/.facade}"
BIN_DIR="${BIN_DIR:-$HOME/bin}"
# Third-party faces live outside the facade tree (sibling faces/)
FACES_EXT="${FACES_EXT:-$REPO/../faces}"

echo "=== facade update ==="

# --- stop running processes ---
if [ "${FACADE_NO_RESTART:-0}" != "1" ]; then
	echo "stopping services..."
	systemctl --user stop facaded 2>/dev/null || true
	# also kill any stray processes
	timeout 2 kill -TERM $(pgrep -u "$(id -u)" -x facaded) 2>/dev/null || true
	timeout 2 kill -TERM $(pgrep -u "$(id -u)" -x groucho) 2>/dev/null || true
	timeout 2 kill -TERM $(pgrep -u "$(id -u)" -x veneer) 2>/dev/null || true
	timeout 2 kill -TERM $(pgrep -u "$(id -u)" -x flintlock) 2>/dev/null || true
	timeout 2 kill -TERM $(pgrep -u "$(id -u)" -x rapture) 2>/dev/null || true
	timeout 2 kill -TERM $(pgrep -u "$(id -u)" -x cockpit) 2>/dev/null || true
	timeout 2 kill -TERM $(pgrep -u "$(id -u)" -x dandy) 2>/dev/null || true
	timeout 2 kill -TERM $(pgrep -u "$(id -u)" -x trinket) 2>/dev/null || true
	timeout 2 kill -TERM $(pgrep -u "$(id -u)" -x squiz) 2>/dev/null || true
	sleep 1
	echo "stopped"
fi

# --- rebuild ---
echo "building..."
cd "$REPO"

make -C tools clean 2>/dev/null >/dev/null
make -C tools >/dev/null 2>&1 || { echo "BUILD FAILED: tools" >&2; exit 1; }
echo "  tools/facade-identity"

make -C facade/src/log clean 2>/dev/null >/dev/null
make -C facade/src/log >/dev/null 2>&1 || { echo "BUILD FAILED: facade/src/log" >&2; exit 1; }
echo "  log"

make -C facade/src/com clean 2>/dev/null >/dev/null
make -C facade/src/com >/dev/null 2>&1 || { echo "BUILD FAILED: facade/src/com" >&2; exit 1; }
echo "  com"

make -C facade/src/bind clean 2>/dev/null >/dev/null
make -C facade/src/bind >/dev/null 2>&1 || { echo "BUILD FAILED: facade/src/bind" >&2; exit 1; } 
echo "  bind"

make -C facade/src/face clean 2>/dev/null >/dev/null
make -C facade/src/face >/dev/null 2>&1 || { echo "BUILD FAILED: facade/src/face" >&2; exit 1; } 
echo "  face"

make -C facade/src/broker clean 2>/dev/null >/dev/null
make -C facade/src/broker >/dev/null 2>&1 || { echo "BUILD FAILED: facade/src/broker" >&2; exit 1; } 
echo "  facaded"

make -C facade/src/squiz clean 2>/dev/null >/dev/null
make -C facade/src/squiz >/dev/null 2>&1 || { echo "BUILD FAILED: facade/src/squiz" >&2; exit 1; } 
echo "  squiz"

make -C facade/src/polyglot clean 2>/dev/null >/dev/null
make -C facade/src/polyglot >/dev/null 2>&1 || { echo "BUILD FAILED: facade/src/polyglot" >&2; exit 1; } 
echo "  polyglot"

# --- install libs (versioned SONAMEs only; unversioned .so symlinks stay in facade/lib/) ---
echo "installing libs..."
mkdir -p "$FACADE_HOME/lib"
cp facade/lib/libfacade-log.so.* "$FACADE_HOME/lib/"
cp facade/lib/libfacade-bind.so.* "$FACADE_HOME/lib/"
cp facade/lib/libfacade-face.so.* "$FACADE_HOME/lib/"
cp facade/lib/libfacade-broker.so.* "$FACADE_HOME/lib/"
cp facade/lib/libnng.so* "$FACADE_HOME/lib/"
rm -f "$FACADE_HOME/lib/libfacade-log.so" \
      "$FACADE_HOME/lib/libfacade-bind.so" \
      "$FACADE_HOME/lib/libfacade-face.so" \
      "$FACADE_HOME/lib/libfacade-broker.so"
echo "  libs -> $FACADE_HOME/lib/"

if make -C bindings/c install PREFIX="$FACADE_HOME" >/dev/null 2>&1; then
    echo "  C SDK -> $FACADE_HOME/{include,lib/pkgconfig}"
fi

make -C faces/veneer clean 2>/dev/null >/dev/null
make -C faces/veneer >/dev/null 2>&1 || { echo "BUILD FAILED: faces/veneer" >&2; exit 1; } 
echo "  veneer"

if command -v fltk-config >/dev/null 2>&1; then
	make -C faces/flintlock clean 2>/dev/null >/dev/null
	make -C faces/flintlock >/dev/null 2>&1 || { echo "BUILD FAILED: faces/flintlock" >&2; exit 1; }
	echo "  flintlock"
else
	echo "  flintlock (skipped — optional FLTK not found)"
fi

if [ -d "$FACES_EXT/rapture" ]; then
    make -C "$FACES_EXT/rapture" clean 2>/dev/null >/dev/null
    make -C "$FACES_EXT/rapture" >/dev/null 2>&1 || { echo "BUILD FAILED: $FACES_EXT/rapture" >&2; exit 1; }
    echo "  rapture"
fi

if [ -d "$FACES_EXT/cockpit" ]; then
    make -C "$FACES_EXT/cockpit" clean 2>/dev/null >/dev/null
    make -C "$FACES_EXT/cockpit" >/dev/null 2>&1 || { echo "BUILD FAILED: $FACES_EXT/cockpit" >&2; exit 1; }
    echo "  cockpit"
fi

if [ -d faces/dandy ]; then
    make -C faces/dandy clean 2>/dev/null >/dev/null
    make -C faces/dandy >/dev/null 2>&1 || { echo "BUILD FAILED: faces/dandy" >&2; exit 1; }
    echo "  dandy"
else
    echo "  dandy (skipped — not at faces/dandy)"
fi

if [ -d faces/trinket ]; then
    make -C faces/trinket clean 2>/dev/null >/dev/null
    make -C faces/trinket >/dev/null 2>&1 || { echo "BUILD FAILED: faces/trinket" >&2; exit 1; }
    echo "  trinket"
else
    echo "  trinket (skipped — not at faces/trinket)"
fi

if pkg-config --exists jansson 2>/dev/null; then
	make -C faces/facade-ctl clean 2>/dev/null >/dev/null
	make -C faces/facade-ctl >/dev/null 2>&1 || { echo "BUILD FAILED: faces/facade-ctl" >&2; exit 1; }
	echo "  facade-ctl"
else
	echo "  facade-ctl (skipped — optional libjansson-dev not found)"
fi

make -C apps/groucho clean 2>/dev/null >/dev/null
make -C apps/groucho >/dev/null 2>&1 || { echo "BUILD FAILED: apps/groucho" >&2; exit 1; } 
echo "  groucho"

# Apps must be relinked too: after -fvisibility=hidden a stale app binary
# keeps an unresolved facade_log_open and dies with a symbol lookup error.
make -C apps/hello clean 2>/dev/null >/dev/null
make -C apps/hello >/dev/null 2>&1 || { echo "BUILD FAILED: apps/hello" >&2; exit 1; }
echo "  hello"

make -C apps/countdown clean 2>/dev/null >/dev/null
make -C apps/countdown >/dev/null 2>&1 || { echo "BUILD FAILED: apps/countdown" >&2; exit 1; }
echo "  countdown"

make -C apps/visage clean 2>/dev/null >/dev/null
make -C apps/visage >/dev/null 2>&1 || { echo "BUILD FAILED: apps/visage" >&2; exit 1; }
echo "  visage"

if pkg-config --exists MagickWand fontconfig 2>/dev/null; then
	make -C apps/fonzie clean 2>/dev/null >/dev/null
	make -C apps/fonzie >/dev/null 2>&1 || { echo "BUILD FAILED: apps/fonzie" >&2; exit 1; }
	echo "  fonzie"
else
	echo "  fonzie (skipped — optional MagickWand/fontconfig not found)"
fi

make -C apps/facade-wiz clean 2>/dev/null >/dev/null
make -C apps/facade-wiz >/dev/null 2>&1 || { echo "BUILD FAILED: apps/facade-wiz" >&2; exit 1; }
echo "  facade-wiz"

if pkg-config --exists jansson 2>/dev/null; then
	make -C apps/facade-acme clean 2>/dev/null >/dev/null
	make -C apps/facade-acme >/dev/null 2>&1 || { echo "BUILD FAILED: apps/facade-acme" >&2; exit 1; }
	echo "  facade-acme"
else
	echo "  facade-acme (skipped — optional libjansson-dev not found)"
fi

# --- install binaries ---
echo "installing binaries..."
mkdir -p "$BIN_DIR"
cp facade/src/broker/facaded      "$BIN_DIR/"
cp facade/src/squiz/squiz        "$BIN_DIR/"
cp facade/src/polyglot/polyglot  "$BIN_DIR/"
cp faces/veneer/veneer         "$BIN_DIR/"
if [ -f faces/flintlock/flintlock ]; then
	cp faces/flintlock/flintlock "$BIN_DIR/"
fi
if [ -f faces/trinket/trinket ]; then
	cp faces/trinket/trinket "$BIN_DIR/"
fi
[ -f "$FACES_EXT/rapture/rapture" ] && cp "$FACES_EXT/rapture/rapture" "$BIN_DIR/" || true
[ -f "$FACES_EXT/cockpit/cockpit" ] && cp "$FACES_EXT/cockpit/cockpit" "$BIN_DIR/" || true
if [ -f faces/facade-ctl/facade-ctl ]; then
    cp faces/facade-ctl/facade-ctl "$BIN_DIR/"
fi
if [ -f apps/groucho/groucho ]; then
    cp apps/groucho/groucho      "$BIN_DIR/"
    mkdir -p "$FACADE_HOME/apps/groucho"
    cp apps/groucho/*.face        "$FACADE_HOME/apps/groucho/"
fi
if [ -f apps/hello/hello ]; then
    cp apps/hello/hello          "$BIN_DIR/"
fi
if [ -f apps/countdown/countdown ]; then
    cp apps/countdown/countdown  "$BIN_DIR/"
fi
if [ -f apps/visage/visage ]; then
    cp apps/visage/visage "$BIN_DIR/"
fi
if [ -f apps/fonzie/fonzie ]; then
    cp apps/fonzie/fonzie "$BIN_DIR/"
fi
if [ -f apps/facade-wiz/facade-wiz ]; then
    cp apps/facade-wiz/facade-wiz "$BIN_DIR/"
    mkdir -p "$FACADE_HOME/apps/facade-wiz"
    cp apps/facade-wiz/facade-wiz.face "$FACADE_HOME/apps/facade-wiz/"
fi
if [ -f apps/facade-acme/facade-acme ]; then
    cp apps/facade-acme/facade-acme "$BIN_DIR/"
fi
cp apps/facaderade/facaderade "$BIN_DIR/"
echo "  bins -> $BIN_DIR/"

# Seed face registry / default face / SDK (and groucho) now that $BIN_DIR is populated.
# Idempotent: preserves existing config, DB, and user's default face.
NO_SYS="${FACADE_NO_SYSTEMD:-0}"
[ "${FACADE_NO_RESTART:-0}" = "1" ] && NO_SYS=1
BIN_DIR="$BIN_DIR" FACADE_HOME="$FACADE_HOME" FACADE_NO_SYSTEMD="$NO_SYS" sh "$REPO/tools/setup.sh"

# dandy serves index.html/style.css/client.js from the directory of its
# real executable (/proc/self/exe resolves symlinks), so the assets live
# in a real dir and ~/bin/dandy is only a symlink into it. Dropping a bare
# dandy binary into ~/bin gives a blank page — docroot would be ~/bin.
# In-tree: faces/dandy (WebKit face).
if [ -x faces/dandy/dandy ]; then
	DANDY_DIR="$FACADE_HOME/lib/dandy"
	mkdir -p "$DANDY_DIR"
	cp faces/dandy/dandy faces/dandy/index.html \
	   faces/dandy/style.css faces/dandy/client.js "$DANDY_DIR/"
	ln -sf "$DANDY_DIR/dandy" "$BIN_DIR/dandy"
	echo "  dandy -> $DANDY_DIR (symlink $BIN_DIR/dandy)"
else
	echo "  dandy assets skipped — faces/dandy/dandy not built"
fi

# Style skins are per-Face (not per toolkit). Install every face's styles/
# into $FACADE_HOME/lib/<face>/styles/ so groucho Faces / Discover Styles
# can copy+register them into $FACADE_HOME/styles/<FACE>/.
for d in faces/*/styles; do
	[ -d "$d" ] || continue
	face=${d#faces/}
	face=${face%/styles}
	dest="$FACADE_HOME/lib/$face/styles"
	mkdir -p "$dest"
	cp -r "$d/." "$dest/"
	echo "  styles/$face -> $dest"
done

# --- clean logs ---
echo "cleaning logs..."
rm -f "$FACADE_HOME"/log/*.log
echo "  logs cleaned"

# --- restart ---
if [ "${FACADE_NO_RESTART:-0}" != "1" ]; then
	echo "starting facaded..."
	systemctl --user import-environment DISPLAY WAYLAND_DISPLAY 2>/dev/null || true
	systemctl --user start facaded 2>/dev/null || {
	    LD_LIBRARY_PATH="$FACADE_HOME/lib" setsid "$BIN_DIR/facaded" </dev/null >/dev/null 2>&1 &
	    sleep 1
	}
	sleep 1
	if pgrep -u "$(id -u)" -x facaded >/dev/null 2>&1; then
	    echo "  facaded running (pid $(pgrep -u "$(id -u)" -x facaded))"
	else
	    echo "  WARNING: facaded failed to start"
	    echo "  check: $FACADE_HOME/log/facaded.log"
	    exit 1
	fi
fi

echo "=== done ==="
