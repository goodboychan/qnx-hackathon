#!/bin/sh
# One-time setup on the Linux SD card of the Pi, so tools/tracker_suite.sh can run tracker
# at SCHED_FIFO priority the same way as on QNX. Run from the repository as root:
#
#   sudo sh tools/install_tracker_linux.sh        (then reboot if it enabled I2C)
#
# - ONNX Runtime 1.24.4 (from tools/fetch_onnxruntime.sh) goes to /usr/local/lib, the Linux
#   counterpart of `apk add onnxruntime` on QNX;
# - tracker (built natively with `make build/linux/tracker`) goes to /usr/local/sbin and the
#   UltraFace model to /usr/local/share/nova;
# - sudoers lets the user run that one root-owned binary without a password (real-time
#   priority needs root on Linux; on QNX 8.0 priorities up to 63 do not).
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
set -eu
TOP=$(cd "$(dirname "$0")/.." && pwd)
USER_NAME=${SUDO_USER:-chanseok}

install -m 644 "$TOP/third_party/onnxruntime-linux/lib/libonnxruntime.so.1.24.4" /usr/local/lib/
ln -sf libonnxruntime.so.1.24.4 /usr/local/lib/libonnxruntime.so.1
ldconfig
install -m 755 "$TOP/build/linux/tracker" /usr/local/sbin/tracker
install -d /usr/local/share/nova
install -m 644 "$TOP/models/ultraface/version-RFB-320.onnx" /usr/local/share/nova/ultraface-rfb320.onnx
echo "$USER_NAME ALL=(root) NOPASSWD: /usr/local/sbin/tracker" > /etc/sudoers.d/nova-tracker
chmod 440 /etc/sudoers.d/nova-tracker
visudo -cf /etc/sudoers.d/nova-tracker
ldd /usr/local/sbin/tracker | grep onnxruntime
echo "installed: /usr/local/sbin/tracker, /usr/local/lib/libonnxruntime.so.1, /usr/local/share/nova/ultraface-rfb320.onnx"

# The CRICKIT HAT is on the header I2C bus (GPIO 2/3), which Raspberry Pi OS leaves off.
CFG=/boot/firmware/config.txt
if ! grep -q '^dtparam=i2c_arm=on' "$CFG"; then
    sed -i 's/^#dtparam=i2c_arm=on/dtparam=i2c_arm=on/' "$CFG"
    grep -q '^dtparam=i2c_arm=on' "$CFG" || printf '[all]\ndtparam=i2c_arm=on\n' >> "$CFG"
    echo "enabled dtparam=i2c_arm=on in $CFG: reboot for /dev/i2c-1"
fi
