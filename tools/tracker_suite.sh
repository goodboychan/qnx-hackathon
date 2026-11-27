#!/bin/bash
# Time the whole robot loop on the Pi (camera -> face detection -> servo command) under the
# same loads as the latency suite, so QNX 8.0 and Linux can be compared on the robot itself.
#
#   tools/tracker_suite.sh <qnx|linux> <user@pi-ip> <tag> [seconds_per_run] [repeats]
#
# Each run: tracker pinned to core 3 at SCHED_FIFO 60, UltraFace on ONNX Runtime with one
# inference thread (so inference runs in the real-time camera thread), servos driven
# directly over I2C (CRICKIT HAT), 640x480 from Nova's camera. Conditions: idle, and
# memload (3 x 600 MB/s on cores 0-2, as in run_suite.sh). Per-frame CSVs go to
# ~/results/tracker/<tag>_<cond>_r<N>.csv on the Pi; the summary lines come to stdout.
# QNX needs camera_yuyv.sh applied after boot. Linux needs tools/install_tracker_linux.sh
# run once (tracker and libonnxruntime installed, tracker allowed through sudo for
# SCHED_FIFO).
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
set -u
OS=$1; PI=$2; TAG=$3; SECS=${4:-60}; REPS=${5:-3}
SSH="ssh -o BatchMode=yes -o ServerAliveInterval=30 $PI"
LOADSECS=$((SECS + 10))

if [ "$OS" = qnx ]; then
    BIN='~/bin'; PIN='on -C'
    TRK="on -C 3 ~/bin/tracker -u 5 -F ~/models/ultraface-rfb320.onnx -i /dev/i2c1"
    THERM='printf "temp=%s\n" $(cat /dev/thermal)'
    # a fresh camera service per run: QNX's sometimes stops delivering frames after a while
    PREP='sudo -n /bin/sh /data/home/qnxuser/bin/camera_yuyv.sh > /dev/null 2>&1'
else
    BIN='~/qnx-hackathon/build/linux'; PIN='taskset -c'
    TRK="taskset -c 3 sudo -n /usr/local/sbin/tracker -d /dev/video0 -F /usr/local/share/nova/ultraface-rfb320.onnx -i /dev/i2c-1"
    THERM='vcgencmd measure_temp; vcgencmd get_throttled'
    PREP=true
fi
OPTS="-W 640 -H 480 -t $SECS -P 60 -j 1 -a 0x49 -s 8"

run() { # cond rep
    local cond=$1 rep=$2 csv="~/results/tracker/${TAG}_${1}_r${2}.csv" load="true"
    if [ "$cond" = memload ]; then
        load="for c in 0 1 2; do $PIN \$c $BIN/memload -m 64 -d $LOADSECS -r 600 > /tmp/load_\$c.log 2>&1 & done"
    fi
    $SSH "mkdir -p ~/results/tracker; rm -f /tmp/load_*.log; $PREP; $THERM | tr '\n' ' '; echo; $load
          sleep 1; $TRK $OPTS -o $csv 2>/dev/null | grep -E '^(frames|capture|callback|detected|frame interval|target)' |
              sed 's/^/RESULT $TAG $cond r$rep | /'
          wait; $THERM | tr '\n' ' '; echo"
}

for rep in $(seq 1 "$REPS"); do
    for cond in idle memload; do
        run "$cond" "$rep"
    done
done
