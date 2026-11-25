# Results

Each run set lives in its own dated folder with the raw `rt_loop` histograms (CSV), a plot and a README describing the setup.

| Date | Set | OS conditions | Status |
| --- | --- | --- | --- |
| 2026-11-25 | [preliminary](2026-11-25-preliminary/) | Linux stock, Linux PREEMPT_RT | Smoke test: 30 s runs, no active cooler, up to 2.4 GHz, `dd` load |
| 2026-11-25 | [qnx-prelim](2026-11-25-qnx-prelim/) | QNX 8.0 | Smoke test: 30 s runs, 1.5 GHz, `memload` load |

The two sets are not directly comparable yet (clock and load differ). The next set runs all three OS conditions at 1.5 GHz with `memload`.

Plots are made with `tools/plot_latency.py` (Python standard library only).
