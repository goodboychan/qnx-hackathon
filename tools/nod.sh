#!/bin/sh
# Nova nods "yes" with the face nod joint (CRICKIT port 4), a few times, without servod.
# Like the tracker's greeting, it first lifts the face and then dips back to level, so it
# never goes below level (1650 us): lower, the face's weight leans on the neck lift, and
# at 1550 us the bottom of the face touches the frame.
#
#   sh nod.sh [times] [depth_us] [ms_per_half]      default: 3 nods, 120 us deep, 300 ms
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
BIN=${BIN:-/data/home/qnxuser/bin}
I2C=${I2C:-/dev/i2c1}
LEVEL_US=1650
N=${1:-3}
DEPTH=${2:-120}
HALF=${3:-300}
[ "$DEPTH" -gt 150 ] && DEPTH=150   # inside the checked range (up to 1850 us)
UP=$((LEVEL_US + DEPTH))

$BIN/crickit -i "$I2C" ramp 4 $LEVEL_US $UP "$HALF" >/dev/null     # lift first
i=0
while [ $i -lt "$N" ]; do
    $BIN/crickit -i "$I2C" ramp 4 $UP $LEVEL_US "$HALF" >/dev/null  # dip to level
    $BIN/crickit -i "$I2C" ramp 4 $LEVEL_US $UP "$HALF" >/dev/null
    i=$((i + 1))
done
$BIN/crickit -i "$I2C" ramp 4 $UP $LEVEL_US "$HALF" >/dev/null     # back to level
