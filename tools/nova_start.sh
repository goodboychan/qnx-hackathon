#!/bin/sh
# Start Nova on QNX 8.0 with one command. SLM (System Launch and Monitor) launches the camera
# setup, servod and the tracker in dependency order, as described in nova.slm, and restarts
# any of them that exits.
#
#   sudo /bin/sh nova_start.sh          stop: Ctrl-C, or `touch /tmp/nova.stop` from any shell
#
# 1. camera: the camera service is restarted with YUYV for the USB camera (camera_yuyv.sh).
# 2. servod owns the servos: limits, smooth moves, and a 300 ms watchdog that brings the
#    head home whenever the tracker stops sending commands. It needs root only to register
#    /dev/servo and open the I2C bus, then runs as qnxuser for good (-U).
# 3. tracker runs as qnxuser on CPU 3 at SCHED_FIFO 60 (no root needed on QNX): face
#    detection (UltraFace on ONNX Runtime), a greeting nod for a new face, looking around
#    when nobody is there (nova_tracker.sh). If frames stop, the camera service is restarted
#    before the next run.
# This runs a second SLM instance (/dev/slm-nova) next to the system's, so nothing in the
# boot image changes; tools/nova_autostart.sh starts it at boot.
# The neck lift (CRICKIT port 3) must already hold the head up: after the CRICKIT is
# powered on, support the head and run `crickit -i /dev/i2c1 set 3 700` once.
# Everything is logged to /tmp/nova.log.
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
BIN=${BIN:-/data/home/qnxuser/bin}
SLM_CFG=${SLM_CFG:-$BIN/nova.slm}
LOG=${LOG:-/tmp/nova.log}
STOP=/tmp/nova.stop
log() { echo "$(date +%H:%M:%S) nova: $*" | tee -a "$LOG"; }

rm -f "$STOP"
log "starting under SLM ($SLM_CFG, log: $LOG)"
slm -n /dev/slm-nova -R 30/min "$SLM_CFG" >> "$LOG" 2>&1 < /dev/null &
SLM=$!

RUNNING=1
trap 'RUNNING=0' INT TERM
while [ "$RUNNING" = 1 ] && [ ! -e "$STOP" ] && kill -0 "$SLM" 2>/dev/null; do
    sleep 0.5
done

log "stopping"
kill -KILL "$SLM" 2>/dev/null    # first, so SLM does not restart what is stopped next
slay -f -s TERM tracker 2>/dev/null
sleep 2                          # servod's watchdog brings the head home
slay -f servod 2>/dev/null
rm -f "$STOP"
log "stopped"
