# QNX Hackathon: Real-Time Control on Raspberry Pi 5

A pan/tilt robot head (Nova) that tracks a target with a USB camera, and a measured answer to "how much does the OS matter?": the same control code and the same Raspberry Pi 5 running **QNX 8.0**, stock Linux and Linux PREEMPT_RT, compared under identical load.

## How this project uses QNX 8.0

Everything below builds with the QNX SDP 8.0 toolchain and runs on the Pi 5 under QNX 8.0. Each row points at the QNX-specific code.

| QNX feature | Where | What it does here |
| --- | --- | --- |
| High-resolution timers (`timer_create` + `timer_settime(TIMER_TOLERANCE)` before arming) | `src/rt_loop.c`, `main()`, the `cfg.precise` block | 1 kHz control-loop wake-ups within 5 µs; plain `clock_nanosleep()` is tick-aligned (1 ms) on QNX 8.0 |
| Thread affinity `ThreadCtl(_NTO_TCTL_RUNMASK)`, syspage `_syspage_ptr`, `ClockPeriod()` | `src/rt_loop.c`, `pin_to_cpu()`, `print_platform()` | Pin the real-time thread to an isolated core, report the platform |
| QNX Sensor Framework camera API (`camera_open`, `camera_start_viewfinder`, `frametimestamp`) | `src/tracker/cam_qnx.c` | USB webcam frames (camera unit 5) with monotonic capture timestamps |
| Resource manager (`resmgr_attach`, `iofunc`, thread pool) | `src/servod/servod.c` | `/dev/servo/pan` and `/dev/servo/tilt`: servos as files; servod clamps every command, ramps every move, and brings the head home if the vision process dies |
| BSP I2C resource manager (`devctl(DCMD_I2C_SEND)`) | `src/tracker/servo.c`, `i2c_write()` | Drive the PCA9685 servo controller |
| Process isolation and restart | `tools/demo_failover.sh` | Kill the vision process; the servos stay safe and it comes back |
| `on -C`, `slay`, `pidin`, QSTI on Pi 5 | `tools/run_suite.sh`, `docs/` | Benchmark orchestration on the target |

Things we found about QNX on the Pi 5 along the way, with fixes or workarounds:

