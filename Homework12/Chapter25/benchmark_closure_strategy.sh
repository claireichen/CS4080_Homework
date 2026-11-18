#!/usr/bin/env bash
set -euo pipefail

chapter_dir="$(cd "$(dirname "$0")" && pwd)"
build_dir="$(mktemp -d "${TMPDIR:-/tmp}/clox-closure-benchmark.XXXXXX")"
trap 'rm -rf "$build_dir"' EXIT

compiler="${CC:-cc}"
runs="${RUNS:-10}"
flags=(-std=c99 -O2 -Wall -Wextra -Werror)

"$compiler" "${flags[@]}" -DALWAYS_WRAP_FUNCTIONS "$chapter_dir"/*.c \
  -o "$build_dir/clox-baseline"
"$compiler" "${flags[@]}" "$chapter_dir"/*.c \
  -o "$build_dir/clox-optimized"

measure() {
  local executable="$1"
  local program="$2"
  local total="0"

  "$executable" "$program" >/dev/null

  for ((run = 1; run <= runs; run++)); do
    local elapsed
    elapsed=$({ /usr/bin/time -p "$executable" "$program" >/dev/null; } 2>&1 |
      awk '/^real / { print $2 }')
    total=$(awk -v total="$total" -v elapsed="$elapsed" \
      'BEGIN { printf "%.6f", total + elapsed }')
  done

  awk -v total="$total" -v runs="$runs" \
    'BEGIN { printf "%.6f", total / runs }'
}

compare() {
  local label="$1"
  local program="$2"
  local baseline
  local optimized

  baseline=$(measure "$build_dir/clox-baseline" "$program")
  optimized=$(measure "$build_dir/clox-optimized" "$program")

  printf '%s (%s runs)\n' "$label" "$runs"
  printf '  always wrap: %.6f seconds average\n' "$baseline"
  printf '  conditional: %.6f seconds average\n' "$optimized"
  awk -v baseline="$baseline" -v optimized="$optimized" 'BEGIN {
    if (baseline == 0) {
      print "  change: timing resolution too low"
    } else {
      printf "  change: %.2f%%\n", (baseline - optimized) / baseline * 100
    }
  }'
}

compare "No-closure benchmark" "$chapter_dir/NoClosureBenchmark.lox"
compare "Closure-creation benchmark" "$chapter_dir/ClosureBenchmark.lox"
