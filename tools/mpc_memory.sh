#!/bin/sh
# Read memory counters on the MPC. Can be piped to `ssh DEVICE sh -s -- PID`.
set -eu

if [ "$#" -lt 1 ] || [ "$#" -gt 3 ]; then
    echo "usage: $0 PID [samples [interval_seconds]]" >&2
    exit 2
fi

pid=$1
samples=${2:-1}
interval=${3:-1}
for value in "$pid" "$samples" "$interval"; do
    case "$value" in ''|*[!0-9]*) exit 2 ;; esac
done
[ "$pid" -gt 0 ] && [ "$samples" -gt 0 ] && [ "$interval" -gt 0 ] || exit 2

proc="/proc/$pid"
i=1
while [ "$i" -le "$samples" ]; do
    printf 'SAMPLE %s PID %s UPTIME ' "$i" "$pid"
    awk '{print $1}' /proc/uptime
    grep -E '^(VmRSS|VmHWM|VmLck|Threads):' "$proc/status"
    grep -E '^(Rss|Pss|Pss_Anon|Pss_File|Pss_Shmem|Shared_Hugetlb|Private_Hugetlb|Locked):' "$proc/smaps_rollup"
    grep -E '^(MemAvailable|Shmem|Mlocked|HugePages_Total|HugePages_Free|Hugepagesize):' /proc/meminfo
    awk '
        /^[0-9a-f]+-[0-9a-f]+ / {
            kind = $0 ~ /\/dev\/shm\/dspj/ ? "JIT_DISPATCH" : ($0 ~ /\/dev\/shm\/dsp_/ ? "DSP" : "")
        }
        kind && /^Size:/ {size[kind] += $2}
        kind && /^Pss:/ {pss[kind] += $2}
        kind && /^Locked:/ {locked[kind] += $2}
        END {
            printf "DSP_KIB size=%d pss=%d locked=%d\n", size["DSP"], pss["DSP"], locked["DSP"]
            printf "JIT_DISPATCH_KIB size=%d pss=%d locked=%d\n", size["JIT_DISPATCH"], pss["JIT_DISPATCH"], locked["JIT_DISPATCH"]
        }' "$proc/smaps"
    if [ -d /var/volatile/tmp/filmstrips ]; then
        du -sk /var/volatile/tmp/filmstrips
    fi
    i=$((i + 1))
    if [ "$i" -le "$samples" ]; then sleep "$interval"; fi
done
