#!/bin/sh
# test.sh — run masque test suites
#   test.sh           run all tests
#   test.sh parse     parser tests only
#   test.sh i18n      i18n tests only
#   test.sh python    python bindings
#   test.sh go        go bindings
#   test.sh calc      calculator demo (requires squiz + rapture)

REPO="${REPO:-$HOME/dev/Masque}"
cd "$REPO"
PASS=0; FAIL=0; SKIP=0

run_test() {
	name="$1"; shift
	printf "%-20s " "$name"
	if [ ! -f "$1" ]; then
		echo "SKIP (not built)"
		SKIP=$((SKIP + 1))
		return
	fi
	OUTPUT=$("$@" 2>&1)
	if [ $? -eq 0 ]; then
		echo "PASS"
		PASS=$((PASS + 1))
	else
		echo "FAIL"
		echo "$OUTPUT" | tail -5
		FAIL=$((FAIL + 1))
	fi
}

run_test "parse" masque/tests/test_parse masque/tests/test_parse
run_test "i18n"  masque/tests/i18n/test_i18n masque/tests/i18n/test_i18n
run_test "python" python3 tests/python/test_bind.py
run_test "go"    go test -v -count=1 ./tests/go/

echo ""
echo "results: $PASS passed, $FAIL failed, $SKIP skipped"
[ "$FAIL" -eq 0 ] || exit 1
