#!/usr/bin/env bash
# run_vyoma_parser_tests.sh -- run every parser test and diff against the .expected file.
#
# Layout (relative to this script's directory, i.e. tests/):
#   vyoma_parser_tests/pass/vy/X.vy   vyoma_parser_tests/pass/expected/X.expected   -> compare STDOUT (empty until --dump-ast exists), exit code must be 0
#   vyoma_parser_tests/fail/vy/X.vy   vyoma_parser_tests/fail/expected/X.expected   -> compare STDERR, exit code must be 1
#
# Usage:
#   tests/run_vyoma_parser_tests.sh [-b path/to/vyoma] [-q] [name-filter]
#     -b BIN   vyoma executable (default: ../build/vyoma, or $VYOMA)
#     -q       quiet: only list failures, no diffs
#     filter   only run tests whose name contains this text (e.g. units)
#
# Exit status: 0 if all tests pass, 1 otherwise.

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BIN="${VYOMA:-$HERE/../build/vyoma}"
QUIET=0

while getopts "b:qh" opt; do
  case "$opt" in
    b) BIN="$OPTARG" ;;
    q) QUIET=1 ;;
    *) sed -n '2,15p' "$0"; exit 2 ;;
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
  [ "$n" -gt 60 ] && echo "${Y}... diff truncated; run: diff $1 <actual> ${N}"
}

run_one() {  # kind name
  local kind="$1" name="$2"
  local vy="$HERE/vyoma_parser_tests/$kind/vy/$name.vy"
  local exp="$HERE/vyoma_parser_tests/$kind/expected/$name.expected"
  local out="$TMP/$kind.$name.out" err="$TMP/$kind.$name.err"
  local want_rc actual_file ok=1 why=""

  if [ ! -f "$exp" ]; then
    echo "${R}FAIL${N} $kind/$name  (missing $exp)"
    failed=$((failed+1)); failed_names+=("$kind/$name"); return
  fi

  timeout 10 "$BIN" --parse "$vy" >"$out" 2>"$err"
  local rc=$?

  if [ "$kind" = pass ]; then want_rc=0; actual_file="$out"; else want_rc=1; actual_file="$err"; fi

  if [ $rc -eq 124 ]; then ok=0; why="timeout (infinite loop?)"
  elif [ $rc -ge 128 ]; then ok=0; why="crashed (exit $rc, signal $((rc-128)))"
  elif [ $rc -ne $want_rc ]; then ok=0; why="exit code $rc, expected $want_rc"
  fi
  if ! cmp -s "$exp" "$actual_file"; then ok=0; [ -z "$why" ] && why="output differs"; fi

  if [ $ok -eq 1 ]; then
    passed=$((passed+1))
    [ $QUIET -eq 0 ] && echo "${G}PASS${N} $kind/$name"
  else
    failed=$((failed+1)); failed_names+=("$kind/$name")
    echo "${R}FAIL${N} $kind/$name  ($why)"
    if [ $QUIET -eq 0 ]; then
      if [ "$kind" = pass ]; then echo "  --- stdout diff (expected vs actual) ---"
      else echo "  --- stderr diff (expected vs actual) ---"; fi
      if cmp -s "$exp" "$actual_file"; then echo "  (output identical; only the exit code is wrong)"
      else show_diff "$exp" "$actual_file" | sed 's/^/  /'; fi
      if [ "$kind" = pass ] && [ -s "$err" ]; then
        echo "  --- unexpected stderr ---"; head -n 10 "$err" | sed 's/^/  /'
      fi
      echo
    fi
  fi
}

for kind in pass fail; do
  for vy in "$HERE"/vyoma_parser_tests/$kind/vy/*.vy; do
    [ -e "$vy" ] || continue
    name="$(basename "$vy" .vy)"
    case "$name" in *"$FILTER"*) run_one "$kind" "$name" ;; esac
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