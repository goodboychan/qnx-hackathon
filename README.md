# QNX Hackathon: Real-Time Control on Raspberry Pi 5

This project compares the camera → inference → servo control-loop latency of QNX 8.0 and Linux (including PREEMPT_RT) on a Raspberry Pi 5.

## Current setup

| Media | OS | Access |
| --- | --- | --- |
| microSD 128 GB | QNX SDP 8.0 Quick Start Target Image (rpi5, 2026-09-02) | `ssh qnxuser@qnxpi.local` |
| NVMe SSD | Raspberry Pi OS (64-bit, Desktop) | `ssh <user>@rpi5-linux.local` |

The bootloader uses `BOOT_ORDER=0xf461`: with the SD card inserted the Pi boots QNX; without it, it boots Linux from the SSD.

## Guides

1. [Host and QNX SDP setup](docs/01-host-sdp-setup.md): WSL2 host, myQNX license, QNX Software Center, SDP 8.0.5, Hailo package check, toolchain check
2. [Pi 5 dual boot (Linux on SSD + QNX on SD)](docs/02-rpi5-dual-boot.md): Raspberry Pi OS on the SSD, boot order, building and flashing the QNX image
3. [Inference, camera and actuator setup](docs/03-hardware-inference.md): path A (TFLite on the Pi 5 CPU) / path B (OpenMV offload), PCA9685 servos, wiring
4. [QNX vs Linux comparison plan](docs/04-comparison-plan.md): test conditions, PREEMPT_RT kernel, fairness controls
5. [Latency benchmark](docs/05-latency-benchmark.md): `rt_loop` build and run, QNX-specific code, serial console capture
6. [Tracker](docs/06-tracker.md): USB webcam → detect → PCA9685 servos, with per-stage timing on QNX and Linux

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

## Repository layout

| Path | Contents |
| --- | --- |
| `src/rt_loop.c` | Periodic real-time loop latency benchmark (QNX 8.0 and Linux from one source) |
| `src/tracker/` | Camera → detect → servo pipeline with per-stage timing (QNX camera API / Linux V4L2, PCA9685 over I2C) |
| `src/memload.c`, `src/kernload.c`, `src/membench.c`, `src/cpufreq.c` | Background loads and measurement helpers |
| `Makefile` | `make` for Linux, `make qnx` for QNX 8.0 aarch64le |
| `tools/uart-capture.ps1` | Serial console capture through a Raspberry Pi Debug Probe (Windows) |
| `tools/build-rt-kernel.sh`, `tools/install-rt-kernel.sh` | Build a Pi 5 PREEMPT_RT kernel and install it next to the stock kernel |
| `tools/plot_latency.py` | Tail-latency plot (SVG) from `rt_loop` histograms |
| `results/` | Raw histograms, plots and run notes, one folder per run set |
| `docs/` | Setup guides and the experiment plan |


## License

[Apache License 2.0](LICENSE)
