#!/usr/bin/env bash
# Show the current log of the target $T (default release_log): from its running printer's history, else the end of the
# last log file. Pass a line count (default 60).
set -u
REPO=$(cd "$(dirname "$0")" && pwd)
BUILD_DIR=${BUILD_DIR:-$REPO/build}
T=${T:-release_log}
N=${1:-60}
# shellcheck source=kvasir-probe.sh
source "$REPO/kvasir-probe.sh"
probe_readlog "$T" "$N" && exit 0
echo "warning: no printer serves $T - showing the file as it was; ./devcycle.sh starts one" >&2
LOG=$(ls -t "$BUILD_DIR/rtt_log/$T"/*.rttlog 2>/dev/null | head -1)
[[ -n ${LOG:-} ]] || {
    echo "no rttlog in $BUILD_DIR/rtt_log/$T"
    exit 1
}
echo "== $LOG =="
tail -n "$N" "$LOG"
