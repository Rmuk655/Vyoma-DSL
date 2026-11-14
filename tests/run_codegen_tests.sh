#!/usr/bin/env bash
# Backend driver tests. usage: run_codegen_tests.sh [-b path/to/vyoma]  (backend build required)
#  1. tests/codegen/mlir/NAME.vy: `--emit-mlir` output equals NAME.mlir.expected (golden)
#  2. `--emit-mlir` is deterministic (two runs identical)
#  3. `--emit-opt-mlir` differs from `--emit-mlir` on a sweep program (pipeline runs)
#  4. `--emit-opt-mlir` is accepted for every positive semantic/optimized-AST fixture
#  5. driver flags: -O2 is the default; -O0 and --no-domain-opts run only canonicalize;
#     -O1 drops the standard cleanups; --parallel adds the parallel sweep pass;
#     --dump-passes prints the pipeline on stderr; native -O0 output matches the golden output;
#     tests/reference/vyoma_ref.py: native positions, velocity and elevation match an independent Python reference
#  6. bad input exits non-zero: unknown flag, missing file, semantic error with --emit-mlir
#  7. tests/codegen/opt/NAME.vy: `--no-ast-opt --emit-opt-mlir` output equals NAME.opt.expected (golden)
#  8. tests/codegen/ecc/ecc_class_N_*.vy: Keplerian call carries `ecc_class = N` in `--emit-mlir`
#  9. every semantic/parser fail fixture is rejected by `--emit-mlir` (no MLIR emitted for bad programs)
#  10. with vyoma-opt next to the driver: LLVM IR emission, native example programs, the lowering
#      stages on every source fixture, and an emitted-MLIR round trip through vyoma-opt
# Regenerate goldens only after reviewing the diff:
#   for f in tests/codegen/mlir/*.vy; do ./build-backend/vyoma --emit-mlir $f > ${f%.vy}.mlir.expected; done
set -u
BIN=./build-backend/vyoma
[ "${1:-}" = "-b" ] && BIN=$2
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
[ -x "$BIN" ] || { echo "no binary $BIN"; exit 2; }
pass=0; fail=0
ok()  { echo "PASS $1"; pass=$((pass+1)); }
bad() { echo "FAIL $1"; fail=$((fail+1)); }
t=$(mktemp)
for vy in tests/codegen/mlir/*.vy; do
  if timeout 30 "$BIN" --emit-mlir "$vy" > "$t" 2>/dev/null && diff -q "$t" "${vy%.vy}.mlir.expected" >/dev/null; then ok "golden $vy"; else bad "golden $vy"; fi
done
V=tests/codegen/mlir/visibility_sweep.vy
"$BIN" --emit-mlir $V > "$t"; "$BIN" --emit-mlir $V | cmp -s - "$t" && ok "deterministic --emit-mlir" || bad "deterministic --emit-mlir"
"$BIN" --emit-mlir $V > "$t"; "$BIN" --emit-opt-mlir $V | cmp -s - "$t" && bad "--emit-opt-mlir identical to --emit-mlir" || ok "--emit-opt-mlir changes the IR"
n=0; f=0
for vy in tests/semantic/pass/vy/*.vy tests/optimized-ast/pass/vy/*.vy; do
  if timeout 30 "$BIN" --emit-opt-mlir "$vy" 2>/dev/null | grep -q module; then n=$((n+1)); else f=$((f+1)); echo "  rejected $vy"; fi
done
[ $f -eq 0 ] && ok "--emit-opt-mlir on $n fixtures" || bad "--emit-opt-mlir ($f of $((n+f)) failed)"
ref=$("$BIN" --emit-opt-mlir $V | md5sum)
[ "$("$BIN" --emit-opt-mlir -O2 $V 2>/dev/null | md5sum)" = "$ref" ] && ok "flag -O2 is the default" || bad "flag -O2 differs from the default"
[ "$("$BIN" --emit-opt-mlir -O0 $V 2>/dev/null | md5sum)" != "$ref" ] && ok "flag -O0 changes the IR" || bad "flag -O0 left the IR unchanged"
pipe() { "$BIN" --emit-opt-mlir --dump-passes "$@" $V 2>&1 >/dev/null; }
pipe | grep -q 'vyoma-orbit-split.*cse.*vyoma-sweep-schedule' && ok "--dump-passes prints the -O2 pipeline" || bad "--dump-passes output"
[ "$("$BIN" --emit-opt-mlir --dump-passes $V 2>/dev/null | md5sum)" = "$ref" ] && ok "--dump-passes leaves stdout unchanged" || bad "--dump-passes changed stdout"
for fl in -O0 --no-domain-opts; do
  pipe $fl | grep -q '^any(canonicalize{[^,]*})$' && ok "flag $fl runs only canonicalize" || bad "flag $fl pipeline"
done
pipe -O1 | grep -q 'vyoma-sweep-schedule' && ! pipe -O1 | grep -q 'cse' && ok "flag -O1 drops the standard cleanups" || bad "flag -O1 pipeline"
pipe --parallel | grep -q 'vyoma-parallel-sweep' && ! pipe | grep -q 'vyoma-parallel-sweep' && ok "flag --parallel adds the parallel sweep pass" || bad "flag --parallel pipeline"
N=tests/codegen/native/orbit_visibility
"$BIN" -O0 -o "$t.bin" $N.vy 2>/dev/null && "$t.bin" | cmp -s - $N.expected && ok "native -O0 output matches" || bad "native -O0 output"
rm -f "$t.bin"
python3 tests/reference/vyoma_ref.py --vyoma "$BIN" >/dev/null 2>&1 && ok "native output matches tests/reference/vyoma_ref.py" || bad "native output differs from tests/reference/vyoma_ref.py"
"$BIN" --bogus-flag $V >/dev/null 2>&1 && bad "unknown flag accepted" || ok "unknown flag rejected"
"$BIN" --emit-mlir /nonexistent.vy >/dev/null 2>&1 && bad "missing file accepted" || ok "missing file rejected"
"$BIN" --emit-mlir tests/semantic/fail/vy/01_undeclared_identifier.vy >/dev/null 2>&1 && bad "semantic error accepted by --emit-mlir" || ok "semantic error rejected by --emit-mlir"
for vy in tests/codegen/opt/*.vy; do
  if timeout 30 "$BIN" --no-ast-opt --emit-opt-mlir "$vy" > "$t" 2>/dev/null && diff -q "$t" "${vy%.vy}.opt.expected" >/dev/null; then ok "opt golden $vy"; else bad "opt golden $vy"; fi
done
for vy in tests/codegen/ecc/ecc_class_*.vy; do
  want=$(basename "$vy" | sed -E 's/^ecc_class_([0-9]+)_.*/\1/')
  "$BIN" --emit-mlir "$vy" 2>/dev/null | grep -q "callee = \"Keplerian\", ecc_class = $want " && ok "ecc_class $want $vy" || bad "ecc_class $want $vy"
