#!/usr/bin/env bash
# Stage 1 measurements. Writes results/stage1_speedup.csv, stage1_threshold.csv, stage1_work.csv.
#   ./measure-stage1.sh [P]     P = logical CPUs (default: all)
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p results

BIN=./out/stage1
P=${1:-$(sysctl -n hw.ncpu 2>/dev/null || nproc)}
ONLY=1,2,6,12   # heavy Q1 Q2 Q6 + light Q12
RUNS=5

# one run of the 4 queries: prints "Qn ms" per line
run() { # impl threads chunk
  $BIN --impl "$1" --threads "$2" --chunk "$3" --only "$ONLY" 2>/dev/null |
    while read -r q from to day count ms; do
      case $q in Q*) echo "${q#Q} ${ms#ms=}" ;; esac   # skip the top-10 lines under each query
    done
}

echo "== speedup (P=$P) =="
out=results/stage1_speedup.csv
echo "impl,threads,query,run,ms" > "$out"
run seq 1 64 > /dev/null   # warm-up
for r in $(seq $RUNS); do
  run seq 1 64 | while read -r q ms; do echo "seq,1,$q,$r,$ms" >> "$out"; done
done
for impl in static pool; do
  for t in 1 2 4 8 16 "$P" $((2 * P)); do
    run "$impl" "$t" 64 > /dev/null   # warm-up
    for r in $(seq $RUNS); do
      run "$impl" "$t" 64 | while read -r q ms; do echo "$impl,$t,$q,$r,$ms" >> "$out"; done
    done
    echo "  $impl threads=$t done"
  done
done

echo "== threshold (pool, $P threads) =="
out=results/stage1_threshold.csv
echo "chunk,query,run,ms" > "$out"
for chunk in 1 4 16 64 256 1024 4096 16384 1000000; do
  run pool "$P" "$chunk" > /dev/null   # warm-up
  for r in $(seq $RUNS); do
    run pool "$P" "$chunk" | while read -r q ms; do echo "$chunk,$q,$r,$ms" >> "$out"; done
  done
  echo "  chunk=$chunk done"
done

echo "== per-thread work (Q1, $P threads) =="
out=results/stage1_work.csv
echo "impl,thread,busy_ms,f1,f2,routes" > "$out"
for impl in static pool; do
  $BIN --impl "$impl" --threads "$P" --chunk 64 --only 1 --stats 2>&1 > /dev/null |
    while read -r word num busy f1 f2 routes; do
      # stats lines look like: "  thread 3: busy_ms=12.3 f1=45 f2=678 routes=901"
      [ "$word" = thread ] || continue
      echo "$impl,${num%:},${busy#busy_ms=},${f1#f1=},${f2#f2=},${routes#routes=}" >> "$out"
    done
done
echo done
