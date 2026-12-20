#!/bin/sh
# test.sh — run facade test suites
#   test.sh             run all tests
#   test.sh parse       parser tests only
#   test.sh i18n        i18n tests only
#   test.sh lifecycle   demo gate (20/20 V4 scenarios)
#   test.sh ctl         facade-ctl 5-case attach suite + var replay
#   test.sh c           installed-SDK pkg-config smoke test
#   test.sh python      python bindings
#   test.sh go          go bindings
#   test.sh calc        calculator demo (requires squiz + rapture)

REPO="${REPO:-$(cd "$(dirname "$0")/.." && pwd)}"
cd "$REPO"
PASS=0; FAIL=0; SKIP=0
TMPDIR="test/tmp"
mkdir -p "$TMPDIR"

run_test() {
	name="$1"; shift
	binary="$1"; shift
	printf "%-20s " "$name"
	if [ ! -f "$binary" ]; then
		echo "SKIP (not built)"
		SKIP=$((SKIP + 1))
		return
	fi
	# Run from the binary's dir — each test gets its own log/ and tmp/
	# 180s: lifecycle alone runs ~22s (20 V4 scenarios); ctl runs the
	# 13-case attach suite (~130s including case1 var-replay waits).
	bindir="$(dirname "$binary")"
	basedir="$(cd "$bindir" && pwd)"
	OUTPUT=$(cd "$basedir" && timeout 180 "./$(basename "$binary")" "$@" 2>&1)
	if [ $? -eq 0 ]; then
		echo "PASS"
		PASS=$((PASS + 1))
	else
		echo "FAIL"
		echo "$OUTPUT" | tail -10
		FAIL=$((FAIL + 1))
	fi
}

build_and_run() {
	name="$1"; shift
	dir="$1"; shift
	make -C "$dir" clean >/dev/null 2>&1
	if ! timeout 60 make -C "$dir" >/dev/null 2>&1; then
		printf "%-20s " "$name"
		echo "FAIL (build)"
		FAIL=$((FAIL + 1))
		return
	fi
	# Find the test binary
	binary="$(ls "$dir"/test_* "$dir"/*_test 2>/dev/null | head -1)"
	if [ -z "$binary" ]; then
		printf "%-20s " "$name"
		echo "SKIP (no test binary)"
		SKIP=$((SKIP + 1))
		return
	fi
	run_test "$name" "$binary"
}

