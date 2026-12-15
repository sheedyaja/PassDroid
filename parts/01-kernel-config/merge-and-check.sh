#!/bin/bash
# SPDX-License-Identifier: GPL-2.0
# Merge android.config (and optionally android-optin.config) onto passport_defconfig, run
# olddefconfig, then check the result. Runs inside the part-01 container (see build.md):
#   KSRC  kernel source tree (case-sensitive filesystem!)   default /work/linux
#   PART  this folder                                       default /part
#   OUT   output directory                                  default /work/out-<mode>
# The release kernel is built with LLVM=1 (README.passport.md); Kconfig output depends on the
# compiler, so the merge uses LLVM=1 too.
# Usage: merge-and-check.sh [base|optin|ipv6]
set -euo pipefail
MODE=${1:-base}
KSRC=${KSRC:-/work/linux}
PART=${PART:-/part}
OUT=${OUT:-/work/out-$MODE}

case "$MODE" in
  base)  FRAGS=("$PART/android.config"); CHECK_ARGS=() ;;
  optin) FRAGS=("$PART/android.config" "$PART/android-optin.config"); CHECK_ARGS=(--optin) ;;
  ipv6)  FRAGS=("$PART/android.config" "$PART/android-ipv6.config"); CHECK_ARGS=(--ipv6) ;;
  *) echo "usage: $0 [base|optin|ipv6]" >&2; exit 2 ;;
esac

rm -rf "$OUT"; mkdir -p "$OUT"
cd "$KSRC"
# merge_config.sh prints a "Value requested ... Actual value" line for every fragment option
# that Kconfig overrode; keep that log.
ARCH=arm LLVM=1 scripts/kconfig/merge_config.sh -O "$OUT" -m arch/arm/configs/passport_defconfig \
    "${FRAGS[@]}" > "$OUT/merge.log" 2>&1
make -s ARCH=arm LLVM=1 O="$OUT" olddefconfig > "$OUT/olddefconfig.log" 2>&1

# Options the fragments asked for that Kconfig did not give (dependency or missing symbol).
: > "$OUT/not-applied.txt"
for f in "${FRAGS[@]}"; do
  grep -E '^(CONFIG_|# CONFIG_.* is not set)' "$f" | while IFS= read -r line; do
    if [[ $line == "# "* ]]; then
      key=${line#\# }; key=${key%% *}
      grep -q "^$key=" "$OUT/.config" && echo "$line  ->  $(grep "^$key=" "$OUT/.config")" >> "$OUT/not-applied.txt" || true
    else
      key=${line%%=*}
      got=$(grep -E "^$key=" "$OUT/.config" || true)
      [[ $got == "$line" ]] || echo "$line  ->  ${got:-<unset>}" >> "$OUT/not-applied.txt"
    fi
  done
done
echo "== fragment options not applied ($MODE): $(wc -l < "$OUT/not-applied.txt")"
cat "$OUT/not-applied.txt"

echo "== checker ($MODE)"
python3 -I "$PART/check-android-config.py" "$OUT/.config" \
    --defconfig arch/arm/configs/passport_defconfig "${CHECK_ARGS[@]}"
