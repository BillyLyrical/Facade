#!/bin/sh
# facade-setup — create $FACADE_HOME directory structure and default config

set -e

FACADE_HOME="${FACADE_HOME:-$HOME/.facade}"
BIN_DIR="${BIN_DIR:-$HOME/bin}"

echo "setting up $FACADE_HOME"

mkdir -p "$FACADE_HOME"/sock
mkdir -p "$FACADE_HOME"/db
mkdir -p "$FACADE_HOME"/log
mkdir -p "$FACADE_HOME"/lib
mkdir -p "$FACADE_HOME"/apps
# A face is a package: $FACADE_HOME/faces/<face>/ holds the binary, its
# assets, and styles/ (shipped on install, user-edited in place).
mkdir -p "$FACADE_HOME"/faces
mkdir -p "$FACADE_HOME"/certs
mkdir -p "$FACADE_HOME"/i18n

# Only write config if it doesn't already exist
if [ ! -f "$FACADE_HOME/config" ]; then
	cat > "$FACADE_HOME/config" <<EOF
[broker]
listen = unix://$FACADE_HOME/sock/facaded.sock
face_listen = unix://$FACADE_HOME/sock/face.sock
db_path = $FACADE_HOME/db/facade.db
blueprint_dir = $FACADE_HOME/apps

[prefs]
admin = groucho, fonzie

[face]
default = veneer
# font = /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
#
# Font recovery override (normally commented out):
# When uncommented, this single font overrides ALL font type resolution.
# Use this when the DB font_types table is corrupted or missing.
# Normal operation uses the DB for 9 individual font types (led, pixel,
# mono, sans, serif, display, small, cursive, system). This override
# forces all types to use one font — functional but not ideal.
font_size = 14
bg = #FFF8E8
surface = #FFFDF0
text = #8B5A00
text_dim = #A08050
border = #DAA520
accent = #B8860B
hover = #FFF0B4
pressed = #DAA520
sep = #DAA520
EOF
	echo "created $FACADE_HOME/config"
else
	echo "$FACADE_HOME/config already exists, skipping"
fi

# Pre-initialize DB (avoids glibc malloc corruption on fresh SQLite)
DB="$FACADE_HOME/db/facade.db"
if [ ! -s "$DB" ]; then
	sqlite3 "$DB" <<'SQL'
CREATE TABLE IF NOT EXISTS blueprints (
  app_identity TEXT NOT NULL, bp_name TEXT NOT NULL, file_path TEXT NOT NULL,
  checksum TEXT, face TEXT,
  created_at TEXT DEFAULT (datetime('now')),
  updated_at TEXT DEFAULT (datetime('now')),
  PRIMARY KEY (app_identity, bp_name)
);
CREATE TABLE IF NOT EXISTS faces (
  id TEXT PRIMARY KEY, path TEXT NOT NULL, name TEXT,
  capabilities_widget BLOB, capabilities_props BLOB,
  is_default INTEGER DEFAULT 0, created_at TEXT DEFAULT (datetime('now'))
);
CREATE TABLE IF NOT EXISTS logic_registrations (
  logic_name TEXT PRIMARY KEY, blueprint_name TEXT, blueprint_path TEXT,
  face_id TEXT, auto_launch INTEGER DEFAULT 0,
  created_at TEXT DEFAULT (datetime('now'))
);
CREATE TABLE IF NOT EXISTS user_prefs (
  face_id TEXT NOT NULL, key TEXT NOT NULL, value TEXT NOT NULL,
  PRIMARY KEY (face_id, key)
);
CREATE TABLE IF NOT EXISTS translations (
  source_lang TEXT NOT NULL, target_lang TEXT NOT NULL,
  source_string TEXT NOT NULL, target_string TEXT NOT NULL,
  is_global INTEGER DEFAULT 0,
  PRIMARY KEY (source_lang, target_lang, source_string)
);
CREATE TABLE IF NOT EXISTS i18n (
  symbol TEXT NOT NULL, language TEXT NOT NULL, output_string TEXT NOT NULL,
  PRIMARY KEY (symbol, language)
);
CREATE TABLE IF NOT EXISTS surfaces (
  surface_id INTEGER PRIMARY KEY, session_id INTEGER, app_name TEXT,
  blueprint_name TEXT, created_at TEXT DEFAULT (datetime('now')),
  last_used TEXT DEFAULT (datetime('now')), use_count INTEGER DEFAULT 1
);
CREATE TABLE IF NOT EXISTS recent_apps (
  logic_name TEXT, bp_name TEXT, face_id TEXT,
  created_at TEXT DEFAULT (datetime('now')),
  last_used TEXT DEFAULT (datetime('now')), use_count INTEGER DEFAULT 1
);
CREATE TABLE IF NOT EXISTS font_types (
  face TEXT, theme TEXT, app TEXT,
  type TEXT NOT NULL, font_path TEXT NOT NULL, font_name TEXT,
  PRIMARY KEY (face, theme, app, type)
);
CREATE TABLE IF NOT EXISTS styles (
  face_id TEXT NOT NULL, name TEXT NOT NULL, path TEXT NOT NULL,
  PRIMARY KEY (face_id, name)
);
SQL
	echo "initialized $DB"