case "${1:-all}" in
	all)
		build_and_run "parse" test/facaded_parse
		build_and_run "i18n" test/i18n
		build_and_run "store" test/facaded_store
		build_and_run "blueprint" test/blueprint
		build_and_run "cache" test/cache
		build_and_run "config" test/config
		build_and_run "golden" test/golden
		build_and_run "lifecycle" test/lifecycle
		build_and_run "ctl" test/ctl
		build_and_run "contracts" test/contracts
		build_and_run "c" test/c
		# lint: dedicated binary in facaded_parse dir (build_and_run picks first test_* only)
		printf "%-20s " "lint"
		if ! timeout 60 make -C test/facaded_parse test_lint >/dev/null 2>&1; then
			echo "FAIL (build)"
			FAIL=$((FAIL + 1))
		else
			OUTPUT=$(cd test/facaded_parse && ./test_lint 2>&1)
			if [ $? -eq 0 ]; then echo "PASS"; PASS=$((PASS + 1))
			else echo "FAIL"; echo "$OUTPUT" | tail -5; FAIL=$((FAIL + 1)); fi
		fi
		# python and go need specific runners
		printf "%-20s " "python"
		if ! command -v python3 >/dev/null 2>&1; then
			echo "SKIP (python3 not installed)"
			SKIP=$((SKIP + 1))
		elif [ -f test/python/test_bind.py ]; then
			if ! timeout 60 make -C bindings/python >/dev/null 2>&1; then
				echo "FAIL (build)"
				FAIL=$((FAIL + 1))
			else
				OUTPUT=$(cd test/python && \
					PYTHONPATH=../../bindings/python \
					LD_LIBRARY_PATH=../../facade/lib \
					python3 test_bind.py 2>&1)
				if [ $? -eq 0 ]; then echo "PASS"; PASS=$((PASS + 1))
				else echo "FAIL"; echo "$OUTPUT" | tail -5; FAIL=$((FAIL + 1)); fi
			fi
		else
			echo "SKIP (not built)"; SKIP=$((SKIP + 1))
		fi
		printf "%-20s " "go"
		if ! command -v go >/dev/null 2>&1; then
			echo "SKIP (go not installed)"
			SKIP=$((SKIP + 1))
		elif [ -f test/go/facade_test.go ]; then
			OUTPUT=$(cd test/go && \
				LD_LIBRARY_PATH=../../facade/lib \
				go test -v -count=1 . 2>&1)
			if [ $? -eq 0 ]; then echo "PASS"; PASS=$((PASS + 1))
			else echo "FAIL"; echo "$OUTPUT" | tail -5; FAIL=$((FAIL + 1)); fi
		else
			echo "SKIP (not built)"; SKIP=$((SKIP + 1))
		fi
		;;
	parse)
		build_and_run "parse" test/facaded_parse
		;;
	i18n)
		build_and_run "i18n" test/i18n
		;;
	store)
		build_and_run "store" test/facaded_store
		;;
	blueprint)
		build_and_run "blueprint" test/blueprint
		;;
	cache)
		build_and_run "cache" test/cache
		;;
	config)
		build_and_run "config" test/config
		;;
	golden)
		build_and_run "golden" test/golden
		;;
	lifecycle)
		build_and_run "lifecycle" test/lifecycle
		;;
	ctl)
		build_and_run "ctl" test/ctl
		;;
	contracts)
		build_and_run "contracts" test/contracts
		;;
	lint)
		printf "%-20s " "lint"
		if ! timeout 60 make -C test/facaded_parse test_lint >/dev/null 2>&1; then
			echo "FAIL (build)"
			FAIL=$((FAIL + 1))
		else
			OUTPUT=$(cd test/facaded_parse && ./test_lint 2>&1)
			if [ $? -eq 0 ]; then echo "PASS"; PASS=$((PASS + 1))
			else echo "FAIL"; echo "$OUTPUT" | tail -5; FAIL=$((FAIL + 1)); fi
		fi
		;;
	c)
		build_and_run "c" test/c
		;;
	python)
		printf "%-20s " "python"
		if [ -f test/python/test_bind.py ]; then
			if ! timeout 60 make -C bindings/python >/dev/null 2>&1; then
				echo "FAIL (build)"
				FAIL=$((FAIL + 1))
			else
				OUTPUT=$(cd test/python && \
					PYTHONPATH=../../bindings/python \
					LD_LIBRARY_PATH=../../facade/lib \
					python3 test_bind.py 2>&1)
				if [ $? -eq 0 ]; then echo "PASS"; PASS=$((PASS + 1))
				else echo "FAIL"; echo "$OUTPUT" | tail -5; FAIL=$((FAIL + 1)); fi
			fi
		else
			echo "SKIP (not built)"; SKIP=$((SKIP + 1))
		fi
		;;
	go)
		printf "%-20s " "go"
		if [ -f test/go/facade_test.go ]; then
			OUTPUT=$(cd test/go && \
				LD_LIBRARY_PATH=../../facade/lib \
				go test -v -count=1 . 2>&1)
			if [ $? -eq 0 ]; then echo "PASS"; PASS=$((PASS + 1))
			else echo "FAIL"; echo "$OUTPUT" | tail -5; FAIL=$((FAIL + 1)); fi
		else
			echo "SKIP (not built)"; SKIP=$((SKIP + 1))
		fi
		;;
	*)
		echo "usage: test.sh [all|parse|i18n|store|blueprint|cache|config|golden|lifecycle|ctl|contracts|lint|c|python|go]"
		exit 1
		;;
esac

echo ""
echo "results: $PASS passed, $FAIL failed, $SKIP skipped"
[ "$FAIL" -eq 0 ] || exit 1
