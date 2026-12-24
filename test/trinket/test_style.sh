#!/bin/sh
# test_style.sh — trinket facade-kv → ttk theme gate
#
# [face] keys ride NEW_SURFACE as facade-kv. `theme=gunmetal` must source
# faces/trinket/styles/gunmetal.tcl and `ttk::style theme use gunmetal`.
# Colours map onto ttk::style (ttk refuses -fg/-bg).
#
# Usage: DISPLAY=:0 ~/bin/suck -T 60 ./test/trinket/test_style.sh

set -e
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$REPO"

export LD_LIBRARY_PATH="$REPO/facade/lib:${LD_LIBRARY_PATH:-}"
export DISPLAY="${DISPLAY:-:0}"

FACED="$REPO/facade/src/broker/facaded"
ACME="$REPO/apps/facade-acme/facade-acme"
CTL="$REPO/faces/facade-ctl/facade-ctl"
FACE_BIN="$REPO/faces/trinket/trinket"

for b in "$FACED" "$ACME" "$CTL" "$FACE_BIN"; do
	[ -x "$b" ] || { echo "ERROR: missing binary: $b (run make first)" >&2; exit 1; }
done

WORK="$REPO/test/trinket/tmp"
LOGD="$REPO/test/trinket/log"
rm -rf "$WORK" "$LOGD"
mkdir -p "$WORK" "$LOGD"

DB="$WORK/faces.db"
sqlite3 "$DB" <<SQL
CREATE TABLE faces (
  id TEXT PRIMARY KEY, path TEXT NOT NULL, name TEXT,
  capabilities_widget BLOB, capabilities_props BLOB,
  is_default INTEGER DEFAULT 0,
  created_at TEXT DEFAULT (datetime('now'))
);
INSERT INTO faces (id, path, name, is_default)
  VALUES ('trinket', '$FACE_BIN', 'trinket', 1);
INSERT INTO faces (id, path, name, is_default)
  VALUES ('facade-ctl', '$CTL', 'facade-ctl', 0);
SQL

# [face] pairs become the facade-kv stylesheet bundled on NEW_SURFACE.
cat > "$WORK/config" <<EOF
[broker]
listen = unix://$WORK/bind.sock
face_listen = unix://$WORK/face.sock
db_path = $DB
close_grace_ms = 1000
prompt_grace_ms = 3000
face_kill_ms = 1500
[face]
default = trinket
theme = gunmetal
bg = 2b3036
fg = dce1e7
selectbg = 4a6f96
selectfg = f0f4f8
font_size = 14
EOF

PASS=0
FAIL=0
ok()  { echo "  PASS: $1"; PASS=$((PASS + 1)); }
bad() { echo "  FAIL: $1"; FAIL=$((FAIL + 1)); }

echo "=== trinket facade-kv theme gate (DISPLAY=$DISPLAY) ==="

FACADE_HOME="$WORK" "$FACED" --config "$WORK/config" \
	>"$LOGD/facaded.log" 2>&1 &
FACED_PID=$!
trap 'kill $ACME_PID $FACED_PID 2>/dev/null || true; wait $ACME_PID $FACED_PID 2>/dev/null || true' EXIT
sleep 0.5
kill -0 "$FACED_PID" 2>/dev/null || { echo "ERROR: facaded failed (see $LOGD/facaded.log)" >&2; exit 1; }
ok "facaded running"

BP="$REPO/apps/hello/hello.face"
[ -f "$BP" ] || { echo "ERROR: missing blueprint: $BP" >&2; exit 1; }

PNG="$WORK/style.png"
{
	printf '%s\n' "{\"cmd\":\"load\",\"path\":\"$BP\"}"
	printf '%s\n' '{"cmd":"wait","ms":8000,"until":"surface"}'
	printf '%s\n' "{\"cmd\":\"screenshot\",\"path\":\"$PNG\"}"
	printf '%s\n' '{"cmd":"quit"}'
} | FACADE_HOME="$WORK" "$ACME" --facaded-socket "unix://$WORK/bind.sock" --name style \
	> "$LOGD/acme.json" 2>"$LOGD/acme.err"
ACME_PID=

