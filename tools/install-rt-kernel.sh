#!/bin/bash
# Install a PREEMPT_RT kernel tarball built by build-rt-kernel.sh on a Raspberry Pi 5
# running Raspberry Pi OS, alongside the stock kernel.
#
#   sudo ./install-rt-kernel.sh pi5-rt-<release>.tar.gz   # install and boot RT next
#   sudo ./install-rt-kernel.sh --stock                   # switch back to the stock kernel
#   sudo ./install-rt-kernel.sh --rt                      # switch to the RT kernel again
#
# The stock kernel, its modules and the firmware DTBs are left untouched; only
# kernel_2712_rt.img and /lib/modules/<rt release> are added. The active kernel is
# selected by one "kernel=" line in /boot/firmware/config.txt.
#
# Copyright 2026 Chanseok Kang
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail

CFG=/boot/firmware/config.txt
MARK="# rt_loop: kernel selection"

[ "$(id -u)" -eq 0 ] || { echo "run with sudo" >&2; exit 1; }

select_kernel() {
    # Remove a previous selection, then append ours under an [all] section.
    sed -i "/^$MARK\$/,+2d" "$CFG"
    if [ "$1" = rt ]; then
        printf '%s\n[all]\nkernel=kernel_2712_rt.img\n' "$MARK" >> "$CFG"
        echo "next boot: PREEMPT_RT kernel"
    else
        echo "next boot: stock kernel"
    fi
}

case "${1:-}" in
    --stock) select_kernel stock; exit 0 ;;
    --rt)    [ -f /boot/firmware/kernel_2712_rt.img ] || { echo "RT kernel not installed" >&2; exit 1; }
             select_kernel rt; exit 0 ;;
    ""|-h|--help) sed -n '2,12p' "$0"; exit 1 ;;
esac

TARBALL=$1
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
tar -C "$WORK" -xzf "$TARBALL"
REL=$(cat "$WORK/kernelrelease")
case "$REL" in *-rt*) ;; *) echo "refusing: $REL is not an -rt kernel" >&2; exit 1 ;; esac

cp "$WORK/boot/kernel_2712_rt.img" /boot/firmware/kernel_2712_rt.img
rm -rf "/lib/modules/$REL"
cp -a "$WORK/lib/modules/$REL" /lib/modules/
depmod "$REL"
echo "installed $REL"
select_kernel rt
echo "reboot, then check: uname -a  (should contain PREEMPT_RT)"
