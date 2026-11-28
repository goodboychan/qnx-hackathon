#!/bin/sh
# Bring-up check for the pan/tilt servos through servod (QNX target, run with sudo).
#
#   sudo /bin/sh servo_check.sh [i2c_dev] [addr] [step_us]   default: /dev/i2c1 0x49 100
#
# Starts servod (which limits every pulse and ramps every move), then moves pan and tilt
# one at a time STEP us (default 100) either side of home and back, home being whatever
# servod reports at start (the axis table in src/tracker/servo.c). Watch that the right
# joint moves in the right direction and nothing binds. Nova on the CRICKIT: pan = neck
# yaw on port 2 (home 1320 us), tilt = face nod joint on port 4 (home 1650 us); the face
# yaw (port 1) is held at 1500 us; the neck lift (port 3) must already be held, e.g. with
# `crickit -i /dev/i2c1 set 3 700` while the head is supported.
# Use 0x40 for a PCA9685 board instead of the CRICKIT HAT.
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
BIN=${BIN:-/data/home/qnxuser/bin}
I2C=${1:-/dev/i2c1}
ADDR=${2:-0x49}
STEP=${3:-100}

$BIN/servod -i "$I2C" -a "$ADDR" -t 60000 -s 5 -v &
SERVOD=$!
sleep 2
for axis in pan tilt; do
    home=$(cat /dev/servo/$axis)
    for us in $((home - STEP)) $((home + STEP)) $home; do
        echo "$axis -> $us us (servod clamps it to the axis limits)"
        echo "$us" > /dev/servo/$axis
        sleep 2
    done
done
kill $SERVOD
