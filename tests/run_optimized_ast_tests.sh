#!/usr/bin/env bash
# Golden tests for AST optimization.
set -u

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BIN="${VYOMA:-$HERE/../build/vyoma}"
QUIET=0

while getopts "b:qh" opt; do
  case "$opt" in
    b) BIN="$OPTARG" ;;
    q) QUIET=1 ;;
    *) echo "Usage: $0 [-b path/to/vyoma] [-q] [name-filter]"; exit 2 ;;
  esac
done
shift $((OPTIND - 1))
FILTER="${1:-}"

if [ ! -x "$BIN" ]; then
  echo "error: compiler not found: $BIN" >&2
  exit 2
fi

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
passed=0
failed=0

run_case() {
  local kind="$1" name="$2"
  local vy="$HERE/optimized-ast/$kind/vy/$name.vy"
  local exp="$HERE/optimized-ast/$kind/expected/$name.expected"
  local out="$TMP/$name.out" err="$TMP/$name.err"
  local rc

  if [ ! -f "$exp" ]; then
    echo "FAIL $kind/$name (missing expected file: $exp)"
    failed=$((failed + 1))
    return
  fi

  if [[ "$name" == combined_* ]]; then
    timeout 10 "$BIN" --dump-combined-optimized-ast "$vy" >"$out" 2>"$err"
  elif [[ "$name" == constant_propagation* ]]; then
    timeout 10 "$BIN" --dump-constant-propagated-ast "$vy" >"$out" 2>"$err"
  elif [[ "$name" == typed_noopt_* ]]; then
    timeout 10 "$BIN" --dump-typed-ast --no-ast-opt "$vy" >"$out" 2>"$err"
  elif [[ "$name" == typed_* ]]; then
    timeout 10 "$BIN" --dump-typed-ast "$vy" >"$out" 2>"$err"
  else
    timeout 10 "$BIN" --dump-optimized-ast "$vy" >"$out" 2>"$err"
  fi
  rc=$?

  if [ "$kind" = "pass" ]; then
    if [ "$rc" -eq 0 ] && cmp -s "$exp" "$out"; then
      passed=$((passed + 1))
      [ "$QUIET" -eq 0 ] && echo "PASS $kind/$name"
    else
      echo "FAIL $kind/$name (expected successful compilation and matching AST)"
      [ "$QUIET" -eq 0 ] && diff -u "$exp" "$out" | head -n 60
      [ "$QUIET" -eq 0 ] && cat "$err"
      failed=$((failed + 1))
    fi
  else
    if [ "$rc" -ne 0 ] && cmp -s "$exp" "$err"; then
      passed=$((passed + 1))
      [ "$QUIET" -eq 0 ] && echo "PASS $kind/$name"
    else
      echo "FAIL $kind/$name (expected failure and matching stderr)"
      [ "$QUIET" -eq 0 ] && diff -u "$exp" "$err" | head -n 60
      failed=$((failed + 1))
    fi
  fi
}

for kind in pass fail; do
  for vy in "$HERE"/optimized-ast/"$kind"/vy/*.vy; do
    [ -e "$vy" ] || continue
    name="$(basename "$vy" .vy)"
    case "$name" in
      *"$FILTER"*) run_case "$kind" "$name" ;;
    esac
  done
done

echo "------------------------------------------"
echo "passed $passed / $((passed + failed))"
[ "$failed" -eq 0 ] || exit 1
echo "all tests passed"
