# 5. Latency Benchmark (`rt_loop`)

`src/rt_loop.c` is a periodic real-time loop that measures wake-up latency: each iteration sleeps until an absolute deadline on `CLOCK_MONOTONIC` and records `actual wake time - deadline`. It is the same metric `cyclictest` reports, and the same source builds for QNX 8.0 and Linux, so the numbers are directly comparable.

## What is QNX-specific

| Feature | QNX 8.0 | Linux |
| --- | --- | --- |
| CPU pinning | `ThreadCtl(_NTO_TCTL_RUNMASK, …)` | `pthread_setaffinity_np()` |
| Precise periodic wake-up | High-resolution timer: `timer_create()` + `timer_settime(TIMER_TOLERANCE)` before arming (`-x`) | `clock_nanosleep(TIMER_ABSTIME)` |
| Timer resolution | `ClockPeriod()` query | `clock_getres()` |
| CPU count | `_syspage_ptr->num_cpu` | `sysconf(_SC_NPROCESSORS_ONLN)` |
| Real-time policy | `SCHED_FIFO` + `mlockall()` (POSIX) | `SCHED_FIFO` + `mlockall()` |

These live in `pin_to_cpu()`, `print_platform()` and the `cfg.precise` timer setup in `main()`, all under `#ifdef __QNX__`.

## Build

```bash
# Linux (on the Pi, or any Linux host)
make                      # -> build/linux/rt_loop

# QNX 8.0, Raspberry Pi 5 (aarch64le), on the SDP host
source ~/qnx800/qnxsdp-env.sh
make qnx                  # qcc -Vgcc_ntoaarch64le -> build/qnx/rt_loop
scp build/qnx/rt_loop qnxuser@qnxpi.local:~/bin/
```

Tested toolchains:

| Target | Toolchain | Build host |
| --- | --- | --- |
| QNX 8.0 aarch64le | SDP 8.0.5, `qcc -Vgcc_ntoaarch64le` (GCC 12.2.0) | Ubuntu 24.04 container on an x86_64 host |
| Linux aarch64 | GCC 14.2 | Raspberry Pi OS trixie on the Pi 5 |
| Linux x86_64 | GCC 13.3 | Ubuntu 24.04 (WSL2) |

The SDP needs the Linux host packages (`com.qnx.qnx800.host.linux.x86_64`, `.qcc`, `.binutils`, `.misc`); `qcc` is missing without them.

## Run

Real-time scheduling needs root on both OSes.

```bash
sudo ./rt_loop -p 1000 -d 60 -P 80 -c 3 -H hist.csv        # Linux
sudo ./rt_loop -p 1000 -d 60 -P 80 -c 3 -x -H hist.csv     # QNX
```

| Option | Meaning | Default |
| --- | --- | --- |
| `-p` | Loop period (µs) | 1000 |
| `-d` | Run time (s) | 60 |
| `-P` | `SCHED_FIFO` priority, 0 = default policy | 80 |
| `-c` | Pin to this CPU | no pinning |
| `-w` | Busy work per iteration (µs), emulates a control step | 0 |
| `-t` | QNX only: request system clock period (µs); not supported on QNX 8.0 (use `procnto -C` at boot) | keep |
| `-x` | QNX only: sleep on a high-resolution timer instead of the tick-aligned `clock_nanosleep()`; needs root | off |
| `-H` | Write the latency histogram (1 µs buckets) as CSV | off |

The summary row also reports jitter above the run's minimum (`jit_p999_us`, `jit_p9999_us`, `jit_max_us`).

## Background load

`memload` copies between two large buffers in user space with no system calls, so it loads the caches and memory bus the same way on both OSes. Pin one copy per busy CPU:

```bash
for c in 0 1 2; do taskset -c $c ./memload -m 64 -d 63 -r 600 & done   # Linux
for c in 0 1 2; do on -C $c ./memload -m 64 -d 63 -r 600 & done        # QNX
```

Always cap the rate with `-r` (MB/s per instance): unthrottled, QNX copies about half as fast because its DRAM writes are slower ([membench results](../results/2026-11-25-membench/)), so the same program would load the bus less on QNX. The cap spins rather than sleeps, so the core stays fully busy.

For kernel-heavy load, `kernload pipe -r N -c A,B` bounces messages between two processes over pipes, and `kernload udp` receives the datagrams sent by `build/udpblast <pi-ip> -r PPS` from another Linux machine (`make build/udpblast`). On QNX three concurrent pipe pairs top out at about 9 600 round trips/s each (the `pipe` resource manager serializes them), so cap at or below that for a like-for-like run.

`dd if=/dev/zero of=/dev/null` is not a fair load: on QNX every write is a message to a resource manager, on Linux a system call.

Output is one CSV summary row, prefixed by `#` comment lines describing the platform and settings:

```
# os=Linux kernel=6.18.60+rpt-rpi-2712 cpus=4 clock_res_ns=1
# period_us=1000 duration_s=60 prio=80 cpu=3 work_us=0
os,samples,min_us,avg_us,p50_us,p99_us,p999_us,p9999_us,max_us,overflow,overruns
Linux,60000,...
```

- `overflow`: samples of 10 ms or more (outside the histogram)
- `overruns`: iterations that missed the next deadline entirely

**QNX timers: always use `-x` on QNX.** QNX 8.0 is tickless, but ordinary timers, including `clock_nanosleep()`, still expire on the 1 ms tick grid. Without `-x` the measured lateness is the phase between the loop's deadlines and that grid (seen: 44 to 984 µs, different every run, about 10 µs spread within a run). `ClockPeriod()` cannot change the tick on 8.0 (it is a boot-time `procnto -C` option), and `TIMER_PRECISE` is documented as a no-op. With `-x`, `rt_loop` arms a POSIX timer whose tolerance was set below the tick with `timer_settime(TIMER_TOLERANCE)` before arming, which makes it a high-resolution timer ([QNX docs: tolerant and high-resolution timers](https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.prog/topic/timing_tolerance.html)). This needs `PROCMGR_AID_HIGH_RESOLUTION_TIMER`, which root has.

## Measurement protocol

Follow the fairness controls in [the comparison plan](04-comparison-plan.md): fixed CPU clock (`arm_freq=1500` on both SD cards and `initial_turbo=0` on QNX; verify with `cpufreq`), active cooling, identical background load, console boot on Linux, and the same options on every OS. Run each condition at least three times and keep the histogram CSVs.

## Serial console capture

`tools/uart-capture.ps1` records the Pi 5 UART console through a Raspberry Pi Debug Probe on Windows. It finds the probe by its USB vendor ID (2E8A), or an FTDI adapter (0403) and writes a timestamped log.

```powershell
powershell -ExecutionPolicy Bypass -File tools\uart-capture.ps1 -Seconds 120
# -> %USERPROFILE%\Downloads\pi5-uart.log
```

Connect the probe's UART cable to the Pi 5's 3-pin UART connector (between the HDMI ports), then start the capture before powering on the Pi.
