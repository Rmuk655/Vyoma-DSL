#!/usr/bin/env bash
# run_semantic_tests.sh -- run semantic pass/fail tests and compare golden output.

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BIN="${VYOMA:-$HERE/../build/vyoma}"
QUIET=0

while getopts "b:qh" opt; do
  case "$opt" in
    b) BIN="$OPTARG" ;;
    q) QUIET=1 ;;
    *) sed -n '2,8p' "$0"; exit 2 ;;
  esac
done
shift $((OPTIND - 1))
FILTER="${1:-}"

if [ ! -x "$BIN" ]; then
  echo "error: vyoma executable not found or not executable: $BIN" >&2
  exit 2
fi

if [ -t 1 ]; then R=$'\033[31m'; G=$'\033[32m'; Y=$'\033[33m'; C=$'\033[36m'; N=$'\033[0m'
else R=""; G=""; Y=""; C=""; N=""; fi

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

passed=0
failed=0
failed_names=()

show_diff() {
  diff -u --label expected --label actual "$1" "$2" \
    | sed -e "s/^-\(.*\)/${R}-\1${N}/" -e "s/^+\(.*\)/${G}+\1${N}/" \
    -e "s/^@@\(.*\)/${C}@@\1${N}/" | head -n 80
}

run_one() {
  local kind="$1" name="$2"
  local vy="$HERE/semantic/$kind/vy/$name.vy"
  local exp="$HERE/semantic/$kind/expected/$name.expected"
  local out="$TMP/$kind.$name.out" err="$TMP/$kind.$name.err"
  local actual_file="$out" want_rc=0 ok=1 why=""

  if [ "$kind" = fail ]; then
    actual_file="$err"
    want_rc=1
  fi
  if [ ! -f "$exp" ]; then
    echo "${R}FAIL${N} $kind/$name (missing expected file)"
    failed=$((failed + 1))
    failed_names+=("$kind/$name")
    return
  fi

  timeout 10 "$BIN" --check "$vy" >"$out" 2>"$err"
  local rc=$?
  if [ "$rc" -eq 124 ]; then
    ok=0
    why="timeout"
  elif [ "$rc" -ge 128 ]; then
    ok=0
    why="crashed (exit $rc)"
  elif [ "$rc" -ne "$want_rc" ]; then
    ok=0
    why="exit code $rc, expected $want_rc"
  fi
  if ! cmp -s "$exp" "$actual_file"; then
    ok=0
    [ -z "$why" ] && why="output differs"
  fi

  if [ "$ok" -eq 1 ]; then
    passed=$((passed + 1))
    [ "$QUIET" -eq 0 ] && echo "${G}PASS${N} $kind/$name"
  else
    failed=$((failed + 1))
    failed_names+=("$kind/$name")
    echo "${R}FAIL${N} $kind/$name ($why)"
    if [ "$QUIET" -eq 0 ]; then
      show_diff "$exp" "$actual_file" | sed 's/^/  /'
    fi
  fi
}

for kind in pass fail; do
  for vy in "$HERE"/semantic/$kind/vy/*.vy; do
    [ -e "$vy" ] || continue
    name="$(basename "$vy" .vy)"
    case "$name" in *"$FILTER"*) run_one "$kind" "$name" ;; esac
  done
done

total=$((passed + failed))
echo "------------------------------------------"
echo "passed $passed / $total"
if [ "$failed" -gt 0 ]; then
  echo "${R}failed $failed:${N}"
  printf '  %s\n' "${failed_names[@]}"
  exit 1
fi
echo "${G}all tests passed${N}"