else
	echo "$DB already exists, skipping init"
fi

# Seed default font types (9 standard types) if table is empty
EXISTING_FONTS=$(sqlite3 "$DB" "SELECT COUNT(*) FROM font_types;" 2>/dev/null || echo "0")
if [ "$EXISTING_FONTS" = "0" ]; then
	# Find best available font for each type via fontconfig
	SANS=$(fc-match 'sans-serif:style=Regular' --format='%{file}' 2>/dev/null || echo "")
	SERIF=$(fc-match 'serif:style=Regular' --format='%{file}' 2>/dev/null || echo "")
	MONO=$(fc-match 'monospace:style=Regular' --format='%{file}' 2>/dev/null || echo "")
	DISPLAY=$(fc-match 'sans-serif:style=Bold' --format='%{file}' 2>/dev/null || echo "$SANS")
	SYSTEM=$(fc-match 'system-ui:style=Regular' --format='%{file}' 2>/dev/null || echo "$SANS")
	CURSIVE=$(fc-match 'cursive:style=Regular' --format='%{file}' 2>/dev/null || echo "")
	SMALL=$(fc-match 'sans-serif:style=Light' --format='%{file}' 2>/dev/null || echo "$SANS")
	# Px fonts for LED/pixel, fall back to mono
	LED=$(fc-match 'Px ToshibaLCD' --format='%{file}' 2>/dev/null || echo "$MONO")
	PIXEL=$(fc-match 'Px ATI 8x8' --format='%{file}' 2>/dev/null || echo "$MONO")

	seed_font() {
		[ -n "$2" ] && sqlite3 "$DB" "INSERT OR IGNORE INTO font_types (face, theme, app, type, font_path, font_name) VALUES (NULL, NULL, NULL, '$1', '$2', '$3');"
	}
	seed_font "sans"    "$SANS"    "Sans"
	seed_font "serif"   "$SERIF"   "Serif"
	seed_font "mono"    "$MONO"    "Mono"
	seed_font "display" "$DISPLAY" "Display"
	seed_font "system"  "$SYSTEM"  "System"
	seed_font "cursive" "$CURSIVE" "Cursive"
	seed_font "small"   "$SMALL"   "Small"
	seed_font "led"     "$LED"     "LED"
	seed_font "pixel"   "$PIXEL"   "Pixel"
	echo "seeded 9 default font types"
fi

# Seed faces from $BIN_DIR. INSERT OR IGNORE so a re-run — or a face that was
# only installed after the first run — adds missing rows without touching
# the user's existing default choice.
if [ -d "$BIN_DIR" ]; then
	EXISTING=$(sqlite3 "$DB" "SELECT COUNT(*) FROM faces;" 2>/dev/null || echo "0")
	for fac in veneer flintlock dandy trinket pewter; do
		if [ -x "$BIN_DIR/$fac" ]; then
			sqlite3 "$DB" "INSERT OR IGNORE INTO faces (id, path, name, is_default) VALUES ('$fac', '$BIN_DIR/$fac', '$fac', 0);"
		fi
	done
	# Pick a default only on the first seed, so later runs keep the user's pick.
	if [ "$EXISTING" = "0" ]; then
		DEFAULT_FAC=""
		for fac in veneer flintlock dandy trinket pewter; do
			if [ -x "$BIN_DIR/$fac" ]; then
				DEFAULT_FAC="$BIN_DIR/$fac"
				break
			fi
		done
		if [ -n "$DEFAULT_FAC" ]; then
			sqlite3 "$DB" "UPDATE faces SET is_default = 1 WHERE path = '$DEFAULT_FAC';"
			if [ -f "$FACADE_HOME/config" ]; then
				sed -i "s|^default =.*|default = $DEFAULT_FAC|" "$FACADE_HOME/config"
			fi
		fi
		echo "seeded faces from $BIN_DIR"
	fi
