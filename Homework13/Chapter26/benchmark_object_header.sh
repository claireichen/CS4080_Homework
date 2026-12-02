#!/usr/bin/env bash
set -euo pipefail

chapter_dir="$(cd "$(dirname "$0")" && pwd)"
build_dir="$(mktemp -d "${TMPDIR:-/tmp}/clox-header-benchmark.XXXXXX")"
trap 'rm -rf "$build_dir"' EXIT

compiler="${CC:-cc}"
runs="${RUNS:-10}"
flags=(-std=c99 -O2 -Wall -Wextra -Werror -DDISABLE_STRESS_GC)

"$compiler" "${flags[@]}" -DUNPACKED_OBJ_HEADER "$chapter_dir"/*.c \
  -o "$build_dir/clox-unpacked"
"$compiler" "${flags[@]}" "$chapter_dir"/*.c \
  -o "$build_dir/clox-packed"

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

program="$chapter_dir/ObjectHeaderBenchmark.lox"
unpacked=$(measure "$build_dir/clox-unpacked" "$program")
packed=$(measure "$build_dir/clox-packed" "$program")

printf 'Object-header benchmark (%s runs)\n' "$runs"
printf '  unpacked: %.6f seconds average\n' "$unpacked"
printf '  packed:   %.6f seconds average\n' "$packed"
awk -v unpacked="$unpacked" -v packed="$packed" 'BEGIN {
  if (unpacked == 0) {
    print "  change: timing resolution too low"
  } else {
    printf "  packed change: %+.2f%%\n", (packed - unpacked) / unpacked * 100
  }
}'
