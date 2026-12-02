#!/usr/bin/env bash
set -euo pipefail

chapter_dir="$(cd "$(dirname "$0")" && pwd)"
build_dir="$(mktemp -d "${TMPDIR:-/tmp}/clox-mark-benchmark.XXXXXX")"
trap 'rm -rf "$build_dir"' EXIT

compiler="${CC:-cc}"
runs="${RUNS:-10}"
flags=(-std=c99 -O2 -Wall -Wextra -Werror -DDISABLE_STRESS_GC)

"$compiler" "${flags[@]}" -DCLEAR_MARKS_AFTER_SWEEP "$chapter_dir"/*.c \
  -o "$build_dir/clox-clear"
"$compiler" "${flags[@]}" "$chapter_dir"/*.c \
  -o "$build_dir/clox-epoch"

measure() {
  local executable="$1"
  local total="0"

  "$executable" --mark-epoch-benchmark >/dev/null

  for ((run = 1; run <= runs; run++)); do
    local elapsed
    elapsed=$({ /usr/bin/time -p "$executable" --mark-epoch-benchmark \
      >/dev/null; } 2>&1 | awk '/^real / { print $2 }')
    total=$(awk -v total="$total" -v elapsed="$elapsed" \
      'BEGIN { printf "%.6f", total + elapsed }')
  done

  awk -v total="$total" -v runs="$runs" \
    'BEGIN { printf "%.6f", total / runs }'
}

clear_time=$(measure "$build_dir/clox-clear")
epoch_time=$(measure "$build_dir/clox-epoch")

printf 'Mark-reset benchmark (%s runs)\n' "$runs"
printf '  clear live objects: %.6f seconds average\n' "$clear_time"
printf '  flip mark epoch:    %.6f seconds average\n' "$epoch_time"
awk -v clear_time="$clear_time" -v epoch_time="$epoch_time" 'BEGIN {
  if (clear_time == 0) {
    print "  change: timing resolution too low"
  } else {
    printf "  epoch change: %+.2f%%\n", \
        (epoch_time - clear_time) / clear_time * 100
  }
}'
