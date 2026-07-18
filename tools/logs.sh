#!/bin/sh
# logs.sh — view or clear facade log files
#   logs.sh                  tail all logs
#   logs.sh facaded          tail facaded log
#   logs.sh groucho          tail groucho log
#   logs.sh veneer           tail latest veneer log
#   logs.sh --clear          clear all logs

FACADE_HOME="${FACADE_HOME:-$HOME/.facade}"
LOG_DIR="$FACADE_HOME/log"

if [ "$1" = "--clear" ] || [ "$1" = "-c" ]; then
	rm -f "$LOG_DIR"/*.log
	rm -f ~/dev/tmp/veneer-*.log 2>/dev/null || true
	rm -f ~/dev/tmp/groucho.log 2>/dev/null || true
	echo "logs cleared"
	exit 0
fi

if [ -z "$1" ]; then
	echo "--- all logs ($LOG_DIR) ---"
	for f in "$LOG_DIR"/*.log; do
		[ -f "$f" ] || continue
		echo ""
		echo "=== $(basename "$f") ==="
		tail -20 "$f"
	done
	exit 0
fi

case "$1" in
	facaded)  tail -f "$LOG_DIR/facaded.log" ;;
	groucho)  tail -f "$LOG_DIR/groucho.log" ;;
	veneer)   L=$(ls -t ~/dev/tmp/veneer-*.log 2>/dev/null | head -1)
	          [ -n "$L" ] && tail -f "$L" || echo "no veneer logs" ;;
	rapture)  L=$(ls -t ~/dev/tmp/rapture-*.log 2>/dev/null | head -1)
	          [ -n "$L" ] && tail -f "$L" || echo "no rapture logs" ;;
	*)        echo "usage: logs.sh [facaded|groucho|veneer|rapture|--clear]" ;;
esac
