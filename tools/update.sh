#!/bin/sh
# update.sh — stop, rebuild, install, restart
set -e

REPO="${REPO:-$(cd "$(dirname "$0")/.." && pwd)}"
FACADE_HOME="${FACADE_HOME:-$HOME/.facade}"
BIN_DIR="${BIN_DIR:-$HOME/bin}"
# Third-party faces live outside the facade tree (sibling faces/)
FACES_EXT="${FACES_EXT:-$REPO/../faces}"

# Long-running processes whose binaries/libs we overwrite. Must be dead
# before install: writing a mapped executable is ETXTBSY.
PROCS="facaded squiz polyglot facade-ctl facaderade groucho hello countdown visage fonzie facade-wiz facade-acme veneer flintlock dandy trinket pewter rapture cockpit"

kill_procs() {  # $1 = signal name (TERM or KILL)
	for p in $PROCS; do
		pkill "-$1" -u "$(id -u)" -x "$p" 2>/dev/null || true
	done
}

echo "=== facade update ==="

# --- stop running processes ---
# TERM is enough once facaded honors g_running (facaded_poll returns -1).
# The later hard KILL is the belt-and-suspenders for a still-old binary.
if [ "${FACADE_NO_RESTART:-0}" != "1" ]; then
	echo "stopping services..."
	systemctl --user stop facaded 2>/dev/null || true
	kill_procs TERM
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

# --- install ---
# One kill→install window. Builds above took minutes; anything still alive
# now is an old binary that ignored TERM (or a stray setsid facaded). Force
# it down so every cp below is ETXTBSY-free. Skipped when the caller asked
# not to touch live processes (they keep the old mapped inode; rm+cp still
# replaces the file safely).
if [ "${FACADE_NO_RESTART:-0}" != "1" ]; then
	echo "hard-stopping leftovers..."
	kill_procs KILL
fi

# rm-then-cp: a new inode, so a process that still maps the old file
# never causes ETXTBSY (unlink + create beats overwrite-a-mapped-text).
install_rm() {
	rm -f "$2"
	cp "$1" "$2"
}

# --- install libs (versioned SONAMEs only; unversioned .so symlinks stay in facade/lib/) ---
echo "installing libs..."
mkdir -p "$FACADE_HOME/lib"
rm -f "$FACADE_HOME"/lib/libfacade-log.so.* \
      "$FACADE_HOME"/lib/libfacade-bind.so.* \
      "$FACADE_HOME"/lib/libfacade-face.so.* \
      "$FACADE_HOME"/lib/libfacade-broker.so.* \
      "$FACADE_HOME"/lib/libnng.so*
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

# --- install binaries ---
echo "installing binaries..."
mkdir -p "$BIN_DIR"
install_rm facade/src/broker/facaded      "$BIN_DIR/facaded"
install_rm facade/src/squiz/squiz        "$BIN_DIR/squiz"
install_rm facade/src/polyglot/polyglot  "$BIN_DIR/polyglot"
# face binaries are installed as packages below (not bare copies)
if [ -f faces/facade-ctl/facade-ctl ]; then
    install_rm faces/facade-ctl/facade-ctl "$BIN_DIR/facade-ctl"
fi
if [ -f apps/groucho/groucho ]; then
    install_rm apps/groucho/groucho      "$BIN_DIR/groucho"
    mkdir -p "$FACADE_HOME/apps/groucho"
    # Live app path is $FACADE_HOME/apps/groucho/groucho (blueprint dir +
    # binary). A stale copy here silently keeps old style-path strings.
    install_rm apps/groucho/groucho      "$FACADE_HOME/apps/groucho/groucho"
    cp apps/groucho/*.face        "$FACADE_HOME/apps/groucho/"
fi
if [ -f apps/hello/hello ]; then
    install_rm apps/hello/hello          "$BIN_DIR/hello"
fi
if [ -f apps/countdown/countdown ]; then
    install_rm apps/countdown/countdown  "$BIN_DIR/countdown"
fi
if [ -f apps/visage/visage ]; then
    install_rm apps/visage/visage "$BIN_DIR/visage"
fi
if [ -f apps/fonzie/fonzie ]; then
    install_rm apps/fonzie/fonzie "$BIN_DIR/fonzie"
fi
if [ -f apps/facade-wiz/facade-wiz ]; then
    install_rm apps/facade-wiz/facade-wiz "$BIN_DIR/facade-wiz"
    mkdir -p "$FACADE_HOME/apps/facade-wiz"
    cp apps/facade-wiz/facade-wiz.face "$FACADE_HOME/apps/facade-wiz/"
fi
if [ -f apps/facade-acme/facade-acme ]; then
    install_rm apps/facade-acme/facade-acme "$BIN_DIR/facade-acme"
fi
install_rm apps/facaderade/facaderade "$BIN_DIR/facaderade"
echo "  bins -> $BIN_DIR/"

# Seed face registry / default face / SDK (and groucho) now that $BIN_DIR is populated.
# Idempotent: preserves existing config, DB, and user's default face.
NO_SYS="${FACADE_NO_SYSTEMD:-0}"
[ "${FACADE_NO_RESTART:-0}" = "1" ] && NO_SYS=1
BIN_DIR="$BIN_DIR" FACADE_HOME="$FACADE_HOME" FACADE_NO_SYSTEMD="$NO_SYS" sh "$REPO/tools/setup.sh"

# --- migrate old face install dirs (one-time, idempotent) ---
# Pre-package layout scattered a face over three places: the package in
# $FACADE_HOME/lib/<face>/ (dandy only), shipped skins in lib/<face>/styles/,
# and Discover Styles' user copy in $FACADE_HOME/styles/<face>/. All fold
# into $FACADE_HOME/faces/<face>/ — the one styles dir the package owns.
# User-library files overlay last, but only when newer (user edits win;
# a newer shipped file is a package update and must not be clobbered).
echo "migrating old face dirs..."
for d in "$FACADE_HOME"/lib/*/; do
	[ -d "$d" ] || continue
	face=${d%/}; face=${face##*/}
	[ -d "$d/styles" ] || [ -f "$d/$face" ] || continue
	dest="$FACADE_HOME/faces/$face"
	mkdir -p "$dest"
	for f in "$d"/*; do
		[ -e "$f" ] || continue
		if [ "${f##*/}" = "styles" ]; then
			mkdir -p "$dest/styles"
			cp -rn "$f/." "$dest/styles/"
		else
			cp -rn "$f" "$dest/"
		fi
	done
	rm -rf "$d"
	echo "  lib/$face -> faces/$face"
