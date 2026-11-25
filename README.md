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

## Results so far

![Tail latency, Linux stock vs PREEMPT_RT vs QNX 8.0 at 1.5 GHz](results/2026-11-25-1500mhz/tail-latency.svg)

Preliminary 30 s runs on the Pi 5 at a fixed 1.5 GHz (1 ms loop, `SCHED_FIFO` 80, CPU 3). With the other three cores copying memory, the worst wake-up is 144 µs on stock Linux, 81 µs on PREEMPT_RT and 60 µs on QNX 8.0. The load ran at about half the memory bandwidth on QNX, so this comparison is not final. Details and caveats: [results/](results/).

## Repository layout

| Path | Contents |
| --- | --- |
| `src/rt_loop.c` | Periodic real-time loop latency benchmark (QNX 8.0 and Linux from one source) |
| `Makefile` | `make` for Linux, `make qnx` for QNX 8.0 aarch64le |
| `tools/uart-capture.ps1` | Serial console capture through a Raspberry Pi Debug Probe (Windows) |
| `tools/build-rt-kernel.sh`, `tools/install-rt-kernel.sh` | Build a Pi 5 PREEMPT_RT kernel and install it next to the stock kernel |
| `tools/plot_latency.py` | Tail-latency plot (SVG) from `rt_loop` histograms |
| `results/` | Raw histograms, plots and run notes, one folder per run set |
| `docs/` | Setup guides and the experiment plan |


## License

[Apache License 2.0](LICENSE)
