#!/bin/sh
# Fault-isolation demo on the QNX target: the vision process crashes, the servos stay safe,
# and the vision process comes back on its own.
#
#   sudo /bin/sh demo_failover.sh [i2c_dev] [kill_after_s] [watchdog_ms] [face|red]
#   e.g. sudo sh demo_failover.sh /dev/i2c1 15 300 face  (omit i2c_dev or use "-" for a dry run)
#
# 1. servod owns the servos and exposes /dev/servo/{pan,tilt}.
# 2. tracker (camera -> detect -> write /dev/servo/*) runs under a respawn loop.
# 3. After kill_after_s seconds tracker is killed with SIGKILL, as a crash would.
# 4. servod's watchdog ramps the head back home within watchdog_ms; 3 s later the
#    loop restarts tracker, which reopens the camera ("first frame N ms after start")
#    and resumes tracking.
# Every step is printed with a CLOCK_MONOTONIC-like timestamp from `date +%s` plus
# servod's own messages, so the video can show the timeline.
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
BIN=${BIN:-/data/home/qnxuser/bin}
I2C=${1:--}
KILL_AFTER=${2:-15}
WD_MS=${3:-300}

ADDR=${ADDR:-0x49}   # 0x49 = CRICKIT HAT, 0x40 = PCA9685
RUN_AS=${RUN_AS:-qnxuser}   # servod drops to this user; tracker never runs as root
TARGET=${4:-face}
# tracker options: gentle gain, at most 8 us per frame per servo; a face or a red target
if [ "$TARGET" = red ]; then TRACKER_OPTS="-k 80 -s 8 -r 120"
else TRACKER_OPTS="-k 80 -s 8 -F ${MODEL:-/data/home/qnxuser/models/ultraface-rfb320.onnx}"; fi
if [ "$I2C" = "-" ]; then SERVOD_ARGS=""; else SERVOD_ARGS="-i $I2C -a $ADDR"; fi
ts() { date +%H:%M:%S; }

$BIN/servod $SERVOD_ARGS -t "$WD_MS" -s 10 -A 1 -U "$RUN_AS" &
SERVOD=$!
sleep 1
echo "$(ts) servod pid $SERVOD"

(
    while :; do
        echo "$(ts) starting tracker"
        on -u "$RUN_AS" $BIN/tracker -u 5 -W 640 -H 480 -t 3600 -P 60 $TRACKER_OPTS -i /dev/servo
        echo "$(ts) tracker exited (status $?), restarting in 3 s"
        sleep 3   # long enough to see the parked pose on video
    done
) &
LOOP=$!

sleep "$KILL_AFTER"
echo "$(ts) >>> killing tracker (simulated crash)"
slay -s KILL tracker
sleep 1
echo "$(ts) servo positions 1 s after the crash: pan=$(cat /dev/servo/pan) tilt=$(cat /dev/servo/tilt)"
sleep "$KILL_AFTER"
echo "$(ts) demo over, stopping"
kill $LOOP 2>/dev/null
slay -s TERM tracker 2>/dev/null
kill $SERVOD 2>/dev/null