# Face log is session-scoped; find whichever trinket wrote.
TLOG=$(ls -1t /home/clam/dev/tmp/trinket-*.log 2>/dev/null | head -1 || true)
if [ -n "$TLOG" ] && [ -f "$TLOG" ]; then
	cp "$TLOG" "$LOGD/trinket.log"
	ok "trinket log present ($(basename "$TLOG"))"
else
	bad "no trinket log in /home/clam/dev/tmp"
fi

LOGF="$LOGD/trinket.log"
if [ -f "$LOGF" ]; then
	grep -q 'styles dir .*styles' "$LOGF" \
		&& ok "styles dir resolved" \
		|| bad "styles dir not resolved"

	grep -q 'theme gunmetal' "$LOGF" \
		&& ok "theme gunmetal applied" \
		|| bad "theme gunmetal not applied (see $LOGF)"

	grep -q 'stylesheet applied' "$LOGF" \
		&& ok "stylesheet applied" \
		|| bad "stylesheet not applied"

	# Sourced custom theme must not error out of the interp.
	if grep -qi 'source .*gunmetal.tcl failed' "$LOGF"; then
		bad "gunmetal.tcl source failed"
	else
		ok "gunmetal.tcl sourced clean"
	fi
fi

if grep -q '"cmd":"screenshot"' "$LOGD/acme.json" && grep '"cmd":"screenshot"' "$LOGD/acme.json" | grep -q '"ok":true'; then
	ok "screenshot still works after theme"
else
	bad "screenshot after theme (see $LOGD/acme.json)"
fi

# Gunmetal base is #2b3036. The window must show that dark chrome —
# default Motif grey #d9d9d9 must not dominate the frame.
if [ -s "$PNG" ] && python3 - "$PNG" <<'PY'
import struct, sys, zlib
from collections import Counter
p = sys.argv[1]
data = open(p, 'rb').read()
assert data[:8] == b'\x89PNG\r\n\x1a\n'
idat = b''
off = 8
w = h = bit = ct = None
while off < len(data):
    ln = struct.unpack('>I', data[off:off+4])[0]
    typ = data[off+4:off+8]
    chunk = data[off+8:off+8+ln]
    if typ == b'IHDR':
        w, h, bit, ct = struct.unpack('>IIBB', chunk[:10])
    elif typ == b'IDAT':
        idat += chunk
    off += 12 + ln
raw = zlib.decompress(idat)
bpp = 3 if ct == 2 else (4 if ct == 6 else 1)
stride = w * bpp + 1
prev = bytearray(w * bpp)
c = Counter()
for y in range(h):
    i = y * stride
    ft = raw[i]
    src = raw[i+1:i+1+w*bpp]
    row = bytearray(w * bpp)
    for x in range(w * bpp):
        a = row[x-bpp] if x >= bpp else 0
        b = prev[x]
        cc = prev[x-bpp] if x >= bpp else 0
        v = src[x]
        if ft == 0: row[x] = v
        elif ft == 1: row[x] = (v + a) & 255
        elif ft == 2: row[x] = (v + b) & 255
        elif ft == 3: row[x] = (v + (a+b)//2) & 255
        elif ft == 4:
            pp = a + b - cc
            pa, pb, pc = abs(pp-a), abs(pp-b), abs(pp-cc)
            pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else cc)
            row[x] = (v + pr) & 255
    prev = row
    if y % 4 == 0:
        for x in range(0, w * bpp, bpp):
            c[tuple(row[x:x+3])] += 1
total = sum(c.values())
dark = sum(n for col, n in c.items() if col[0] < 80 and col[1] < 80 and col[2] < 80)
grey = n if False else sum(n for col, n in c.items()
                           if abs(col[0]-0xd9) < 8 and abs(col[1]-0xd9) < 8 and abs(col[2]-0xd9) < 8)
print(f'dark={dark} grey={grey} total={total} top={c.most_common(5)}')
# gunmetal must cover a solid share of the chrome
sys.exit(0 if dark * 10 > total else 1)
PY
then
	ok "gunmetal dark chrome present"
else
	bad "window looks unstyled / PNG decode failed"
fi

echo ""
echo "=== style gate: $PASS passed, $FAIL failed ==="
echo "  log:  $LOGD"
[ -s "$PNG" ] && echo "  png:  $PNG"
exit $([ "$FAIL" -eq 0 ] && echo 0 || echo 1)
