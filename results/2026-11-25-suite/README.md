# Latency suite: QNX 8.0 vs Linux stock vs PREEMPT_RT (2026-11-25)

The main result set. Same Raspberry Pi 5, same 1.5 GHz clock, both OSes on microSD, four background loads, **5 minutes × 3 runs per condition (900 000 wake-ups each)**. No active cooler, but no run was throttled (Linux `get_throttled` 0x0 in all 24 runs; peak SoC 63.7 °C on Linux, 69.7 °C on QNX).

**QNX 8.0 has the shortest worst case in every condition**, and its worst case barely moves between runs. Linux has the lower median under memory and IPC load: QNX trades average latency for a tighter bound.

![Idle and memory load](tail-latency-cpu-memory.svg)

![Pipe IPC and UDP load](tail-latency-kernel.svg)

Percentiles over all three runs (µs, 1 µs buckets); the last column is the max of each run.

| Load | OS | p50 | p99 | p99.9 | p99.99 | p99.999 | max per run |
| --- | --- | --- | --- | --- | --- | --- | --- |
| idle | Linux stock | 2 | 3 | 4 | 6 | 8 | 13 / 12 / 13 |
| idle | Linux PREEMPT_RT | 2 | 2 | 4 | 6 | 9 | 13 / 12 / 10 |
| idle | **QNX 8.0** | 2 | 2 | 3 | **4** | **5** | **5 / 5 / 5** |
| memory 3 × 600 MB/s | Linux stock | 6 | 24 | 45 | 61 | 75 | 93 / 71 / 83 |
| memory 3 × 600 MB/s | Linux PREEMPT_RT | 6 | 20 | 39 | 55 | 67 | 61 / 65 / 102 |
| memory 3 × 600 MB/s | **QNX 8.0** | 11 | 34 | 44 | **52** | **57** | **61 / 63 / 59** |
| pipe IPC 3 pairs | Linux stock | 2 | 4 | 7 | 10 | 13 | 13 / 13 / 16 |
| pipe IPC 3 pairs | Linux PREEMPT_RT | 2 | 3 | 6 | 9 | 14 | 16 / 15 / 14 |
| pipe IPC 3 pairs | **QNX 8.0** | 4 | 5 | 6 | **7** | **8** | **11 / 8 / 8** |
| UDP 20k pps | Linux stock | 2 | 3 | 4 | 7 | 10 | 15 / 12 / 15 |
| UDP 20k pps | Linux PREEMPT_RT | 2 | 3 | 6 | 7 | 9 | 13 / 9 / 13 |
| UDP 20k pps | **QNX 8.0** | 2 | 3 | 4 | **5** | **6** | **8 / 6 / 6** |

## Reading it

- **Idle:** QNX never exceeded 5 µs in 900 000 wake-ups; both Linux kernels reach 10 to 13 µs a few times per run.
- **Memory load:** the hardware dominates (cache and DRAM contention), so all three are an order of magnitude slower. QNX has the highest median (11 µs) but the tightest tail: 59 to 63 µs in every run, while PREEMPT_RT ranged from 61 to 102 µs and stock from 71 to 93 µs.
- **Pipe IPC:** QNX's median rises to 4 µs (pipes go through the `pipe` resource manager, and QNX ran it at its ~9 600 round trips/s per pair ceiling, about 4% less work than Linux's 10 000), yet its tail is the shortest.
- **UDP:** QNX lowest throughout. Packet loss over 18.1 million packets: QNX 1.4%, stock 1.9%, PREEMPT_RT 2.2% (sender: WSL2 on the wired PC).
- PREEMPT_RT vs stock: RT helps at p99 to p99.99 under memory load, but its single worst run (102 µs) was the worst of all; one-off events still dominate the max on Linux.

## Setup

- Raspberry Pi 5 8 GB (rev d04170), 5 V / 4 A supply, bootloader 2026-05-26, no HAT. A Logitech C922 webcam was plugged in but idle during the Linux runs (not during QNX).
- Clock fixed at 1.5 GHz: `arm_freq=1500` on both SD cards, `initial_turbo=0` on QNX; verified with `cpufreq` (1494 to 1499 MHz).
- QNX 8.0 QSTI 20260902; Raspberry Pi OS trixie with 6.18.60 (stock) and 6.18.65-rt+ (PREEMPT_RT, built on the GX10).
- Loop: `rt_loop -p 1000 -d 300 -P 80 -c 3` (QNX adds `-x`, a high-resolution timer).
- Loads on CPUs 0 to 2: `memload -m 64 -r 600` ×3; `kernload pipe -r 10000` on CPU pairs 0↔1, 1↔2, 2↔0; `kernload udp` on CPU 0 receiving `udpblast -r 20000 -s 512` from the PC.
- Run with `tools/run_suite.sh <qnx|linux> <user@pi> <tag> 300 3`; raw per-run histograms `hist_<os>_<load>_r<N>.csv`, merged `hist_<os>_<load>_all.csv`, run logs `run_<os>.log` (temperatures, load rates).

## Limits

- One board, one image per OS, ambient temperature not controlled.
- The memory load is equalized by bandwidth (600 MB/s per core), not by the work each OS could do: unthrottled, QNX copies about half as fast ([membench](../2026-11-25-membench/)).
- QNX pipes could not reach 10 000 round trips/s per pair with three pairs.