- The Quick Start image does not boot with Pi 5 bootloaders from 2026-06-17 on: its `config.txt` says `kernel_address=0x8000000`, but the IFS is linked to run at 0x80000 and newer firmware no longer relocates it. Setting `kernel_address=0x80000` fixes it ([docs/02, known issue](docs/02-rpi5-dual-boot.md#known-issue-qsti-does-not-boot-with-newer-pi-5-bootloaders); upstream PR [qnx/bsp_raspberrypi-bcm2712-rpi5#4](https://github.com/qnx/bsp_raspberrypi-bcm2712-rpi5/pull/4)).
- QNX's default `memset` is 8× slower than its NEON variant; `LIBC_STRINGS=aarch64_neon` selects it ([membench](results/2026-11-25-membench/)).
- The firmware runs QNX at 2.4 GHz for the first 60 s after boot, then 1.5 GHz; `initial_turbo=0` makes the clock predictable.

## Build and run

| | |
| --- | --- |
| QNX version | QNX SDP 8.0.5 (QNX 8.0.0 kernel), Quick Start Target Image for Raspberry Pi 5 (20260902) |
| Target | Raspberry Pi 5 Model B, 8 GB, booting from microSD |
| Toolchain | `qcc -Vgcc_ntoaarch64le` (GCC 12.2.0) on an x86_64 Linux host; SDP packages `com.qnx.qnx800.target.sf.camapi` and `com.qnx.qnx800.target.bsp.i2c` for the camera and I2C headers |
| Linux comparison | Raspberry Pi OS trixie, kernel 6.18.60 (stock) and 6.18.65 PREEMPT_RT, GCC 14.2 |

```bash
# On the SDP host
source ~/qnx800/qnxsdp-env.sh
make qnx                                   # build/qnx/{rt_loop,tracker,servod,memload,kernload,membench,cpufreq}
scp build/qnx/* qnxuser@<pi>:~/bin/

# On the Pi (QNX)
sudo ~/bin/rt_loop -p 1000 -d 60 -P 80 -c 3 -x          # 1 kHz loop latency, high-resolution timer
sudo ~/bin/servod -i /dev/i2c1 -a 0x49 -t 300 &         # CRICKIT HAT servos as /dev/servo/{pan,tilt}
echo 90d > /dev/servo/pan                               # move the pan servo to 90 degrees
sudo ~/bin/tracker -u 5 -P 60 -i /dev/servo -t 60       # USB camera -> detect -> servos, with stage timing
sudo sh demo_failover.sh /dev/i2c1 15 300               # crash the vision process, watch it recover

# On Linux (same sources)
make                                       # build/linux/...
sudo ./build/linux/rt_loop -p 1000 -d 60 -P 80 -c 3
```

Full setup, from the QNX license to flashing the SD card: [docs/01](docs/01-host-sdp-setup.md) and [docs/02](docs/02-rpi5-dual-boot.md). Benchmark details: [docs/05](docs/05-latency-benchmark.md). Tracker: [docs/06](docs/06-tracker.md).

## Results so far

QNX 8.0 vs Linux (stock and PREEMPT_RT) on the same Pi 5 at a fixed 1.5 GHz: a 1 ms `SCHED_FIFO` loop on CPU 3 while CPUs 0 to 2 run a background load, 5 minutes × 3 runs per condition (900 000 wake-ups each).

![Idle and memory load](results/2026-11-25-suite/tail-latency-cpu-memory.svg)

![Pipe IPC and UDP load](results/2026-11-25-suite/tail-latency-kernel.svg)

| Worst wake-up per run (µs) | idle | memory 3 × 600 MB/s | pipe IPC | UDP 20k pps |
| --- | --- | --- | --- | --- |
| Linux stock | 13 / 12 / 13 | 93 / 71 / 83 | 13 / 13 / 16 | 15 / 12 / 15 |
| Linux PREEMPT_RT | 13 / 12 / 10 | 61 / 65 / 102 | 16 / 15 / 14 | 13 / 9 / 13 |
| **QNX 8.0** | **5 / 5 / 5** | **61 / 63 / 59** | **11 / 8 / 8** | **8 / 6 / 6** |

QNX has the shortest and most repeatable worst case in every condition; Linux has the lower median under memory and IPC load. Details, percentiles and caveats: [results/2026-11-25-suite](results/2026-11-25-suite/).

The whole robot loop (Nova's camera → UltraFace face detection on ONNX Runtime → servo command), 60 s × 3 runs per condition:

| callback → servo, p50 / max (ms) | idle | memory 3 × 600 MB/s |
| --- | --- | --- |
| Linux stock | 23.2 / 34.4 (28.3 fps) | 30.2 / 33.6 (29.3 fps) |
| Linux PREEMPT_RT | 23.3 / 26.2 (29.4 fps) | 32.1 / 35.9 (29.3 fps) |
| QNX 8.0 | 27.1 / 29.8 (29.3 fps) | **79.6 / 99.4 (12.3 fps)** |

Idle, all three keep up with the camera. Under memory load QNX's face detector slows 3×: on this Pi 5 QNX's DRAM write bandwidth is about half of Linux's, so the same load nearly fills the memory bus. Scheduling stays tight (above), but a throughput workload like inference feels the bandwidth. Nova's servo server moves the head with its own 50 Hz profile, so slower vision should mean a later reaction, not rougher motion. Details: [results/2026-11-27-nova](results/2026-11-27-nova/).

## Hardware

| Part | Notes |
| --- | --- |
| Raspberry Pi 5 8 GB | Two microSD cards: QNX 8.0 QSTI and Raspberry Pi OS (swap to switch OS) |
| USB camera | Nova's own eye camera (ARC International 05a3:9320, 640x480 YUYV): camera unit 5 on QNX after `tools/camera_yuyv.sh`, `/dev/video0` on Linux |
| Adafruit CRICKIT HAT + Nova's servos | Replaces Nova's Mini Mega and servo/power board. Port 2 neck yaw (pan), port 4 face nod joint (tilt), port 3 neck lift (held upright), port 1 face yaw (held at home); powered from its own 5 V DC jack, wired to the Pi with SDA, SCL and GND only. Servo map in [docs/06](docs/06-tracker.md). A PCA9685 also works (`-a 0x40`) |
| 5 V / 4 A USB-C supply | A 5 V / 3 A PD charger undervolted the board |

## Guides

**Start here: [the codelab](docs/codelab.md)**, a step-by-step tutorial from an empty SD card to a face-tracking robot head that survives its AI crashing (about 3 hours). The numbered guides below hold the details and the measurements.

1. [Host and QNX SDP setup](docs/01-host-sdp-setup.md): WSL2 host, myQNX license, QNX Software Center, SDP 8.0.5, toolchain check
2. [Pi 5 setup: Linux and QNX boot media](docs/02-rpi5-dual-boot.md): Raspberry Pi OS, building and flashing the QNX image, the bootloader known issue
3. [Inference, camera and actuator setup](docs/03-hardware-inference.md): camera options, PCA9685 servos, wiring
4. [QNX vs Linux comparison plan](docs/04-comparison-plan.md): test conditions, PREEMPT_RT kernel, fairness controls
5. [Latency benchmark](docs/05-latency-benchmark.md): `rt_loop`, QNX timers, background loads, serial console capture
6. [Tracker](docs/06-tracker.md): USB webcam → detect → servos, with per-stage timing on QNX and Linux

## Repository layout

| Path | Contents |
| --- | --- |
| `src/rt_loop.c` | Periodic real-time loop latency benchmark (QNX 8.0 and Linux from one source) |
| `src/tracker/` | Camera → detect → servo pipeline with per-stage timing (QNX camera API / Linux V4L2, PCA9685 over I2C or via servod) |
| `src/servod/` | QNX resource manager exposing the servos as `/dev/servo/{pan,tilt}`, with a safety watchdog (CRICKIT HAT or PCA9685) |
| `src/memload.c`, `src/kernload.c`, `src/membench.c`, `src/cpufreq.c` | Background loads and measurement helpers |
| `Makefile` | `make` for Linux, `make qnx` for QNX 8.0 aarch64le |
| `tools/run_suite.sh` | Automated latency suite (idle, memory, pipe IPC, UDP) |
| `tools/demo_failover.sh` | Fault-isolation demo on QNX |
| `tools/servo_check.sh` | Servo bring-up: moves pan and tilt one at a time through servod |
| `tools/bl_switch.sh` | Pi 5 bootloader switch helper for bisecting (saves the firmware device tree per version) |
| `tools/udpblast.c` | Fixed-rate UDP traffic generator for the network load |
| `tools/build-rt-kernel.sh`, `tools/install-rt-kernel.sh` | Build a Pi 5 PREEMPT_RT kernel and install it next to the stock kernel |
| `tools/plot_latency.py` | Tail-latency plot (SVG) from `rt_loop` histograms |
| `tools/uart-capture.ps1` | Serial console capture through a Raspberry Pi Debug Probe (Windows) |
| `results/` | Raw histograms, plots and run notes, one folder per run set |
| `docs/` | Setup guides and the experiment plan |

## License

[Apache License 2.0](LICENSE)
