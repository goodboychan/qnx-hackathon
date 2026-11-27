# Nova's robot loop: QNX 8.0 vs Linux (2026-11-27)

The whole robot loop on the same Raspberry Pi 5, on each OS: Nova's USB camera (640x480 YUYV), UltraFace face detection on ONNX Runtime, servo command to the CRICKIT HAT over I2C. `tools/tracker_suite.sh`: tracker on CPU 3 at `SCHED_FIFO` 60 with one inference thread, idle or with the other three cores copying memory at 600 MB/s each, **60 s × 3 runs per condition**.

| OS | Load | fps | detect avg / p99 / max (ms) | callback → servo p50 / p99 / p99.9 / max (ms) |
| --- | --- | ---: | --- | --- |
| QNX 8.0 | idle | 29.3 | 26.0 / 26.4 / 28.7 | 27.1 / 27.5 / 29.3 / 29.8 |
| Linux PREEMPT_RT | idle | 29.4 | 22.1 / 22.2 / 25.0 | 23.3 / 23.4 / 24.4 / 26.2 |
| Linux stock | idle | 28.3 | 22.0 / 22.1 / 33.2 | 23.2 / 23.3 / 24.1 / 34.4 |
| QNX 8.0 | memory 3 × 600 MB/s | **12.3** | **78.7 / 90.3 / 98.1** | **79.6 / 92.5 / 96.5 / 99.4** |
| Linux PREEMPT_RT | memory 3 × 600 MB/s | 29.3 | 30.4 / 32.3 / 34.6 | 32.1 / 33.6 / 33.9 / 35.9 |
| Linux stock | memory 3 × 600 MB/s | 29.3 | 28.9 / 30.6 / 32.4 | 30.2 / 31.8 / 32.2 / 33.6 |

"detect" is the face detector (down-sampling, colour conversion, inference, box decoding); "callback → servo" adds the I2C servo write. Made with `tools/tracker_compare.py` from the per-frame CSVs in `tracker/`; the per-run summaries are in `tracker_suite_*.txt`.

## Reading it

- **Idle, all three keep up with the camera** (29.4 fps). QNX's detector is about 4 ms slower than Linux's (26.0 vs 22.1 ms), which is mostly the ONNX Runtime build (see caveats). The spread is small on all three: p50 to p99.9 is 2.2 ms on QNX, 1.1 ms on PREEMPT_RT and 0.9 ms on stock Linux; stock Linux has the one outlier (34.4 ms).
- **Under memory load QNX loses more than half of its vision throughput.** The detector takes 3× longer (78.7 ms) and the tracker falls to 12.3 fps, while on both Linux kernels it slows by 30 to 40% and still keeps the camera's frame rate.
- The cause is the one found in [`2026-11-25-membench`](../2026-11-25-membench/): on this Pi 5, QNX's DRAM write bandwidth is about half of Linux's (64 MB copy with three cores: 0.64 vs 1.37 GB/s per core). The same 3 × 600 MB/s load therefore fills about 94% of what QNX's three cores can copy, but about 44% on Linux, and the detector waits for memory. Preprocessing stays at 1 to 2 ms and copying the frame first does not help (`TRACKER_ORT_TIMING=1`), so it is the network's own memory traffic that slows down. Why QNX writes to DRAM more slowly is only partly explained ([`2026-11-27-memwrite`](../2026-11-27-memwrite/)): QNX's graphics stack scans out a 1080p frame buffer even with no monitor attached (about 0.5 GB/s), while memory type, page layout, write streaming, physical region and firmware turbo make no difference.
- This does not contradict the [latency suite](../2026-11-25-suite/), where QNX had the shortest worst-case wake-up under the same load. Scheduling decides *when* a task runs; memory bandwidth decides how fast it runs once it is running. The detector is a throughput workload, so it shows the bandwidth.

## What it means for Nova

Nova is built so that a slow or crashed vision process cannot make the head move badly. `servod` owns the servos: it clamps every command, moves with its own trapezoidal profile at 50 Hz and brings the head home if commands stop for 300 ms. Its motion does not depend on the vision rate, so at 12 fps the head should react later rather than move more abruptly (not yet tested on the robot under load). The [failover demo](../../docs/06-tracker.md) shows the same design when vision crashes: on QNX servod starts the head home 0.3 s after the crash and tracking resumes on its own.

## Caveats

- **The ONNX Runtime builds differ.** Both are 1.24.4, but QNX uses the `onnxruntime` package from the QNX open-source repository and Linux the official PyPI wheel. The idle detector times compare the builds as much as the OSes.
- **capture → callback is not comparable** across OSes (QNX camapi stamps the filled buffer, Linux `uvcvideo` the start of the frame) and is left out. It is in the `tracker_suite_*.txt` files.
- **The camera sets the frame rate.** In stock Linux idle run 3 the camera slowed to 25 fps after 10 s (frame intervals of 40 ms; the detector never took more than 26 ms), the usual UVC response to a longer auto-exposure. That run lowers the stock idle fps to 28.3.
- **Whether a face was in view varied** between runs (`target found in N of M frames`). The detector does the same work on every frame either way: QNX idle run 1 (face in 595 frames) and run 2 (none) both average 26.0 ms.
- One person, one room, one Pi; three 60 s runs per condition.

## Setup

- Raspberry Pi 5 8 GB with the active cooler, 5 V / 4 A supply; SoC 47 to 53 °C, Linux `get_throttled` 0x0 in all runs.
- Clock 1.5 GHz on both OSes: the SD card configs of the [latency suite](../2026-11-25-suite/) (`arm_freq=1500`, `initial_turbo=0` on QNX); Linux checked with `cpufreq` (1499 MHz) and `vcgencmd measure_clock arm`.
- QNX 8.0 QSTI 20260902. Raspberry Pi OS trixie, kernels 6.18.60+rpt-rpi-2712 (stock) and 6.18.65-rt+ (PREEMPT_RT). The first Linux runs started 92 s (PREEMPT_RT) and 130 s (stock) after boot.
- Camera: Nova's ARC International 05a3:9320, 640x480 YUYV; QNX needs `tools/camera_yuyv.sh` (restarted before every run, since the QNX camera service sometimes stops delivering frames).
- tracker: `-W 640 -H 480 -t 60 -P 60 -j 1 -a 0x49 -s 8 -F ultraface-rfb320.onnx`, servos written directly over I2C (`-i /dev/i2c1` on QNX, `-i /dev/i2c-1` on Linux), pinned with `on -C 3` / `taskset -c 3`.
- Load: `memload -m 64 -r 600` on CPUs 0, 1 and 2; every instance reported 600.0 MB/s on both OSes.

## Files

- `tracker/<os>_<load>_r<N>.csv`: one row per frame (all timestamps, face position, servo pulses) for each of the 18 runs.
- `tracker_suite_qnx.txt`, `tracker_suite_linux-rt.txt`, `tracker_suite_linux-stock.txt`: per-run summaries and SoC temperatures.
- `qnx-face-40s.csv`, `qnx-red-target-40s.csv`: the first face and red-target tracking runs on the robot (QNX, through `servod`), described in [docs/06](../../docs/06-tracker.md).
