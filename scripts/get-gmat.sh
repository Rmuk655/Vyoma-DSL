#!/usr/bin/env bash
# Downloads NASA GMAT R2025a (Ubuntu x64 build, ~400 MB) for the GMAT comparison runs in gmat/.
# Not needed to build or run Vyoma. Installs to $GMAT_HOME (default ~/gmatwork/ex), so the console is
# $GMAT_HOME/GMAT/R2025a/bin/GmatConsole-R2025a. The archive is deleted after unpacking.
# Set GMAT_TGZ=/path/to/gmat-ubuntu-x64-R2025a.tar.gz to unpack a local copy instead of downloading.
set -euo pipefail
dest="${GMAT_HOME:-$HOME/gmatwork/ex}"
bin="$dest/GMAT/R2025a/bin/GmatConsole-R2025a"
url="https://sourceforge.net/projects/gmat/files/GMAT/GMAT-R2025a/gmat-ubuntu-x64-R2025a.tar.gz/download"
eop="$dest/GMAT/R2025a/data/planetary_coeff/eopc04_08.62-now"
# GMAT ships the IERS EOP C04 file that Vyoma reads with --eop or VYOMA_EOP_FILE.
eop_note() { [ -f "$eop" ] && echo "Earth orientation file: $eop (vyoma --eop \"$eop\" ..., or export VYOMA_EOP_FILE=\"$eop\")"; return 0; }
if [ -x "$bin" ]; then echo "GMAT already installed: $bin"; eop_note; exit 0; fi
mkdir -p "$dest"
if [ -n "${GMAT_TGZ:-}" ]; then
  tgz="$GMAT_TGZ"; keep=1
else
  tgz="$(mktemp "${TMPDIR:-/tmp}/gmat-XXXXXX.tar.gz")"; keep=0
  echo "downloading GMAT R2025a (~400 MB) from SourceForge"
  if command -v wget >/dev/null 2>&1; then wget -q --show-progress -O "$tgz" "$url"; else curl -fL -o "$tgz" "$url"; fi
fi
tar xzf "$tgz" -C "$dest"
[ "$keep" = 1 ] || rm -f "$tgz"
[ -x "$bin" ] || { echo "GMAT unpacked but $bin not found" >&2; exit 1; }
echo "GMAT installed: $bin"
eop_note