fi

# Bootstrap groucho admin app (blueprint + logic registration)
# Create stable symlink if old identity=hash directory exists
if [ -d "$FACADE_HOME/apps" ]; then
	for d in "$FACADE_HOME"/apps/groucho=*/; do
		[ -d "$d" ] || continue
		OLD_ID="$(basename "$d")"
		if [ "$OLD_ID" != "groucho" ] && [ ! -e "$FACADE_HOME/apps/groucho" ]; then
			ln -sfn "$FACADE_HOME/apps/$OLD_ID" "$FACADE_HOME/apps/groucho"
			echo "created symlink: apps/groucho -> apps/$OLD_ID"
		fi
	done
fi

# Bootstrap groucho in DB if not registered
if [ -d "$FACADE_HOME/apps/groucho" ]; then
	# Prefer groucho.face — `ls *.face` sorts groucho-app-edit.face first.
	GROUCHO_BP="$FACADE_HOME/apps/groucho/groucho.face"
	[ -f "$GROUCHO_BP" ] || GROUCHO_BP=$(ls "$FACADE_HOME/apps/groucho/"*.face 2>/dev/null | head -1)
	if [ -n "$GROUCHO_BP" ]; then
		EXISTING_G=$(sqlite3 "$DB" "SELECT COUNT(*) FROM logic_registrations WHERE logic_name='groucho';" 2>/dev/null || echo "0")
		if [ "$EXISTING_G" = "0" ]; then
			BP_NAME=$(basename "$GROUCHO_BP" .face)
			sqlite3 "$DB" "INSERT INTO logic_registrations (logic_name, blueprint_name, blueprint_path, face_id) VALUES ('groucho', '$BP_NAME', '$GROUCHO_BP', 'veneer');"
			sqlite3 "$DB" "INSERT OR IGNORE INTO blueprints (app_identity, bp_name, file_path, face) VALUES ('groucho', '$BP_NAME', '$GROUCHO_BP', 'veneer');"
			echo "bootstrapped groucho: $BP_NAME on veneer"
		fi
	fi
fi

# Install libs to $FACADE_HOME/lib (RPATH on binaries points here)
# nng: `make nng` stages the libs into facade/lib — that's the source of
# truth (fall back to an older sibling build if the staging hasn't run).
REPO_DIR="$(cd "$(dirname "$0")/.." && pwd)"
NNG_SRC="$REPO_DIR/facade/lib"
if ! ls "$NNG_SRC"/libnng.so* >/dev/null 2>&1; then
	NNG_SRC="${NNG_BUILD:-$REPO_DIR/../nng/build}"
fi
if ls "$NNG_SRC"/libnng.so* >/dev/null 2>&1; then
	for f in "$NNG_SRC"/libnng.so*; do
		[ -e "$f" ] && cp -u "$f" "$FACADE_HOME/lib/"
	done
	echo "installed nng libs"
else
	echo "warning: nng libs not found — run 'make nng' first"
fi

SRC_LIB="${SRC_LIB:-$REPO_DIR/facade/lib}"
if ls "$SRC_LIB"/libfacade-*.so.[0-9]* >/dev/null 2>&1; then
	for f in "$SRC_LIB"/libfacade-*.so.[0-9]*; do
		[ -f "$f" ] && cp -u "$f" "$FACADE_HOME/lib/"
	done
	rm -f "$FACADE_HOME/lib/libfacade-bind.so" \
	      "$FACADE_HOME/lib/libfacade-face.so" \
	      "$FACADE_HOME/lib/libfacade-broker.so"
	echo "installed facade libs"
else
	echo "note: facade libs not built yet (run tools/update.sh to build and install)"
fi

# Install C SDK headers + pkg-config so third-party faces/apps can build
# via `pkg-config --cflags --libs facade-face` (no source-tree path needed).
if [ -f "$REPO_DIR/bindings/c/Makefile" ]; then
	if make -C "$REPO_DIR/bindings/c" install PREFIX="$FACADE_HOME" >/dev/null 2>&1; then
		echo "installed facade C SDK (headers + pkg-config) -> $FACADE_HOME"
	else
		echo "warning: C SDK install failed (bindings/c)"
	fi
