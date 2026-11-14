#!/usr/bin/env bash
# Pipeline-effect tests for the Vyoma optimizations (O1-O8).
# usage: run_optimization_tests.sh [-b path/to/vyoma]   (backend build required)
# Each tests/optimizations/O<N>/{pass,fail,xfail}/NAME.vy has NAME.check and an optional
# NAME.flags (extra vyoma flags); O8 tests always get --parallel (the pass is off by default):
#   +REGEX   must match somewhere in `vyoma --no-ast-opt --emit-opt-mlir` output
#   -REGEX   must not match
#   <A|B     first line matching A comes before first line matching B
#   # ...    comment
# pass/fail: every directive must hold. xfail: documented plan gap, the directives
# are what the plan promises; the test passes while they do NOT all hold and
# reports XPASS (fail) once they do, so the test gets promoted.
set -u
BIN=./build-backend/vyoma
[ "${1:-}" = "-b" ] && BIN=$2
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
[ -x "$BIN" ] || { echo "no binary $BIN"; exit 2; }
pass=0; fail=0; xf=0
holds() {  # $1 = mlir file, $2 = check file; echo number of violated directives
  local bad=0 line k a b la lb
  while IFS= read -r line; do
    k=${line:0:1}; line=${line:1}
    case $k in
      '#'|'') ;;
      +) grep -Eq -- "$line" "$1" || bad=$((bad+1)) ;;
      -) grep -Eq -- "$line" "$1" && bad=$((bad+1)) ;;
      '<') a=${line%%|*}; b=${line#*|}
         la=$(grep -nEm1 -- "$a" "$1" | cut -d: -f1); lb=$(grep -nEm1 -- "$b" "$1" | cut -d: -f1)
         { [ -n "$la" ] && [ -n "$lb" ] && [ "$la" -lt "$lb" ]; } || bad=$((bad+1)) ;;
    esac
  done < "$2"
  echo $bad
}
out=$(mktemp)
for vy in tests/optimizations/O*/{pass,fail,xfail}/*.vy; do
  [ -f "$vy" ] || continue
  chk=${vy%.vy}.check; kind=$(basename "$(dirname "$vy")")
  flags=""; [ -f "${vy%.vy}.flags" ] && flags=$(cat "${vy%.vy}.flags")
  case $vy in tests/optimizations/O8/*) flags="--parallel $flags" ;; esac
  # shellcheck disable=SC2086
  if ! timeout 30 "$BIN" --no-ast-opt --emit-opt-mlir $flags "$vy" > "$out" 2>/dev/null; then
    echo "FAIL (driver error) $vy"; fail=$((fail+1)); continue; fi
  bad=$(holds "$out" "$chk")
  case $kind in
    xfail) if [ "$bad" -eq 0 ]; then echo "XPASS (promote to pass/) $vy"; fail=$((fail+1))
           else echo "XFAIL (known gap) $vy"; xf=$((xf+1)); fi ;;
    *)     if [ "$bad" -eq 0 ]; then echo "PASS $vy"; pass=$((pass+1))
           else echo "FAIL ($bad directive(s)) $vy"; fail=$((fail+1)); fi ;;
  esac
done
rm -f "$out"
echo "------------------------------------------"
echo "passed $pass, failed $fail, known gaps (xfail) $xf"
[ "$fail" -eq 0 ] && echo "all tests passed"
[ "$fail" -eq 0 ]
