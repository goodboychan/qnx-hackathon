# 4. QNX vs Linux Comparison Plan

The OS is compared on the same Pi 5 with the same camera, servos and wiring; only the boot media changes ([dual boot](02-rpi5-dual-boot.md)).

## Test conditions

| Condition | Kernel | Purpose |
| --- | --- | --- |
| QNX | QNX 8.0 | Main experiment |
| Linux stock | Raspberry Pi OS default kernel | Typical baseline, no extra work |
| Linux RT | PREEMPT_RT kernel | Linux tuned as far as possible for real time |

Each OS condition is crossed with the inference location:
- **A1:** Inference on the Pi 5 CPU. Inference and the control loop compete for the CPU.
- **B1:** OpenMV offload. No CPU contention; link latency and stale detections are the variables.

## PREEMPT_RT kernel

PREEMPT_RT has been in mainline since kernel 6.12, so no patch is needed, only the config option.

Built kernel: **6.18.65-rt+** from `raspberrypi/linux` branch `rpi-6.18.y`, `bcm2712_defconfig` + `CONFIG_PREEMPT_RT=y`, `CONFIG_HZ=250`. The stock Raspberry Pi OS kernel at the time was 6.18.60.

1. **Build** on an aarch64 Linux machine (the GX10 here: native build, no cross-compiler, ~5 minutes on 20 cores):
   ```bash
   tools/build-rt-kernel.sh          # -> ~/pi5-rt/pi5-rt-<release>.tar.gz
   ```
   Needs `gcc make bc bison flex git libssl-dev libelf-dev`.
2. **Install** on the Pi next to the stock kernel:
   ```bash
   sudo tools/install-rt-kernel.sh pi5-rt-6.18.65-rt+.tar.gz
   sudo reboot
   uname -a                          # should contain PREEMPT_RT
   ```
3. **Switch** between kernels (one `kernel=` line in `/boot/firmware/config.txt`):
   ```bash
   sudo tools/install-rt-kernel.sh --stock   # Linux stock condition
   sudo tools/install-rt-kernel.sh --rt      # Linux RT condition
   ```

The install adds only `kernel_2712_rt.img` and `/lib/modules/<rt release>`; the stock kernel, its modules and the firmware DTBs are untouched.

References: [Raspberry Pi Forums: Applying PREEMPT_RT in 2026?](https://forums.raspberrypi.com/viewtopic.php?t=396623), [PREEMPT_RT on Pi 5 build guide](https://ohyaan.github.io/tips/real-time_robotics__building_and_configuring_a_preempt_rt_kernel_on_raspberry_pi_5/), [LinuxCNC Pi OS RT cookbook](https://forum.linuxcnc.org/9-installing-linuxcnc/55048-raspberry-pi-os-preempt-rt-6-13-kernel-cookbook), [kdoren/linux releases](https://github.com/kdoren/linux/releases)

## Fairness controls

- **Same code:** One POSIX C control loop with `SCHED_FIFO`, the same priority and `mlockall`. Only timing is split with `#ifdef __QNX__` (QNX `ClockCycles()`, Linux `clock_gettime(CLOCK_MONOTONIC)`).
- **Same clocks:** Fix the CPU frequency, use an active cooler to prevent throttling, and log the SoC temperature for every run.
- **Same load:** Apply identical inference and background load (e.g. stress). Label Linux `isolcpus` or IRQ pinning as separate conditions.
- **External measurement (recommended):** Toggle a GPIO every control-loop iteration and measure it with a logic analyser or another board. This removes differences in how each OS measures its own latency.
- **Display off:** Measure Linux with console boot (no desktop processes).
- **Camera path caveat:** In path A the camera stacks differ (QSF on QNX, libcamera on Linux), so driver differences mix into the results. In path B (OpenMV → UART) the input is identical, which makes it **the cleaner main experiment for comparing the OSes.**
