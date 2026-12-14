#!/usr/bin/env bash
# Stage 2 measurements. The mock must be running (./run-mock.sh in another terminal).
# Writes results/stage2.csv.
#   ./measure-stage2.sh [seconds] [warmup]
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p results

SEC=${1:-20}
WARM=${2:-5}
out=results/stage2.csv
echo "impl,opts,rate,n,p50,p99,max,late,partial,answered,wrong,orphans,limit,req,verdict" > "$out"

sweep() { # impl rates [extra run.sh args...]
  local impl=$1 rates=$2
  shift 2
  local opts="$*"
  opts=${opts// /;}   # "--opt pool=64" -> "--opt;pool=64" so the CSV stays comma-clean
  echo "== $impl $* : $rates =="
  ./run.sh --impl "$impl" --sweep "$rates" --seconds "$SEC" --warmup "$WARM" "$@" 2>&1 |
    while read -r rate n p50 p99 max late partial answered wrong orphans limit req threads rss verdict; do
      case $rate in '' | *[!0-9]*) continue ;; esac   # skip header and non-data lines
      echo "$impl,$opts,$rate,$n,$p50,$p99,$max,$late,$partial,$answered,$wrong,$orphans,$limit,$req,$verdict" >> "$out"
    done
}

sweep coro 50,100,150,200,250,300,325,350,375,400
sweep blocking 10,20,30,40,50,60,70 --opt pool=64
sweep blocking 25,50,75,100,125,150 --opt pool=256
sweep blocking 100,125,150,175,200,225 --opt pool=512
echo done
