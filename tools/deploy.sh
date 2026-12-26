#!/bin/sh
# deploy.sh — deploy facade to a remote machine
#   deploy.sh user@host         deploy to remote via rsync
#   deploy.sh user@host --dev   deploy repo + build on remote
#
# Deploys: ~/bin/*, ~/.facade/lib/*, tools/setup.sh
# Preserves: remote config, db, i18n, blueprints
#
# Peer / multi-host demo (N6 note):
#   After deploy, set [transport] quic_* + [peers] on BOTH hosts
#   (see facade/doc/demo_peer.md and facade/doc/config.md).
#   Planned: tools/demo_remote.sh — wrap test/quic/test_net.sh with
#   PEER=quic://<host>:4433 N4_REMOTE=1 against a deploy target.
#   Not implemented yet; use the recipe above until then.
#   SSH as peer transport: deferred to committee (facade/doc/network.md N5).

set -e

if [ -z "$1" ]; then
	echo "usage: deploy.sh user@host [--dev]"
	echo ""
	echo "deploys facade binaries and libs to a remote machine."
	echo "the remote machine must have:"
	echo "  - gcc, make, sqlite3"
	echo "  - for --dev rebuilds: a sibling nng checkout (or set NNG_DIR)"
	echo "    runtime nng libs are shipped in facade/lib — no separate build needed"
	echo ""
	echo "if --dev, also syncs the repo so the remote can rebuild."
	echo ""
	echo "peer demo after deploy: facade/doc/demo_peer.md"
	exit 1
fi

TARGET="$1"
REPO="${REPO:-$(cd "$(dirname "$0")/.." && pwd)}"
FACADE_HOME="${FACADE_HOME:-$HOME/.facade}"
FACES_EXT="${FACES_EXT:-$REPO/../faces}"

echo "=== deploying to $TARGET ==="

# stop remote services first
echo "stopping remote services..."
ssh "$TARGET" "systemctl --user stop facaded 2>/dev/null; pkill -x facaded 2>/dev/null; pkill -x groucho 2>/dev/null; pkill -x veneer 2>/dev/null; pkill -x rapture 2>/dev/null; true"

# sync libs (facade/lib is the runtime home for facade + nng libs)
echo "syncing libs..."
rsync -az --delete \
	"$REPO"/facade/lib/ \
	"$TARGET":"$FACADE_HOME/lib/"

# sync binaries
echo "syncing binaries..."
mkdir -p ~/tmp/facade-deploy
cp "$REPO"/facade/src/broker/facaded      ~/tmp/facade-deploy/
cp "$REPO"/facade/src/squiz/squiz        ~/tmp/facade-deploy/
cp "$REPO"/facade/src/polyglot/polyglot  ~/tmp/facade-deploy/
cp "$REPO"/faces/veneer/veneer         ~/tmp/facade-deploy/
[ -f "$FACES_EXT/rapture/rapture" ] && cp "$FACES_EXT/rapture/rapture" ~/tmp/facade-deploy/ || true
[ -f "$FACES_EXT/cockpit/cockpit" ] && cp "$FACES_EXT/cockpit/cockpit" ~/tmp/facade-deploy/ || true
[ -f "$REPO"/apps/groucho/groucho ] && cp "$REPO"/apps/groucho/groucho ~/tmp/facade-deploy/
rsync -az ~/tmp/facade-deploy/ "$TARGET":~/bin/
rm -rf ~/tmp/facade-deploy
echo "  binaries -> $TARGET:~/bin/"

# sync app blueprints (.face files) to $FACADE_HOME/apps/
echo "syncing app blueprints..."
ssh "$TARGET" "mkdir -p $FACADE_HOME/apps/groucho $FACADE_HOME/apps/facade-wiz"
[ -f "$REPO"/apps/groucho/groucho-0.2.4.face ] && \
    rsync -az "$REPO"/apps/groucho/*.face "$TARGET":"$FACADE_HOME"/apps/groucho/ || true
[ -f "$REPO"/apps/facade-wiz/facade-wiz.face ] && \
    rsync -az "$REPO"/apps/facade-wiz/facade-wiz.face "$TARGET":"$FACADE_HOME"/apps/facade-wiz/ || true
echo "  .face -> $TARGET:$FACADE_HOME/apps/"

# sync face style skins to $FACADE_HOME/lib/<face>/styles/
echo "syncing face styles..."
for d in "$REPO"/faces/*/styles; do
	[ -d "$d" ] || continue
	face=${d##*/faces/}; face=${face%/styles}
	rsync -az "$d/" "$TARGET":"$FACADE_HOME"/lib/"$face"/styles/ 2>/dev/null || true
done
echo "  styles -> $TARGET:$FACADE_HOME/lib/<face>/styles/"

# Verify every shipped binary resolves its libs on the target (rpath +
# distro deps like GTK/sqlite3/libcrypto). Fails loudly on "not found" —
# a silent missing .so only shows up as a mystery crash mid-demo.
echo "checking remote library resolution (ldd)..."
if ! ssh "$TARGET" 'command -v ldd >/dev/null 2>&1 || { echo "WARNING: no ldd on remote — skipping" >&2; exit 0; }
rc=0
for b in facaded squiz polyglot veneer rapture cockpit groucho; do
	p="$HOME/bin/$b"
	[ -x "$p" ] || continue
	bad=$(ldd "$p" 2>/dev/null | grep "not found" || true)
	[ -z "$bad" ] && continue
	echo "MISSING DEPS: $b"
	echo "$bad"
	rc=1
done
exit $rc'; then
	echo "DEPLOY FAILED: unresolved libraries on $TARGET (see above)" >&2
	exit 1
fi
echo "  ldd: all clear"

# sync tools
echo "syncing tools..."
rsync -az "$REPO"/tools/ "$TARGET":~/dev/Facade/tools/ 2>/dev/null || true

# if --dev, sync repo
if [ "$2" = "--dev" ]; then
	echo "syncing repo..."
	rsync -az --exclude='.git' --exclude='test/tmp' \
		"$REPO"/ "$TARGET":"$REPO"/
fi

# run setup on remote (creates dirs, config, db if needed)
echo "running setup on remote..."
ssh "$TARGET" "FACADE_HOME=$FACADE_HOME sh $REPO/tools/setup.sh 2>/dev/null || true"

# start remote facaded
echo "starting remote facaded..."
ssh "$TARGET" "systemctl --user start facaded 2>/dev/null || { LD_LIBRARY_PATH=$FACADE_HOME/lib setsid ~/bin/facaded </dev/null >/dev/null 2>&1 & }; sleep 1; pgrep -x facaded && echo 'facaded running' || echo 'WARNING: facaded failed to start'"

echo "=== done ==="
