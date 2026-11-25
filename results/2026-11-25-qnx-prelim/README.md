# Preliminary QNX latency runs (2026-11-25)

First QNX 8.0 runs of `rt_loop` on the Pi 5. **Not final results** and **not yet comparable to the Linux set**: QNX runs at a fixed 1.5 GHz (no cpufreq driver) while the Linux set ran up to 2.4 GHz, and the load differs (`memload` here, `dd` there). No active cooler, 30 s runs, one run per condition.

Setup: Raspberry Pi 5 8 GB (rev d04170), QNX 8.0 QSTI 20260902 on microSD, bootloader 2026-05-26 (see the known issue in `docs/02`), 5 V 4 A supply.
Command: `sudo rt_loop -p 1000 -d 30 -P 80 -c 3 -x -H <hist>.csv` (1 ms period, `SCHED_FIFO` 80, CPU 3, high-resolution timer).
Load: `memload -m 64` pinned with `on -C N` to each of CPUs 0-2 (about 630 MB/s each).

| OS | Load | min µs | avg µs | p99 µs | p99.9 µs | p99.99 µs | max µs | Histogram |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| QNX 8.0 @ 1.5 GHz | idle | 2.2 | 2.6 | 3 | 3 | 4 | 4.7 | `hist_qnx_idle.csv` |
| QNX 8.0 @ 1.5 GHz | 3 cores memload | 12.2 | 23.0 | 46 | 52 | 57 | 60.0 | `hist_qnx_load.csv` |

Notes:
- Without `-x`, QNX wakes on the 1 ms tick grid and the lateness is just the grid phase (44 to 984 µs in earlier runs, about 10 µs spread within a run). Those runs are not kept.
- An earlier loaded run used `dd if=/dev/zero of=/dev/null`; it was dropped because `dd` loads QNX (message passing) and Linux (system calls) differently.
- Next: Linux stock and PREEMPT_RT at `arm_freq=1500` with the same `memload` load, so all three conditions share clock and load.
