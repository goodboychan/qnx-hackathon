#!/bin/bash
# Build a PREEMPT_RT kernel for Raspberry Pi 5 (bcm2712) natively on aarch64.
set -euo pipefail
cd ~/pi5-rt
[ -d linux ] || git clone --depth=1 --branch rpi-6.18.y https://github.com/raspberrypi/linux.git
cd linux
export KERNEL=kernel_2712
make bcm2712_defconfig
./scripts/config --set-str LOCALVERSION "-rt" \
  --disable PREEMPT_DYNAMIC --disable PREEMPT --disable PREEMPT_VOLUNTARY --disable PREEMPT_NONE \
  --enable PREEMPT_RT
make olddefconfig
grep -E "^CONFIG_PREEMPT(_RT|_DYNAMIC)?=|^CONFIG_LOCALVERSION=|^CONFIG_HZ=" .config
make -j"$(nproc)" Image.gz modules dtbs
rm -rf ../out && mkdir -p ../out/boot ../out/overlays
make INSTALL_MOD_PATH=../out modules_install
cp arch/arm64/boot/Image.gz ../out/boot/kernel_2712_rt.img
cp arch/arm64/boot/dts/broadcom/bcm2712*.dtb ../out/boot/
cp arch/arm64/boot/dts/overlays/*.dtb* ../out/overlays/ 2>/dev/null || true
KREL=$(make -s kernelrelease); echo "$KREL" > ../out/kernelrelease
tar -C ../out -czf ../pi5-rt-$KREL.tar.gz .
echo "DONE $KREL"; ls -lh ../pi5-rt-$KREL.tar.gz
