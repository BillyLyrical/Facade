#!/bin/sh
# logs.sh — view or clear facade log files
#   logs.sh                  show last 20 lines of each log
#   logs.sh <name>           tail $FACADE_HOME/log/<name>.log
#   logs.sh --clear          clear $FACADE_HOME/log/*

FACADE_HOME="${FACADE_HOME:-$HOME/.facade}"
LOG_DIR="$FACADE_HOME/log"

if [ "$1" = "--clear" ] || [ "$1" = "-c" ]; then
	rm -f "$LOG_DIR"/*.log "$LOG_DIR"/*.log.* 2>/dev/null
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

L="$LOG_DIR/$1.log"
if [ -f "$L" ]; then
	tail -f "$L"
else
	echo "no log: $L"
	exit 1
fi
