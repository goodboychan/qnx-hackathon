# Results

Each run set lives in its own dated folder with the raw `rt_loop` histograms (CSV), a plot and a README describing the setup.

| Date | Set | OS conditions | Status |
| --- | --- | --- | --- |
| 2026-11-25 | [preliminary](2026-11-25-preliminary/) | Linux stock, Linux PREEMPT_RT | Smoke test: 30 s runs, no active cooler |

QNX runs are pending: the QNX Quick Start image does not boot on this Pi 5 yet (being debugged with a UART console).

Plots are made with `tools/plot_latency.py` (Python standard library only).
