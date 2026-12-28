#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
set -eu

trace_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root=$(CDPATH= cd -- "$trace_dir/../../../../.." && pwd)
cd "$root"
export LC_ALL=C
# Keep compiler temporaries on the same writable volume as the checkout.
out=${PS2_TRACE_OUT:-"$root/out"}
mkdir -p "$out"
build=$(mktemp -d "$out/ps2-trace.XXXXXXXX")
trap 'rm -rf -- "$build"' EXIT
trap 'exit 1' HUP INT TERM
export TMPDIR="$build"
if [ "${1:-}" = "--mutations" ]; then
    shift
    python3 -B "$trace_dir/run-mutations.py" "$build/mutations" "$@"
else
    if [ "$#" -eq 0 ]; then
        python3 -B "$trace_dir/legacy-history.py" "$build"
    fi
    python3 "$trace_dir/trace.py" "$build" "$trace_dir/ledger.txt" "$@"
    if [ "$#" -eq 0 ]; then
        python3 -B "$trace_dir/run-mutations.py" "$build/mutations"
        python3 -B src/core/ps2/test/run-famdev.py "$build/famdev"
        python3 -B src/core/ps2/test/run-tptpset.py "$build/tptpset"
    fi
fi
