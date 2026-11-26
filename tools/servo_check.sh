#!/bin/sh
# Bring-up check for the pan/tilt servos through servod (QNX target, run with sudo).
#
#   sudo /bin/sh servo_check.sh [i2c_dev] [addr]     default: /dev/i2c1 0x49 (CRICKIT HAT)
#
# Starts servod, then moves pan and tilt one at a time: centre, 60 deg, 120 deg, centre.
# Watch that the right joint moves in the right direction and nothing binds at the ends.
# Use 0x40 for a PCA9685 board instead of the CRICKIT HAT.
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
BIN=${BIN:-/data/home/qnxuser/bin}
I2C=${1:-/dev/i2c1}
ADDR=${2:-0x49}

$BIN/servod -i "$I2C" -a "$ADDR" -t 5000 -v &
SERVOD=$!
sleep 2
for axis in pan tilt; do
    for pos in 90d 60d 120d 90d; do
        echo "$axis -> $pos"
        echo "$pos" > /dev/servo/$axis
        sleep 1
    done
done
kill $SERVOD
