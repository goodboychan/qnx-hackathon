#!/bin/sh
# Make the QNX camera service deliver uncompressed YUYV from a USB camera (unit 5).
#
#   sudo /bin/sh camera_yuyv.sh [--if-needed] [width] [height]     default 640 480
#
# Some UVC modules (Nova's own camera, USB 05a3:9320) list MJPEG first. Without a default
# format the camera service then offers only that, which the camera API reports as a frame
# type it does not know, and tracker cannot use it. The modules also offer YUY2, so this
# script copies the system sensor configuration, adds default_video_format = ycbycr and a
# resolution to the USB camera unit, and restarts the sensor service with the copy.
# The system file is not modified: a reboot restores the original setup.
# --if-needed leaves a sensor service alone that already runs with this configuration
# (for example one started at boot by nova_autostart.sh): restarting the service while it
# is still bringing up the USB camera can leave the camera's stream broken until it is
# unplugged.
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
IF_NEEDED=0
[ "$1" = --if-needed ] && { IF_NEEDED=1; shift; }
W=${1:-640}
H=${2:-480}
SRC=/etc/config/sensor/sensor_rpi5.conf
DST=/data/home/qnxuser/sensor_yuyv.conf

awk -v w="$W" -v h="$H" '
    /^begin SENSOR_UNIT_5/ { inunit = 1 }
    inunit && /type = usb_camera/ {
        print
        print "    default_video_format = ycbycr"
        print "    default_video_resolution = " w ", " h
        next
    }
    inunit && /default_video_(format|resolution)/ { next }
    /^end SENSOR_UNIT_5/ { inunit = 0 }
    { print }
' "$SRC" > "$DST" || exit 1
echo "USB camera unit in $DST:"
sed -n '/^begin SENSOR_UNIT_5/,/^end SENSOR_UNIT_5/p' "$DST"

[ "$(id -u)" = 0 ] || { echo "run as root to restart the sensor service"; exit 0; }
if [ "$IF_NEEDED" = 1 ] && pidin -p sensor arg 2>/dev/null | grep -q -- "-c $DST"; then
    echo "sensor service already runs with $DST"
    exit 0
fi
slay -f sensor
sleep 1
# same options as /system/etc/startup/post_startup.sh, with the modified configuration
# (detached from this shell's output, so a remote ssh session can return)
sensor -U 521:521 -b external -r /data/share/sensor -c "$DST" </dev/null >/dev/null 2>&1
waitfor /dev/sensor/camera1 5 >/dev/null 2>&1
echo "sensor service restarted with $DST"
