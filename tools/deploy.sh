#!/bin/sh
# deploy.sh — deploy masque to a remote machine
#   deploy.sh user@host         deploy to remote via rsync
#   deploy.sh user@host --dev   deploy repo + build on remote
#
# Deploys: ~/bin/*, ~/.masque/lib/*, tools/setup.sh
# Preserves: remote config, db, i18n, blueprints

set -e

if [ -z "$1" ]; then
	echo "usage: deploy.sh user@host [--dev]"
	echo ""
	echo "deploys masque binaries and libs to a remote machine."
	echo "the remote machine must have:"
	echo "  - gcc, make, sqlite3"
	echo "  - nng built at ~/dev/nng/build (or set NNG_BUILD on remote)"
	echo ""
	echo "if --dev, also syncs the repo so the remote can rebuild."
	exit 1
fi

TARGET="$1"
REPO="${REPO:-$HOME/dev/Masque}"
MASQUE_HOME="${MASQUE_HOME:-$HOME/.masque}"

echo "=== deploying to $TARGET ==="

# stop remote services first
echo "stopping remote services..."
ssh "$TARGET" "systemctl --user stop masqued 2>/dev/null; pkill -x masqued 2>/dev/null; pkill -x groucho 2>/dev/null; pkill -x veneer 2>/dev/null; pkill -x rapture 2>/dev/null; true"

# sync libs
echo "syncing libs..."
rsync -az --delete \
	"$REPO"/masque/lib/libmasque-*.so* \
	"$TARGET":"$MASQUE_HOME/lib/"

# sync binaries
echo "syncing binaries..."
mkdir -p ~/tmp/masque-deploy
cp "$REPO"/masque/src/masqued/masqued    ~/tmp/masque-deploy/
cp "$REPO"/masque/src/squiz/squiz        ~/tmp/masque-deploy/
cp "$REPO"/masque/src/polyglot/polyglot  ~/tmp/masque-deploy/
cp "$REPO"/facades/veneer/veneer         ~/tmp/masque-deploy/
cp "$REPO"/facades/rapture/rapture       ~/tmp/masque-deploy/
[ -f "$REPO"/apps/groucho/groucho ] && cp "$REPO"/apps/groucho/groucho ~/tmp/masque-deploy/
rsync -az ~/tmp/masque-deploy/ "$TARGET":~/bin/
rm -rf ~/tmp/masque-deploy
echo "  binaries -> $TARGET:~/bin/"

# sync tools
echo "syncing tools..."
rsync -az "$REPO"/tools/ "$TARGET":~/dev/Masque/tools/ 2>/dev/null || true

# if --dev, sync repo
if [ "$2" = "--dev" ]; then
	echo "syncing repo..."
	rsync -az --exclude='.git' --exclude='tests/tmp' \
		"$REPO"/ "$TARGET":"$REPO"/
fi

# run setup on remote (creates dirs, config, db if needed)
echo "running setup on remote..."
ssh "$TARGET" "MASQUE_HOME=$MASQUE_HOME sh $REPO/tools/setup.sh 2>/dev/null || true"

# start remote masqued
echo "starting remote masqued..."
ssh "$TARGET" "systemctl --user start masqued 2>/dev/null || { LD_LIBRARY_PATH=$MASQUE_HOME/lib setsid ~/bin/masqued </dev/null >/dev/null 2>&1 & }; sleep 1; pgrep -x masqued && echo 'masqued running' || echo 'WARNING: masqued failed to start'"

echo "=== done ==="
