#!/bin/sh
# logs.sh — view or clear masque log files
#   logs.sh                  tail all logs
#   logs.sh masqued          tail masqued log
#   logs.sh groucho          tail groucho log
#   logs.sh veneer           tail latest veneer log
#   logs.sh --clear          clear all logs

MASQUE_HOME="${MASQUE_HOME:-$HOME/.masque}"
LOG_DIR="$MASQUE_HOME/log"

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
	masqued)  tail -f "$LOG_DIR/masqued.log" ;;
	groucho)  tail -f "$LOG_DIR/groucho.log" ;;
	veneer)   L=$(ls -t ~/dev/tmp/veneer-*.log 2>/dev/null | head -1)
	          [ -n "$L" ] && tail -f "$L" || echo "no veneer logs" ;;
	rapture)  L=$(ls -t ~/dev/tmp/rapture-*.log 2>/dev/null | head -1)
	          [ -n "$L" ] && tail -f "$L" || echo "no rapture logs" ;;
	*)        echo "usage: logs.sh [masqued|groucho|veneer|rapture|--clear]" ;;
esac
