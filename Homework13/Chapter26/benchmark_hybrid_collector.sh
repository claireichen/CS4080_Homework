#!/usr/bin/env bash
set -euo pipefail

chapter_dir="$(cd "$(dirname "$0")" && pwd)"
build_dir="$(mktemp -d "${TMPDIR:-/tmp}/clox-hybrid-benchmark.XXXXXX")"
trap 'rm -rf "$build_dir"' EXIT

compiler="${CC:-cc}"
runs="${RUNS:-10}"
flags=(-std=c99 -O2 -Wall -Wextra -Werror -DDISABLE_STRESS_GC)

"$compiler" "${flags[@]}" -DMARK_SWEEP_ONLY "$chapter_dir"/*.c \
  -o "$build_dir/clox-mark-sweep"
"$compiler" "${flags[@]}" "$chapter_dir"/*.c \
  -o "$build_dir/clox-hybrid"

measure() {
  local executable="$1"
  local program="$2"
  local total="0"

  "$executable" "$program" >/dev/null

  for ((run = 1; run <= runs; run++)); do
    local elapsed
    elapsed=$({ /usr/bin/time -p "$executable" "$program" >/dev/null; } \
      2>&1 | awk '/^real / { print $2 }')
    total=$(awk -v total="$total" -v elapsed="$elapsed" \
      'BEGIN { printf "%.6f", total + elapsed }')
  done

  awk -v total="$total" -v runs="$runs" \
    'BEGIN { printf "%.6f", total / runs }'
}

program="$chapter_dir/HybridCollectorBenchmark.lox"
mark_sweep=$(measure "$build_dir/clox-mark-sweep" "$program")
hybrid=$(measure "$build_dir/clox-hybrid" "$program")

printf 'Collector benchmark (%s runs)\n' "$runs"
printf '  mark-sweep: %.6f seconds average\n' "$mark_sweep"
printf '  hybrid:     %.6f seconds average\n' "$hybrid"
awk -v mark_sweep="$mark_sweep" -v hybrid="$hybrid" 'BEGIN {
  if (mark_sweep == 0) {
    print "  change: timing resolution too low"
  } else {
    printf "  hybrid change: %+.2f%%\n", \
        (hybrid - mark_sweep) / mark_sweep * 100
  }
}'
