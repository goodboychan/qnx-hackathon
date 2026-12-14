#!/bin/sh
# Run Nova's tracker once, as SLM's "tracker" component (tools/nova.slm). SLM starts this as
# root and starts it again whenever it exits.
#
# The tracker itself never runs as root: `on -u` starts it as RUN_AS (default qnxuser), on
# CPU 3, at SCHED_FIFO 60 (allowed without root on QNX). If it exits with status 3 (no
# camera frames for 3 s) or 1 (it could not start, which after a camera restart usually
# means the camera is not back yet: camera_open fails), the camera service is restarted
# before SLM starts the next run. One restart does not always bring the USB camera back;
# without this a tracker that cannot open it exits at once until SLM gives up on it.
# When the recognition model and at least one enrolled face (FACES/<name>.emb, made with
# `tracker ... -E name`) are present, only enrolled people get the greeting nod.
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
BIN=${BIN:-/data/home/qnxuser/bin}
MODEL=${MODEL:-/data/home/qnxuser/models/ultraface-rfb320.onnx}
RUN_AS=${RUN_AS:-qnxuser}
ID_MODEL=${ID_MODEL:-/data/home/qnxuser/models/sface-2021dec.onnx}
FACES=${FACES:-/data/home/qnxuser/models/faces}
ID_OPTS=""
if [ -e "$ID_MODEL" ] && ls "$FACES"/*.emb > /dev/null 2>&1; then
    ID_OPTS="-R $ID_MODEL -D $FACES"
fi

echo "$(date +%H:%M:%S) nova: tracker starting"
on -C 3 -u "$RUN_AS" "$BIN/tracker" -u 5 -W 640 -H 480 -t 86400 -P 60 -s 8 -B -F "$MODEL" $ID_OPTS -i /dev/servo &
PID=$!
# `slmctl stop tracker` signals this shell, not the tracker: pass the signal on, so the
# tracker exits with it instead of being left behind when SLM gives up on the shell.
trap 'kill -TERM "$PID" 2>/dev/null' TERM INT HUP
while :; do
    wait "$PID"
    RC=$?
    kill -0 "$PID" 2>/dev/null || break   # still running: wait was cut short by a signal
done
echo "$(date +%H:%M:%S) nova: tracker exited (status $RC)"
case $RC in
3) echo "$(date +%H:%M:%S) nova: camera stalled: restarting the camera service"
   /bin/sh "$BIN/camera_yuyv.sh" ;;
1) echo "$(date +%H:%M:%S) nova: tracker could not start: restarting the camera service"
   /bin/sh "$BIN/camera_yuyv.sh" ;;
esac
exit "$RC"