done
n=0; f=0
for vy in tests/semantic/fail/vy/*.vy tests/parser/fail/vy/*.vy; do
  timeout 30 "$BIN" --emit-mlir "$vy" >/dev/null 2>&1; rc=$?
  if [ $rc -eq 0 ]; then f=$((f+1)); echo "  accepted $vy"
  elif [ $rc -ge 124 ]; then f=$((f+1)); echo "  crashed or timed out (rc=$rc) $vy"   # 124 = timeout, >=128 = signal
  else n=$((n+1)); fi
done
[ $f -eq 0 ] && ok "$n bad programs rejected by --emit-mlir" || bad "$f bad programs accepted by --emit-mlir"
OPT=$(dirname "$BIN")/vyoma-opt
if [ -x "$OPT" ]; then
  stage3=$(mktemp -d "${TMPDIR:-/tmp}/vyoma-stage3.XXXXXX")
  if "$BIN" --emit-llvm tests/codegen/mlir/typed_folding.vy > "$stage3/output.ll" 2>/dev/null &&
     grep -q 'define i32 @vyoma_main' "$stage3/output.ll" &&
     ! grep -Eq 'func\.func|arith\.|math\.|vector\.|memref\.|scf\.|cf\.|vyoma\.' "$stage3/output.ll"; then
    ok "Stage 3 LLVM IR emission"
  else
    bad "Stage 3 LLVM IR emission"
  fi
  if "$BIN" --emit-llvm -o "$stage3/file.ll" tests/codegen/mlir/typed_folding.vy 2>/dev/null &&
     grep -q 'define i32 @vyoma_main' "$stage3/file.ll"; then
    ok "Stage 3 LLVM IR file output"
  else
    bad "Stage 3 LLVM IR file output"
  fi
  if "$BIN" -o "$stage3/program" tests/codegen/mlir/typed_folding.vy 2>/dev/null &&
     "$stage3/program" > "$stage3/actual" 2>/dev/null &&
     printf '14\ntrue\n' > "$stage3/expected" &&
     diff -q "$stage3/actual" "$stage3/expected" >/dev/null; then
    ok "native executable output"
  else
    bad "native executable output"
  fi
  for name in spatial_vector orbit_visibility sensor ground_network enu_frame target_tracking orbit_velocity; do
    if "$BIN" -o "$stage3/$name" "tests/codegen/native/$name.vy" 2>/dev/null &&
       "$stage3/$name" > "$stage3/actual" 2>/dev/null &&
       diff -q "$stage3/actual" "tests/codegen/native/$name.expected" >/dev/null; then
      ok "native $name example"
    else
      bad "native $name example"
    fi
  done
  if "$BIN" -o "$stage3/sweep_when" tests/codegen/mlir/05_sweep_when.vy 2>/dev/null &&
     "$stage3/sweep_when" > "$stage3/actual" 2>/dev/null &&
     [ "$(wc -l < "$stage3/actual" | tr -d ' ')" = 25 ] &&
     ! grep -vxq '100.000000' "$stage3/actual"; then
    ok "native sweep and when example"
  else
    bad "native sweep and when example"
  fi
  rm -rf "$stage3"
  n=0; f=0
  for vy in tests/codegen/mlir/*.vy tests/semantic/pass/vy/*.vy tests/optimized-ast/pass/vy/*.vy; do
    if "$BIN" --emit-mlir "$vy" > "$t" 2>/dev/null &&
       "$OPT" --convert-vyoma-sweep-to-loops --convert-vyoma-to-std "$t" > "$t.1" 2>/dev/null &&
       ! grep -Eq 'vyoma\.|!vyoma\.' "$t.1"; then
      n=$((n+1))
    else
      f=$((f+1)); echo "  residual Vyoma IR $vy"
    fi
  done
  [ $f -eq 0 ] && ok "Stage 1 lowering on $n source fixtures" || bad "Stage 1 lowering ($f fixtures failed)"
  n=0; f=0
  for vy in tests/codegen/mlir/*.vy tests/semantic/pass/vy/*.vy tests/optimized-ast/pass/vy/*.vy; do
    if "$BIN" --emit-mlir "$vy" > "$t" 2>/dev/null &&
       "$OPT" --convert-vyoma-sweep-to-loops --convert-vyoma-to-std --convert-standard-to-llvm "$t" > "$t.1" 2>/dev/null &&
       ! grep -Eq 'func\.func|arith\.|math\.|vector\.|memref\.|scf\.|cf\.|vyoma\.|!vyoma\.' "$t.1"; then
      n=$((n+1))
    else
      f=$((f+1)); echo "  residual standard IR $vy"
    fi
  done
  [ $f -eq 0 ] && ok "Stage 1 + Stage 2 lowering on $n source fixtures" || bad "Stage 1 + Stage 2 lowering ($f fixtures failed)"
  n=0; f=0
  for vy in tests/semantic/pass/vy/*.vy tests/optimized-ast/pass/vy/*.vy; do
    "$BIN" --emit-mlir "$vy" > "$t" 2>/dev/null
    if "$OPT" "$t" > "$t.1" 2>/dev/null && "$OPT" "$t.1" 2>/dev/null | cmp -s - "$t.1"; then n=$((n+1)); else f=$((f+1)); echo "  no round-trip $vy"; fi
  done
  rm -f "$t.1"
  [ $f -eq 0 ] && ok "vyoma-opt round-trip on $n fixtures" || bad "vyoma-opt round-trip ($f failed)"
else
  echo "SKIP vyoma-opt stages (LLVM IR, native examples, Stage 1-3 lowering, round-trip): no $OPT"
fi
rm -f "$t"
echo "------------------------------------------"
echo "passed $pass / $((pass+fail))"
[ $fail -eq 0 ] && echo "all tests passed"
[ $fail -eq 0 ]
