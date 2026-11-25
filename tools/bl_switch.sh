#!/bin/bash
# Pi 5 bootloader bisect helper (run on Raspberry Pi OS with sudo).
#
#   sudo ./bl_switch.sh dump              # save the firmware device tree for the running bootloader
#   sudo ./bl_switch.sh 2026-08-12        # dump, then flash firmware-2712 pieeprom-<date>.bin and reboot
#
# The device tree the firmware hands to the OS (/sys/firmware/fdt) is saved as
# ~/bl-bisect/fdt-<running bootloader date>.dtb plus a decoded .dts, so /memreserve/ and
# reserved-memory can be compared between bootloader versions. The EEPROM config
# (BOOT_ORDER, FREEZE_VERSION, ...) is kept by rpi-eeprom-update -f.
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail
[ "$(id -u)" -eq 0 ] || { echo "run with sudo" >&2; exit 1; }
USER_HOME=$(getent passwd "${SUDO_USER:-root}" | cut -d: -f6)
OUT=$USER_HOME/bl-bisect
mkdir -p "$OUT"

running=$(vcgencmd bootloader_version | head -1 | awk '{print $1}' | tr / -)
cp /sys/firmware/fdt "$OUT/fdt-$running.dtb"
if command -v dtc >/dev/null; then
    dtc -I dtb -O dts -q "$OUT/fdt-$running.dtb" > "$OUT/fdt-$running.dts" 2>/dev/null || true
fi
chown -R "${SUDO_USER:-root}" "$OUT"
echo "saved device tree for running bootloader $running -> $OUT/fdt-$running.dtb"

[ "${1:-dump}" = dump ] && exit 0

date=$1
bin=$OUT/pieeprom-$date.bin
for dir in default latest; do
    [ -s "$bin" ] && break
    curl -fsSL -o "$bin" "https://github.com/raspberrypi/rpi-eeprom/raw/master/firmware-2712/$dir/pieeprom-$date.bin" || rm -f "$bin"
done
[ -s "$bin" ] || { echo "pieeprom-$date.bin not found in firmware-2712/default or latest" >&2; exit 1; }
echo "flashing $bin (current EEPROM config is kept)"
rpi-eeprom-update -f "$bin"
echo "rebooting to apply"
sleep 2
reboot
