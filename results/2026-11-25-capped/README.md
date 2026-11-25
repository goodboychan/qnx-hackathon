# QNX 8.0 vs Linux, same clock, same memory traffic (2026-11-25)

The fairest set so far: same Raspberry Pi 5, same 1.5 GHz clock on both OSes, both booted from microSD with no HAT attached, and a background load that puts the same traffic on the memory bus on both OSes. **Still one 60 s run (60 000 samples) per condition, no active cooler** (SoC at or below 61 °C, `get_throttled` 0x0).

![Tail latency of a 1 ms SCHED_FIFO loop: Linux stock, Linux PREEMPT_RT, QNX 8.0](tail-latency.svg)

Idle, all three stay under 9 µs. With the other three cores copying memory at 600 MB/s each, PREEMPT_RT has the lowest latency at every percentile (max 63 µs), stock Linux and QNX are close to each other (p99.99 59 and 52 µs, max 75 and 87 µs). With one run per condition the differences in the max are within run-to-run noise; they need repeats before any ranking.

| OS | Load | min µs | avg µs | p99 µs | p99.9 µs | p99.99 µs | max µs |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Linux 6.18.60 stock | idle | 2.0 | 2.2 | 2 | 3 | 6 | 8.2 |
| Linux 6.18.65 PREEMPT_RT | idle | 1.9 | 2.1 | 2 | 3 | 6 | 7.0 |
| QNX 8.0 | idle | 2.2 | 2.6 | 3 | 3 | 4 | 5.1 |
| Linux 6.18.60 stock | 3 × 600 MB/s | 2.0 | 9.5 | 25 | 46 | 59 | 74.7 |
| Linux 6.18.65 PREEMPT_RT | 3 × 600 MB/s | 2.9 | 7.7 | 17 | 37 | 47 | 63.4 |
| QNX 8.0 | 3 × 600 MB/s | 2.7 | 10.4 | 30 | 41 | 52 | 86.7 |

## Setup

- Raspberry Pi 5 8 GB (rev d04170), 5 V / 4 A supply, bootloader 2026-05-26, M.2 HAT removed.
- Clock: `arm_freq=1500` on both SD cards, plus `initial_turbo=0` on QNX (the firmware otherwise runs QNX at 2.4 GHz for 60 s after boot). Checked with `cpufreq` before and after each set: 1494 to 1499 MHz.
- Linux: Raspberry Pi OS trixie on microSD (clone of the NVMe install). QNX: QSTI 20260902 on microSD.
- Loop: `rt_loop -p 1000 -d 60 -P 80 -c 3` (1 ms period, `SCHED_FIFO` 80, CPU 3); QNX adds `-x` (high-resolution timer).
- Load: `memload -m 64 -d 63 -r 600` pinned to CPUs 0, 1 and 2. Every instance reported 600.0 MB/s on both OSes. The cap spins instead of sleeping, so the cores stay 100% busy.
- Linux runs started at least 1.5 minutes after boot; the RT run 2 minutes after a reboot.

## What changed from the earlier sets

- `2026-11-25-1500mhz` ran uncapped `memload`, which copies about half as fast on QNX (DRAM writes, see `2026-11-25-membench`), so QNX got half the bus traffic. Linux there also booted from NVMe with the M.2 HAT on PCIe. That set overstated QNX's lead under load.
- Stock Linux idle max dropped from 47.5 µs (NVMe + HAT, measured 2 minutes after boot) to 8.2 µs here.

## Next

Repeat each condition three times for at least 10 minutes with an active cooler, and add a load that exercises the kernel (I/O, IPC), where an RTOS design is expected to differ more than under pure memory traffic.