fi

# Install systemd user service
if [ "${FACADE_NO_SYSTEMD:-0}" != "1" ] && { [ "$FACADE_HOME" = "$HOME/.facade" ] || [ "$FACADE_HOME" = "${HOME}/.facade" ]; }; then
	SVC_DIR="$HOME/.config/systemd/user"
	mkdir -p "$SVC_DIR"
	REPO_DIR="$(cd "$(dirname "$0")/.." && pwd)"
	SRC_SVC="$REPO_DIR/facade/facaded.service"
	if [ -f "$SRC_SVC" ]; then
		cp "$SRC_SVC" "$SVC_DIR/facaded.service"
		if command -v systemctl >/dev/null 2>&1; then
			systemctl --user daemon-reload 2>/dev/null || true
			systemctl --user import-environment DISPLAY WAYLAND_DISPLAY XDG_RUNTIME_DIR 2>/dev/null || true
			echo "installed systemd service (run: systemctl --user enable --now facaded)"
		fi
	else
		# Was silent when this file was still named masqued.service —
		# bootstrap looked green while facaded could never run under systemd.
		echo "warning: $SRC_SVC missing — facaded will not run under systemd"
	fi
fi

# Migrate old FNV-1a 5-hex identity dirs/DB rows to SHA-256 8-hex (identity_hash.h).
# Recomputes from ~/bin/{name} — skip if binary missing (warn). Idempotent.
# facade-identity lives in tools/ (build on demand); optional ~/bin install.
ID_TOOL="$REPO_DIR/tools/facade-identity"
if [ ! -x "$ID_TOOL" ]; then
	if make -C "$REPO_DIR/tools" facade-identity >/dev/null 2>&1; then
		:
	elif [ -x "$HOME/bin/facade-identity" ]; then
		ID_TOOL="$HOME/bin/facade-identity"
	else
		ID_TOOL=""
		echo "identity migrate: facade-identity not built — run make -C tools"
	fi
fi
if [ -n "$ID_TOOL" ] && [ -x "$ID_TOOL" ] && [ -d "$FACADE_HOME/apps" ]; then
	migrated=0
	for d in "$FACADE_HOME"/apps/*=*; do
		[ -d "$d" ] || continue
		old_id="$(basename "$d")"
		# Skip non name=hash forms (name=manual etc.) and already-migrated 8-hex
		old_hash="${old_id#*=}"
		case "$old_hash" in
			*[!0-9a-f]*|'') continue ;;  # not hex
		esac
		if [ "${#old_hash}" = "8" ]; then
			# Could be new format — recompute and compare to detect stale FNV
			# that happened to be 8 hex (old was always 5, so 8 ⇒ already new)
			continue
		fi
		name="${old_id%%=*}"
		bin=""
		for cand in "$HOME/bin/$name" "$BIN_DIR/$name"; do
			[ -x "$cand" ] && bin="$cand" && break
		done
		if [ -z "$bin" ]; then
			echo "identity migrate: skip $old_id (no ~/bin/$name)"
			continue
		fi
		new_id="$("$ID_TOOL" "$bin")" || continue
		[ "$new_id" = "$old_id" ] && continue
		target="$FACADE_HOME/apps/$new_id"
		if [ -e "$target" ]; then
			echo "identity migrate: $old_id → $new_id already exists, merging"
			# Prefer keeping existing new dir; move contents if old has extras
			cp -an "$d"/. "$target"/ 2>/dev/null || true
		else
			mv "$d" "$target"
		fi
		# Point short-name symlinks at the new dir
		if [ -L "$FACADE_HOME/apps/$name" ]; then
			ln -sfn "$new_id" "$FACADE_HOME/apps/$name"
		fi
		# Rewrite DB app_identity columns
		if [ -f "$DB" ]; then
			for tbl in blueprints style_prefs cache_entries i18n; do
				sqlite3 "$DB" "UPDATE $tbl SET app_identity='$new_id' WHERE app_identity='$old_id';" 2>/dev/null || true
			done
		fi
		echo "identity migrate: $old_id → $new_id"
		migrated=$((migrated + 1))
	done
	if [ "$migrated" -gt 0 ]; then
		echo "migrated $migrated app identity dir(s) to sha256/8-hex"
	fi
fi

echo "done"
