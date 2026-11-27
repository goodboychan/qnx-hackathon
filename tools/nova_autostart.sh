#!/bin/sh
# Start Nova at boot on QNX 8.0, or stop doing so.
#
#   sudo /bin/sh nova_autostart.sh enable | disable | status
#
# At the end of boot the system's SLM runs /system/etc/startup/post_startup.sh. "enable"
# keeps a copy of the original (post_startup.sh.orig-nova) and changes two things in it:
# - the system starts the camera service with the YUYV configuration that camera_yuyv.sh
#   writes, so the service comes up once, already right for Nova's USB camera (restarting
#   it while it is still bringing the camera up can break the camera's stream until the
#   camera is unplugged);
# - one marked line before the final `exit 0` starts nova_start.sh in the background, and
#   with it Nova's own SLM instance.
# "disable" puts the original file back.
#
# Autostart assumes the CRICKIT HAT keeps its own power across Pi reboots, so the neck lift
# keeps holding the head. After the CRICKIT itself has been off, hold the head and run
# `crickit -i /dev/i2c1 set 3 800` before Nova moves.
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
POST=${POST:-/system/etc/startup/post_startup.sh}
ORIG=$POST.orig-nova
BIN=${BIN:-/data/home/qnxuser/bin}
CONF=/data/home/qnxuser/sensor_yuyv.conf
SYS_CONF=/etc/config/sensor/sensor_rpi5.conf
MARK="# nova: start the robot at boot (tools/nova_autostart.sh)"
LINE="/bin/sh $BIN/nova_start.sh > /dev/null 2>&1 < /dev/null &"
TMP=/tmp/post_startup.nova.$$

case "$1" in
enable)
    if grep -qF "$MARK" "$POST"; then echo "already enabled"; exit 0; fi
    [ -e "$CONF" ] || { echo "no $CONF yet: run camera_yuyv.sh once" >&2; exit 1; }
    cp "$POST" "$ORIG"
    awk -v mark="$MARK" -v line="$LINE" -v sys="$SYS_CONF" -v conf="$CONF" '
        { if (index($0, "sensor -U") && index($0, "-c " sys)) sub("-c " sys, "-c " conf)
          lines[NR] = $0; if ($0 ~ /^exit 0[[:space:]]*$/) last = NR }
        END {
            for (i = 1; i <= NR; i++) {
                if (i == last) { print mark; print line }
                print lines[i]
            }
            if (!last) { print mark; print line }
        }' "$ORIG" > "$TMP" && cp "$TMP" "$POST" && chmod 555 "$POST"
    rm -f "$TMP"
    echo "enabled: the camera service starts with $CONF and Nova starts at the end of boot"
    ;;
disable)
    if ! grep -qF "$MARK" "$POST"; then echo "already disabled"; exit 0; fi
    cp "$ORIG" "$POST" && chmod 555 "$POST" && rm -f "$ORIG"
    echo "disabled: $POST restored"
    ;;
status)
    if grep -qF "$MARK" "$POST"; then echo "enabled"; else echo "disabled"; fi
    ;;
*)
    echo "usage: $0 enable | disable | status" >&2
    exit 2
    ;;
esac
