#!/usr/bin/env bash
# Configure (prepares the resident image and the overlay modules from game/) and build sbc-headless and steambot.
# Usage: scripts/build_runtime.sh [extra cmake -D options]
source "$(dirname "$0")/common.sh"
cmake -S "$ROOT" -B "$GAME_BUILD" -G Ninja -DCMAKE_BUILD_TYPE="${BUILD_TYPE:-Release}" -DBOZO_ENGINE_DIR="${BOZO_ENGINE_DIR:-}" "$@"
cmake --build "$GAME_BUILD" -j "$JOBS"
