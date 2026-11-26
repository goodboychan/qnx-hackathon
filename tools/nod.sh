#!/bin/sh
# Nova nods "yes": the face nod joint (CRICKIT port 4) dips and comes back, a few times.
# Stays inside the range checked on the robot (home 1650 us, down to 1530 us).
#
#   sh nod.sh [times] [depth_us] [ms_per_half]      default: 3 nods, 120 us deep, 300 ms
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
BIN=${BIN:-/data/home/qnxuser/bin}
I2C=${I2C:-/dev/i2c1}
HOME_US=1650
N=${1:-3}
DEPTH=${2:-120}
HALF=${3:-300}
[ "$DEPTH" -gt 150 ] && DEPTH=150   # never deeper than the checked range
LOW=$((HOME_US - DEPTH))

i=0
while [ $i -lt "$N" ]; do
    $BIN/crickit -i "$I2C" ramp 4 $HOME_US $LOW "$HALF" >/dev/null
    $BIN/crickit -i "$I2C" ramp 4 $LOW $HOME_US "$HALF" >/dev/null
    i=$((i + 1))
done
