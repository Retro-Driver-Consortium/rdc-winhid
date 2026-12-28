#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
fixture=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
export LC_ALL=C
exec python3 -B "$fixture/fixture.py" "$@"
