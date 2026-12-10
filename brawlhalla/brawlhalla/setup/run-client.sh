#!/bin/bash
# Bounded development runs; never allocate swap or change global VM settings.
set -u
cd "$1" || exit 1
if awk 'NR>1 && $1 ~ /zram/ {found=1} END {exit !found}' /proc/swaps; then
    echo 'Development run refused: zram is not supported by this test configuration.' >&2
    exit 2
fi
seconds=${BRAWLHALLA_TEST_SECONDS:-180}
limit=${BRAWLHALLA_RLIMIT_KB:-1572864}
minimum=${BRAWLHALLA_MIN_AVAILABLE_KB:-98304}
maximum_swap=${BRAWLHALLA_MAX_SWAP_KB:-393216}
for value in "$seconds" "$limit" "$minimum" "$maximum_swap"; do
    case "$value" in ''|*[!0-9]*) echo 'Development run limits must be positive integer values.' >&2; exit 2;; esac
    if [ "$value" -eq 0 ]; then echo 'Development run limits must be positive.' >&2; exit 2; fi
done
if [ "$seconds" -gt 3600 ]; then echo 'Maximum development run is 3600 seconds.' >&2; exit 2; fi
mkdir -p dev
export AIR_START=1 AIR_RUN_FOREVER=0 AIR_TEST_SECONDS="$seconds" AIR_CAPTURE=0
export FJ_NOFREE=0 FJ_TRACE=0 MALLOC_ARENA_MAX=2 MALLOC_TRIM_THRESHOLD_=65536
export AIR_MEMORY_INCLUDE_SWAP=${AIR_MEMORY_INCLUDE_SWAP:-0}
export AIR_RUNTIME_MEMORY_INCLUDE_SWAP=${AIR_RUNTIME_MEMORY_INCLUDE_SWAP:-0}
> dev/guard.log
(
    ulimit -v "$limit" || exit 1
    if [ -w /proc/self/oom_score_adj ]; then echo 800 > /proc/self/oom_score_adj; fi
    exec nice -n 10 ./brawlhalla_host64 "$PWD/lib/libCore.so" "$PWD"
) &
game_pid=$!
guard_pid=
cleanup() {
    [ -z "$guard_pid" ] || kill "$guard_pid" 2>/dev/null || true
    if [ -n "$game_pid" ] && kill -0 "$game_pid" 2>/dev/null; then
        kill -TERM "$game_pid" 2>/dev/null || true
        sleep 2
        kill -KILL "$game_pid" 2>/dev/null || true
    fi
    [ -z "$game_pid" ] || wait "$game_pid" 2>/dev/null || true
    [ -z "$guard_pid" ] || wait "$guard_pid" 2>/dev/null || true
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
(
    elapsed=0
    while kill -0 "$game_pid" 2>/dev/null; do
        state=$(awk '/^State:/ {print $2}' "/proc/$game_pid/status" 2>/dev/null)
        available=$(awk '/^MemAvailable:/ {print $2}' /proc/meminfo)
        swap=$(awk '/^VmSwap:/ {print $2}' "/proc/$game_pid/status" 2>/dev/null)
        if [ "$state" = Z ] || [ "${available:-0}" -lt "$minimum" ] || [ "${swap:-0}" -gt "$maximum_swap" ] || [ "$elapsed" -gt "$((seconds + 20))" ]; then
            printf 'Guard stopped pid=%s available_kb=%s swap_kb=%s elapsed=%s state=%s\n' "$game_pid" "$available" "$swap" "$elapsed" "$state" >> dev/guard.log
            kill -TERM "$game_pid" 2>/dev/null
            sleep 2
            kill -KILL "$game_pid" 2>/dev/null
            break
        fi
        sleep 1
        elapsed=$((elapsed + 1))
    done
) &
guard_pid=$!
wait "$game_pid"
status=$?
game_pid=
exit "$status"
