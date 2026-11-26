#!/bin/sh
# Bring-up check for the pan/tilt servos through servod (QNX target, run with sudo).
#
#   sudo /bin/sh servo_check.sh [i2c_dev] [addr]     default: /dev/i2c1 0x49 (CRICKIT HAT)
#
# Starts servod (which limits every pulse and ramps every move), then moves pan and tilt
# one at a time a little either side of home and back. Watch that the right joint moves in
# the right direction and nothing binds. Nova on the CRICKIT: pan = port 1 (home 1500 us),
# tilt = port 4 (home 1650 us), base = neck yaw on port 2 (home 1320 us); the neck lift
# (port 3) must already be held, e.g. with
# `crickit -i /dev/i2c1 set 3 800` while the head is supported.
# Use 0x40 for a PCA9685 board instead of the CRICKIT HAT.
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
BIN=${BIN:-/data/home/qnxuser/bin}
I2C=${1:-/dev/i2c1}
ADDR=${2:-0x49}

$BIN/servod -i "$I2C" -a "$ADDR" -t 60000 -s 5 -v &
SERVOD=$!
sleep 2
for step in "pan 1350" "pan 1650" "pan 1500" "tilt 1550" "tilt 1750" "tilt 1650" \
            "base 1170" "base 1470" "base 1320"; do
    set -- $step
    echo "$1 -> $2 us"
    echo "$2" > /dev/servo/$1
    sleep 2
done
kill $SERVOD
