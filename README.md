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

Original working document: Claude Docs "QNX SDP 8.0 설치 가이드 (Pi 5 + Hailo 확인)"
