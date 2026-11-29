#!/usr/bin/env bash
# One boot iteration under the shared bench (alone: a build): rebuild sbc-headless, then run it headless and muted.
#   scripts/iterate.sh <frames> <log> [runner args...]      (run it with Git for Windows' bash)
# The run's log goes to <log>; the report lines (end, unanswered calls, device sites) are printed.
source "$(dirname "$0")/common.sh"
set +e +o pipefail
frames="${1:?frames}"; log="${2:?log}"; shift 2
cd "$ROOT"
cmake --build "$GAME_BUILD" -j "$JOBS" --target sbc-headless > "$ROOT/build/iterate_build.log" 2>&1 \
    || { tail -30 "$ROOT/build/iterate_build.log"; exit 1; }
timeout "${SBC_RUN_TIMEOUT:-300}" "$GAME_BUILD/sbc-headless$EXE" --frames "$frames" --mute "$@" > "$log" 2>&1
echo "exit=$?"
grep -v '^\[sbc\] frame=' "$log" | grep -E '^\[(sbc|native|sbc:unanswered|sbc:io)' | head -60
grep '^\[sbc\] frame=' "$log" | tail -3
