#!/bin/sh
# Start Nova on QNX 8.0 with one command: camera, servo server, and the face tracker with
# Nova's behaviour, kept running by this supervisor.
#
#   sudo /bin/sh nova_start.sh          stop: Ctrl-C, or `touch /tmp/nova.stop` from any shell
#
# 1. The camera service is restarted with YUYV for Nova's USB camera (camera_yuyv.sh).
# 2. servod owns the servos: limits, smooth moves, and a 300 ms watchdog that brings the
#    head home whenever the tracker stops sending commands. It needs root only to register
#    /dev/servo and open the I2C bus, then runs as RUN_AS (default qnxuser) for good.
# 3. tracker runs as RUN_AS on core 3 at SCHED_FIFO 60 (no root needed on QNX): face
#    detection (UltraFace on ONNX Runtime), a greeting nod for a new face, looking around
#    when nobody is there.
# 4. If tracker exits it is restarted after 1 s; if it exits because the camera stopped
#    delivering frames (status 3), the camera service is restarted first.
# The neck lift (CRICKIT port 3) must already hold the head up: after the CRICKIT is
# powered on, support the head and run `crickit -i /dev/i2c1 set 3 800` once.
# Everything is logged with timestamps to /tmp/nova.log.
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
BIN=${BIN:-/data/home/qnxuser/bin}
MODEL=${MODEL:-/data/home/qnxuser/models/ultraface-rfb320.onnx}
LOG=${LOG:-/tmp/nova.log}
RUN_AS=${RUN_AS:-qnxuser}
STOP=/tmp/nova.stop
log() { echo "$(date +%H:%M:%S) nova: $*" | tee -a "$LOG"; }

rm -f "$STOP"
log "starting (log: $LOG)"
/bin/sh "$BIN/camera_yuyv.sh" >> "$LOG" 2>&1 && log "camera service ready (YUYV 640x480)"
"$BIN/servod" -i /dev/i2c1 -a 0x49 -t 300 -s 10 -A 1 -U "$RUN_AS" >> "$LOG" 2>&1 &
SERVOD=$!
sleep 1
log "servod pid $SERVOD"

RUNNING=1
TRACKER=
stop_all() {
    RUNNING=0
    [ -n "$TRACKER" ] && kill -TERM "$TRACKER" 2>/dev/null
    slay -s TERM -f tracker 2>/dev/null
}
trap stop_all INT TERM

while [ "$RUNNING" = 1 ]; do
    log "tracker starting"
    on -C 3 -u "$RUN_AS" "$BIN/tracker" -u 5 -W 640 -H 480 -t 86400 -P 60 -s 8 -B -F "$MODEL" -i /dev/servo >> "$LOG" 2>&1 &
    TRACKER=$!
    while kill -0 "$TRACKER" 2>/dev/null; do # poll, so a stop file is noticed
        [ -e "$STOP" ] && stop_all
        sleep 0.5
    done
    wait "$TRACKER"
    RC=$?
    [ "$RUNNING" = 1 ] || break
    if [ "$RC" = 3 ]; then
        log "camera stalled: restarting the camera service"
        /bin/sh "$BIN/camera_yuyv.sh" >> "$LOG" 2>&1
    fi
    log "tracker exited (status $RC), restarting in 1 s"
    sleep 1
done

sleep 2 # servod's watchdog brings the head home
kill "$SERVOD" 2>/dev/null
rm -f "$STOP"
log "stopped"
