# Preliminary Linux latency runs (2026-11-25)

Smoke-test runs to validate `rt_loop` on the Pi 5. **Not final results**: no active cooler yet, 30 s runs only, one run per condition.

Setup: Raspberry Pi 5 8 GB (rev d04170), Raspberry Pi OS trixie on NVMe, 5 V 4 A USB-C supply, Ethernet + Wi-Fi up.
Command: `sudo rt_loop -p 1000 -d 30 -P 80 -c 3 -H <hist>.csv` (1 ms period, SCHED_FIFO 80, pinned to CPU 3).
Load: `dd if=/dev/zero of=/dev/null bs=4M` pinned to each of CPUs 0-2.

![Tail latency: fraction of loop iterations at least x µs late](tail-latency.svg)

Under load, both kernels behave the same for 99.9% of iterations; the difference is the tail. The stock kernel's worst case reaches 71 µs, PREEMPT_RT stops at 37 µs.

| Kernel | Load | min µs | avg µs | p99 µs | p99.9 µs | p99.99 µs | max µs | Histogram |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 6.18.60 stock (PREEMPT) | idle | 1.9 | 2.2 | 2 | 4 | 6 | 7.4 | `hist_stock_idle.csv` |
| 6.18.60 stock (PREEMPT) | 3 cores busy | 1.3 | 2.3 | 5 | 17 | 46 | 71.4 | `hist_stock_load.csv` |
| 6.18.65 PREEMPT_RT | idle | 1.8 | 2.2 | 3 | 5 | 7 | 9.7 | `hist_rt_idle.csv` |
| 6.18.65 PREEMPT_RT | 3 cores busy | 1.3 | 2.2 | 5 | 20 | 29 | 36.5 | `hist_rt_load.csv` |

Caveats:
- SoC reached 80 °C under load and hit the soft temperature limit (`get_throttled` 0x80000 on the RT run, 0xe0000 earlier on stock). Final runs need an active cooler.
- 30 000 samples per run; the max and p99.99 values are not yet statistically stable. Final runs should be at least 10 minutes and repeated three times.
- A first RT run taken 20 s after boot (max 88.7 µs under load) was discarded because boot-time services were still starting.

Regenerate the plot:

```bash
tools/plot_latency.py results/2026-11-25-preliminary/tail-latency.svg \
  "Idle" "Linux stock=hist_stock_idle.csv" "Linux PREEMPT_RT=hist_rt_idle.csv" \
  --panel "Other 3 cores busy" "Linux stock=hist_stock_load.csv" "Linux PREEMPT_RT=hist_rt_load.csv"
```
(run from `results/2026-11-25-preliminary/`, with the script path adjusted to `../../tools/plot_latency.py`)
