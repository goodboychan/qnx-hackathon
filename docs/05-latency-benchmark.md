# 5. Latency Benchmark (`rt_loop`)

`src/rt_loop.c` is a periodic real-time loop that measures wake-up latency: each iteration sleeps until an absolute deadline on `CLOCK_MONOTONIC` and records `actual wake time - deadline`. It is the same metric `cyclictest` reports, and the same source builds for QNX 8.0 and Linux, so the numbers are directly comparable.

## What is QNX-specific

| Feature | QNX 8.0 | Linux |
| --- | --- | --- |
| CPU pinning | `ThreadCtl(_NTO_TCTL_RUNMASK, …)` | `pthread_setaffinity_np()` |
| Timer resolution | `ClockPeriod()` query, and `-t` to request a period | `clock_getres()` |
| CPU count | `_syspage_ptr->num_cpu` | `sysconf(_SC_NPROCESSORS_ONLN)` |
| Real-time policy | `SCHED_FIFO` + `mlockall()` (POSIX) | `SCHED_FIFO` + `mlockall()` |

These live in `pin_to_cpu()` and `print_platform()` under `#ifdef __QNX__`.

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
sudo ./rt_loop -p 1000 -d 60 -P 80 -c 3 -H hist.csv
```

| Option | Meaning | Default |
| --- | --- | --- |
| `-p` | Loop period (µs) | 1000 |
| `-d` | Run time (s) | 60 |
| `-P` | `SCHED_FIFO` priority, 0 = default policy | 80 |
| `-c` | Pin to this CPU | no pinning |
| `-w` | Busy work per iteration (µs), emulates a control step | 0 |
| `-t` | QNX only: request system clock period (µs); returns "Not supported" on QNX 8.0 | keep |
| `-x` | QNX only: `TIMER_PRECISE` high-resolution sleeps instead of tick-rounded ones | off |
| `-H` | Write the latency histogram (1 µs buckets) as CSV | off |

Output is one CSV summary row, prefixed by `#` comment lines describing the platform and settings:

```
# os=Linux kernel=6.18.60+rpt-rpi-2712 cpus=4 clock_res_ns=1
# period_us=1000 duration_s=60 prio=80 cpu=3 work_us=0
os,samples,min_us,avg_us,p50_us,p99_us,p999_us,p9999_us,max_us,overflow,overruns
Linux,60000,...
```

- `overflow`: samples of 10 ms or more (outside the histogram)
- `overruns`: iterations that missed the next deadline entirely

On QNX, timer expiry is rounded to the system clock period (1 ms on the Pi 5; `ClockPeriod()` cannot change it on QNX 8.0). The measured lateness then depends on the phase between the loop's deadlines and the tick, so it changes from run to run (seen: 44 to 984 µs) while staying within about 10 µs inside one run. Either use `-x` (`TIMER_PRECISE`) or compare jitter (max - min) rather than absolute lateness.

## Measurement protocol

Follow the fairness controls in [the comparison plan](04-comparison-plan.md): fixed CPU clock, active cooling, identical background load, console boot on Linux, and the same options on every OS. Run each condition at least three times and keep the histogram CSVs.

## Serial console capture

`tools/uart-capture.ps1` records the Pi 5 UART console through a Raspberry Pi Debug Probe on Windows. It finds the probe by its USB vendor ID (2E8A), or an FTDI adapter (0403) and writes a timestamped log.

```powershell
powershell -ExecutionPolicy Bypass -File tools\uart-capture.ps1 -Seconds 120
# -> %USERPROFILE%\Downloads\pi5-uart.log
```

Connect the probe's UART cable to the Pi 5's 3-pin UART connector (between the HDMI ports), then start the capture before powering on the Pi.
