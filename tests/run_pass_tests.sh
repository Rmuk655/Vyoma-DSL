#!/usr/bin/env bash
# Single-pass tests with vyoma-opt on emitted MLIR.
# usage: run_pass_tests.sh [-b path/to/vyoma-opt]
# tests/passes/{pass,xfail}/NAME.mlir + NAME.flags (vyoma-opt flags) + NAME.check
# check directives as in run_optimization_tests.sh (+regex, -regex, <A|B).
# xfail: what the plan promises; a driver error or crash counts as "not holding".
set -u
OPT=./build-backend/vyoma-opt
[ "${1:-}" = "-b" ] && OPT=$2
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
[ -x "$OPT" ] || { echo "no binary $OPT"; exit 2; }
pass=0; fail=0; xf=0; out=$(mktemp)
holds() { local bad=0 line k a b la lb
  while IFS= read -r line; do k=${line:0:1}; line=${line:1}
    case $k in
      '#'|'') ;;
      +) grep -Eq -- "$line" "$1" || bad=$((bad+1)) ;;
      -) grep -Eq -- "$line" "$1" && bad=$((bad+1)) ;;
      '<') a=${line%%|*}; b=${line#*|}; b=${b%>}
         la=$(grep -nEm1 -- "$a" "$1" | cut -d: -f1); lb=$(grep -nEm1 -- "$b" "$1" | cut -d: -f1)
         { [ -n "$la" ] && [ -n "$lb" ] && [ "$la" -lt "$lb" ]; } || bad=$((bad+1)) ;;
    esac
  done < "$2"; echo $bad; }
for m in tests/passes/{pass,xfail}/*.mlir; do
  [ -f "$m" ] || continue
  kind=$(basename "$(dirname "$m")"); base=${m%.mlir}
  # shellcheck disable=SC2046
  timeout 30 "$OPT" $(cat "$base.flags") "$m" > "$out" 2>/dev/null; rc=$?
  if [ $rc -ne 0 ]; then bad=1; else bad=$(holds "$out" "$base.check"); fi
  case $kind in
    xfail) if [ "$bad" -eq 0 ]; then echo "XPASS (promote to pass/) $m"; fail=$((fail+1)); else echo "XFAIL (known gap, rc=$rc) $m"; xf=$((xf+1)); fi ;;
    *)     if [ "$bad" -eq 0 ]; then echo "PASS $m"; pass=$((pass+1)); else echo "FAIL (rc=$rc) $m"; fail=$((fail+1)); fi ;;
  esac
done
rm -f "$out"
echo "------------------------------------------"
echo "passed $pass, failed $fail, known gaps (xfail) $xf"
[ $fail -eq 0 ] && echo "all tests passed"
[ $fail -eq 0 ]
