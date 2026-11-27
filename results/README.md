# Results

Each run set lives in its own dated folder with the raw data (`rt_loop` histograms or per-frame tracker CSVs), plots where made, and a README describing the setup.

| Date | Set | OS conditions | Status |
| --- | --- | --- | --- |
| 2026-11-25 | [preliminary](2026-11-25-preliminary/) | Linux stock, Linux PREEMPT_RT | Smoke test: 30 s runs, no active cooler, up to 2.4 GHz, `dd` load |
| 2026-11-25 | [qnx-prelim](2026-11-25-qnx-prelim/) | QNX 8.0 | Smoke test: 30 s runs, 1.5 GHz, `memload` load |
| 2026-11-25 | [1500mhz](2026-11-25-1500mhz/) | Linux stock, Linux PREEMPT_RT, QNX 8.0 | 1.5 GHz, uncapped `memload`, 30 s; superseded (unequal load) |
| 2026-11-25 | [membench](2026-11-25-membench/) | Linux, QNX | Memory bandwidth: why `memload` is slower on QNX |
| 2026-11-25 | [capped](2026-11-25-capped/) | Linux stock, Linux PREEMPT_RT, QNX 8.0 | Memory load capped at 600 MB/s, 60 s single runs |
| 2026-11-25 | [kernel-load](2026-11-25-kernel-load/) | Linux stock, Linux PREEMPT_RT, QNX 8.0 | Pipe IPC and 10k/20k pps UDP, 60 s single runs |
| 2026-11-25 | [**suite**](2026-11-25-suite/) | Linux stock, Linux PREEMPT_RT, QNX 8.0 | **Main result**: 4 loads × 5 min × 3 runs, 1.5 GHz, SD boot |
| 2026-11-27 | [**nova**](2026-11-27-nova/) | Linux stock, Linux PREEMPT_RT, QNX 8.0 | **The robot loop**: camera → face detection → servo on Nova, idle and memory load, 60 s × 3 runs |
| 2026-11-27 | [memwrite](2026-11-27-memwrite/) | QNX 8.0 | Why DRAM writes are slower on QNX: suspects ruled out, display scan-out found |

Use the `suite` set for scheduling latency and the `nova` set for the robot loop. The 60 s sets before it are smoke tests kept for the record; their single-run maxima are noisier (for example QNX memory load 86.7 µs in `capped`, 59 to 63 µs across the three 5-minute suite runs).

Plots are made with `tools/plot_latency.py` (Python standard library only).
