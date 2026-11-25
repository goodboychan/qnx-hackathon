# Results

Each run set lives in its own dated folder with the raw `rt_loop` histograms (CSV), a plot and a README describing the setup.

| Date | Set | OS conditions | Status |
| --- | --- | --- | --- |
| 2026-11-25 | [preliminary](2026-11-25-preliminary/) | Linux stock, Linux PREEMPT_RT | Smoke test: 30 s runs, no active cooler, up to 2.4 GHz, `dd` load |
| 2026-11-25 | [qnx-prelim](2026-11-25-qnx-prelim/) | QNX 8.0 | Smoke test: 30 s runs, 1.5 GHz, `memload` load |
| 2026-11-25 | [1500mhz](2026-11-25-1500mhz/) | Linux stock, Linux PREEMPT_RT, QNX 8.0 | **First like-for-like set**: 1.5 GHz, `memload`; 30 s runs |

The first two sets are not comparable with each other (clock and load differ); the 1500mhz set is. See its caveats: `memload` runs at about half the bandwidth on QNX.

Plots are made with `tools/plot_latency.py` (Python standard library only).
