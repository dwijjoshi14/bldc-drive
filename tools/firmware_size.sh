#!/usr/bin/env bash
# Compile every firmware C file for the target and compare .text with a budget.
#
# Needs arm-none-eabi-gcc. It is installed in CI by the firmware-size job.
# Run locally with: bash tools/firmware_size.sh
set -euo pipefail

BUDGET_BYTES=${BUDGET_BYTES:-32768}
CC=${ARM_CC:-arm-none-eabi-gcc}
SIZE=${ARM_SIZE:-arm-none-eabi-size}
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)

if ! command -v "$CC" >/dev/null 2>&1; then
  echo "error: $CC not found. Install gcc-arm-none-eabi, or set ARM_CC." >&2
  exit 127
fi

OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

total=0
count=0
shopt -s nullglob
for src in "$ROOT"/firmware/*.c; do
  obj="$OUT/$(basename "${src%.c}").o"
  "$CC" -std=c11 -mcpu=cortex-m4 -mthumb -O2 -ffunction-sections -fdata-sections \
        -I"$ROOT/firmware" -c "$src" -o "$obj"
  # One section per function, because of -ffunction-sections, so add them up.
  bytes=$("$SIZE" -A "$obj" | awk '$1 ~ /^\.text/ { sum += $2 } END { print sum + 0 }')
  total=$((total + ${bytes:-0}))
  count=$((count + 1))
  printf '  %-28s %6s bytes of .text\n' "$(basename "$src")" "${bytes:-0}"
done

echo "firmware sources: $count"
echo "text total: $total bytes of $BUDGET_BYTES budget"
if [ "$total" -gt "$BUDGET_BYTES" ]; then
  echo "over budget by $((total - BUDGET_BYTES)) bytes" >&2
  exit 1
fi
echo "within budget"
