# Results

Each run set lives in its own dated folder with the raw `rt_loop` histograms (CSV), a plot and a README describing the setup.

| Date | Set | OS conditions | Status |
| --- | --- | --- | --- |
| 2026-11-25 | [preliminary](2026-11-25-preliminary/) | Linux stock, Linux PREEMPT_RT | Smoke test: 30 s runs, no active cooler, up to 2.4 GHz, `dd` load |
| 2026-11-25 | [qnx-prelim](2026-11-25-qnx-prelim/) | QNX 8.0 | Smoke test: 30 s runs, 1.5 GHz, `memload` load |
| 2026-11-25 | [1500mhz](2026-11-25-1500mhz/) | Linux stock, Linux PREEMPT_RT, QNX 8.0 | 1.5 GHz, uncapped `memload`, 30 s; superseded (unequal load) |
| 2026-11-25 | [membench](2026-11-25-membench/) | Linux, QNX | Memory bandwidth: why `memload` is slower on QNX |
| 2026-11-25 | [capped](2026-11-25-capped/) | Linux stock, Linux PREEMPT_RT, QNX 8.0 | **Reference, memory load**: 1.5 GHz, SD boot, no HAT, `memload` capped at 600 MB/s, 60 s |
| 2026-11-25 | [kernel-load](2026-11-25-kernel-load/) | Linux stock, Linux PREEMPT_RT, QNX 8.0 | **Reference, kernel load**: pipe IPC and 10k/20k pps UDP, same setup, 60 s |

Use the `capped` set: same clock, same boot media and the same memory traffic on both OSes. Earlier sets are kept for the record.

Plots are made with `tools/plot_latency.py` (Python standard library only).
