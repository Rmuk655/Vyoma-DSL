#!/usr/bin/env bash
# run_ast_tests.sh -- run AST dump tests and diff against .expected snapshots.
#
# Each test runs the vyoma compiler with --dump-ast and compares stdout
# against the golden .expected file.  This verifies the *tree shape*,
# not just parse success/failure.
#
# Layout (relative to this script's directory, i.e. tests/):
#   ast/pass/vy/{core,parser}/X.vy
#   ast/pass/expected/{core,parser}/X.expected       -> compare STDOUT, exit 0
#
# Usage:
#   tests/run_ast_tests.sh [-b path/to/vyoma] [-q] [name-filter]
#     -b BIN   vyoma executable (default: ../build/vyoma, or $VYOMA)
#     -q       quiet: only list failures, no diffs
#     filter   only run tests whose name contains this text
#
# Exit status: 0 if all tests pass, 1 otherwise.

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BIN="${VYOMA:-$HERE/../build/vyoma}"
QUIET=0

while getopts "b:qh" opt; do
  case "$opt" in
    b) BIN="$OPTARG" ;;
    q) QUIET=1 ;;
    *) sed -n '2,17p' "$0"; exit 2 ;;
  esac
done
shift $((OPTIND - 1))
FILTER="${1:-}"

if [ ! -x "$BIN" ]; then
  echo "error: vyoma executable not found or not executable: $BIN" >&2
  echo "       build first, or pass one with -b path/to/vyoma" >&2
  exit 2
fi

if [ -t 1 ]; then R=$'\033[31m'; G=$'\033[32m'; Y=$'\033[33m'; C=$'\033[36m'; N=$'\033[0m'
else R=""; G=""; Y=""; C=""; N=""; fi

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

passed=0; failed=0; failed_names=()

show_diff() {  # expected-file actual-file
  diff -u --label expected --label actual "$1" "$2" \
    | sed -e "s/^-\(.*\)/${R}-\1${N}/" -e "s/^+\(.*\)/${G}+\1${N}/" -e "s/^@@\(.*\)/${C}@@\1${N}/" \
    | head -n 60
  local n; n=$(diff "$1" "$2" | grep -c '^[<>]')
  [ "$n" -gt 60 ] && echo "${Y}... diff truncated${N}"
}

run_one() {  # group name
  local group="$1" name="$2"
  local vy="$HERE/ast/pass/vy/$group/$name.vy"
  local exp="$HERE/ast/pass/expected/$group/$name.expected"
  local out="$TMP/$group.$name.out" err="$TMP/$group.$name.err"
  local ok=1 why=""

  if [ ! -f "$exp" ]; then
    echo "${R}FAIL${N} $group/$name  (missing $exp)"
    failed=$((failed+1)); failed_names+=("$name"); return
  fi

  timeout 10 "$BIN" --dump-ast "$vy" >"$out" 2>"$err"
  local rc=$?

  if [ $rc -eq 124 ]; then ok=0; why="timeout (infinite loop?)"
  elif [ $rc -ge 128 ]; then ok=0; why="crashed (exit $rc, signal $((rc-128)))"
  elif [ $rc -ne 0 ]; then ok=0; why="exit code $rc, expected 0"
  fi
  if ! cmp -s "$exp" "$out"; then ok=0; [ -z "$why" ] && why="AST output differs"; fi

  if [ $ok -eq 1 ]; then
    passed=$((passed+1))
    [ $QUIET -eq 0 ] && echo "${G}PASS${N} $group/$name"
  else
    failed=$((failed+1)); failed_names+=("$name")
    echo "${R}FAIL${N} $group/$name  ($why)"
    if [ $QUIET -eq 0 ]; then
      echo "  --- AST diff (expected vs actual) ---"
      if cmp -s "$exp" "$out"; then echo "  (AST output identical; only the exit code is wrong)"
      else show_diff "$exp" "$out" | sed 's/^/  /'; fi
      if [ -s "$err" ]; then
        echo "  --- stderr ---"; head -n 10 "$err" | sed 's/^/  /'
      fi
      echo
    fi
  fi
}

for group in core parser; do
  for vy in "$HERE"/ast/pass/vy/"$group"/*.vy; do
    [ -e "$vy" ] || continue
    name="$(basename "$vy" .vy)"
    case "$name" in *"$FILTER"*) run_one "$group" "$name" ;; esac
  done
done

total=$((passed+failed))
echo "------------------------------------------"
echo "passed $passed / $total"
if [ $failed -gt 0 ]; then
  echo "${R}failed $failed:${N}"
  for n in "${failed_names[@]}"; do echo "  $n"; done
  exit 1
fi
echo "${G}all tests passed${N}"
exit 0