done
for d in "$FACADE_HOME"/styles/*/; do
	[ -d "$d" ] || continue
	face=${d%/}; face=${face##*/}
	dest="$FACADE_HOME/faces/$face/styles"
	mkdir -p "$dest"
	cp -ru "$d/." "$dest/"
	rm -rf "$d"
	echo "  styles/$face -> faces/$face/styles"
done
rmdir "$FACADE_HOME/styles" 2>/dev/null || true

# --- install face packages ---
# A face is a package: binary + runtime assets + styles/, installed whole to
# $FACADE_HOME/faces/<face>/. ~/bin/<face> is only a symlink (PATH shim) —
# faces resolve assets via dirname(/proc/self/exe), which follows the symlink
# to the package dir. Dropping a bare binary into ~/bin gives a blank page
# (docroot would be ~/bin) and no styles/. styles/ installs no-clobber so
# user skin edits survive; ship new skins as new filenames.
echo "installing face packages..."
install_face() {
	src="$1"
	face=$(basename "$src")
	[ -x "$src/$face" ] || return 0
	dest="$FACADE_HOME/faces/$face"
	mkdir -p "$dest"
	for f in "$src"/*; do
		[ -f "$f" ] || continue
		case "${f##*/}" in
			*.c|*.cpp|*.h|*.o|*.md|Makefile) continue ;;
		esac
		rm -f "$dest/${f##*/}"
		cp "$f" "$dest/"
	done
	if [ -d "$src/styles" ]; then
		mkdir -p "$dest/styles"
		cp -rn "$src/styles/." "$dest/styles/"
	fi
	ln -sf "$dest/$face" "$BIN_DIR/$face"
	echo "  $face -> $dest (symlink $BIN_DIR/$face)"
}
for d in faces/*/ "$FACES_EXT"/*/; do
	[ -d "$d" ] || continue
	# facade-ctl is a CLI tool that lives in faces/, not a face package
	case "${d%/}" in *facade-ctl) continue ;; esac
	install_face "${d%/}"
done

# --- clean logs ---
echo "cleaning logs..."
rm -f "$FACADE_HOME"/log/*.log
echo "  logs cleaned"

# --- restart ---
# Never create a second facaded. systemctl --user often has no bus in agent
# shells (so start fails) but systemd's Restart=on-failure may already have
# brought one back — and `systemctl start` can return non-zero while still
# starting the unit, so `|| setsid` is how we used to double-spawn. Sequence:
# start via systemd if asked, wait, only setsid if still none, and keep
# whichever single instance showed up (prefer the one already running).
if [ "${FACADE_NO_RESTART:-0}" != "1" ]; then
	if pgrep -u "$(id -u)" -x facaded >/dev/null 2>&1; then
		echo "  facaded running (pid $(pgrep -u "$(id -u)" -x facaded))"
	else
		echo "starting facaded..."
		systemctl --user import-environment DISPLAY WAYLAND_DISPLAY 2>/dev/null || true
		systemctl --user start facaded 2>/dev/null || true
		sleep 1
		if ! pgrep -u "$(id -u)" -x facaded >/dev/null 2>&1; then
			LD_LIBRARY_PATH="$FACADE_HOME/lib" setsid "$BIN_DIR/facaded" </dev/null >/dev/null 2>&1 &
			sleep 1
		fi
		if pgrep -u "$(id -u)" -x facaded >/dev/null 2>&1; then
			echo "  facaded running (pid $(pgrep -u "$(id -u)" -x facaded))"
		else
			echo "  WARNING: facaded failed to start"
			echo "  check: $FACADE_HOME/log/facaded.log"
			exit 1
		fi
	fi
fi

echo "=== done ==="
