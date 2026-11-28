# When the AI Crashes, the Robot Doesn't

![A robot head in profile with a camera eye; an arrow swings it back home](assets/logo/social-2x1.png)

**A face-tracking robot head on QNX 8.0 and a Raspberry Pi 5, built so that a failing AI cannot make it move badly.** The vision and the motion run as separate QNX processes: kill the AI in the middle of a move and within 0.3 s the head turns back home, then tracking resumes on its own, with no reboot.

![Replay at a quarter of real speed: the tracker is killed; 301 ms later servod reports the silence and turns the head home, SLM restarts the tracker, which sees its first frame 610 ms after it starts and greets the face again](assets/demo/crash-replay.gif)

*The crash from the demo video, replayed at 1/4 speed. The four lines are the robot's own log for this run.*

The head came as a kit whose maker has since disappeared, along with the tutorials it promised. We replaced its Arduino Mega with a Raspberry Pi 5 running QNX 8.0 and an Adafruit CRICKIT HAT, and wrote everything that runs on it from scratch, including [the tutorial it never got](docs/codelab.md).

- **Demo video (2:55):** [youtu.be/FhvpcueTXqg](https://youtu.be/FhvpcueTXqg)
- **Codelab:** [docs/codelab.md](docs/codelab.md), from an empty SD card to a fail-safe tracking head in about 3 hours
- **Category:** Robotics & Medical

### Where to look

| What to check | In the video | In the repository |
| --- | --- | --- |
| It runs on QNX 8.0 on the device | 2:13: `uname -a` on the robot, `pidin` with both processes as uid 1000, SLM listing its components | [How this project uses QNX 8.0](#how-this-project-uses-qnx-80), [Build and run](#build-and-run) |
| A failing AI cannot move the motors badly | 1:39 the tracker is killed and restarted; 1:58 it is frozen, then flooded with an impossible angle | `io_write()` and `motion()` in [`src/servod/servod.c`](src/servod/servod.c); [`tools/nova.slm`](tools/nova.slm) |
| It works as a product, not a test rig | 0:00 it recognises and greets me; 1:20 one command starts everything; it looks around when nobody is there | [`tools/nova_start.sh`](tools/nova_start.sh), [`tools/nova_autostart.sh`](tools/nova_autostart.sh) |
| Why QNX, measured, including where it lost | 2:13 the latency and vision charts | [Results](#results) and [`results/`](results/) |
| Someone else can build it | | [The codelab](docs/codelab.md) |

## How it works

```mermaid
flowchart LR
    cam["USB eye camera<br/>QNX camera service"] -- "frames, 29 fps" --> trk["<b>tracker</b> (vision)<br/>UltraFace on ONNX Runtime, 26 ms/frame<br/>SCHED_FIFO 60 on CPU 3, runs as qnxuser"]
    trk -- "write() to /dev/servo/pan, tilt<br/>(QNX messages)" --> srv["<b>servod</b> (motion), a resource manager<br/>clamps to joint limits · 50 Hz smooth profile<br/>300 ms watchdog sends the head home<br/>drops root after start"]
    srv -- "I2C, 50 Hz" --> hw["CRICKIT HAT<br/>neck and face servos"]
    sup["<b>SLM</b> (System Launch and Monitor)<br/>tools/nova.slm"] -. "launches in order,<br/>restarts on any exit" .-> trk
    sup -.-> srv
```

- **It follows you.** The tracker finds faces in the eye camera's frames on the device and steers the neck and the face joint to keep you in the centre.
- **It knows who you are.** The kit was meant to recognise faces, and now it does: a second network (SFace) compares a new face with the enrolled ones, on the device. People it knows get a nod; strangers are watched, not greeted.
- **It behaves like a product.** One command starts everything (`nova_start.sh`). It slowly looks around when nobody is there.
- **It fails safe.** The tracker never touches the motors. It writes target positions to `/dev/servo`, which belongs to servod. When the tracker dies or stalls, servod notices the silence after 300 ms and brings the head home on its own smooth profile. QNX's System Launch and Monitor (SLM) restarts the tracker at once, and it sees its first frame about 0.5 s after it starts. Freeze the tracker instead (`slay -s STOP tracker`) and servod still brings the head home; write a wild angle (`echo 9999 > /dev/servo/pan`) and servod holds the head at the joint limit.
- **Neither process holds root while the robot runs.** servod needs root only to register `/dev/servo` and open the I2C bus, then becomes an ordinary user and locks itself out of setuid; the tracker is started as an ordinary user.

## How this project uses QNX 8.0

Everything here builds with the QNX SDP 8.0 toolchain and runs on the Pi 5 under QNX 8.0. Each row points at the QNX-specific code.

| QNX technology | Where | What it does here |
| --- | --- | --- |
| Resource manager and Neutrino message passing | `src/servod/servod.c`: `main()` (`dispatch_create`, `resmgr_attach`, thread pool), `io_write()`, `io_read()` | The servos become files, `/dev/servo/{pan,tilt,face}`. Each `write()` is a message to servod, handled at the sender's priority; servod clamps it and moves the joint itself |
| Microkernel process isolation and restart | `motion()` in `servod.c` (the watchdog); `tools/demo_failover.sh` | Kill the vision process: the head goes home 0.3 s later, the tracker is restarted, tracking resumes. Nothing else on the Pi notices |
| System Launch and Monitor (SLM) and boot | `tools/nova.slm`, started by `tools/nova_start.sh` as its own instance (`slm -n /dev/slm-nova`); `tools/nova_tracker.sh`; `tools/nova_autostart.sh` | Starts the camera setup, servod (ready when `/dev/servo/pan` exists) and the tracker in dependency order, and restarts any that exits. `nova_autostart.sh enable` hooks it into the system's `post_startup.sh` and has the system start the camera service with Nova's configuration, so Nova is running 14 s after power-on |
| Abilities and least privilege | `drop_privileges()` in `servod.c` (`setuid`, `procmgr_ability()` locking `PROCMGR_AID_SETUID`); `on -u` in the launch scripts | servod keeps root only to register its paths at start-up; the tracker never has it |
| Real-time scheduling without root | `on_frame()` in `src/tracker/tracker.c` (`pthread_setschedparam`, `SCHED_FIFO` 60); `on -C 3` | The camera callback, including face detection, runs at a fixed real-time priority on its own core |
| QNX Sensor Framework camera API | `src/tracker/cam_qnx.c` (`camera_open`, `camera_start_viewfinder`, `frametimestamp`); `tools/camera_yuyv.sh` | USB camera frames with monotonic capture timestamps; the sensor service restarted with a YUYV configuration for a camera that offers MJPEG first |
| BSP I2C resource manager | `i2c_write()` in `src/tracker/servo.c` (`devctl(DCMD_I2C_SEND)`) | Drives the CRICKIT HAT's seesaw servo outputs |
| QNX open-source packages | `src/tracker/face_ort.c`; `tools/fetch_onnxruntime.sh` | ONNX Runtime 1.24.4 from the QNX package repository (`apk add onnxruntime`) runs the UltraFace face detector and the SFace face recognizer |
| High-resolution timers, affinity, syspage | `src/rt_loop.c`: `main()` (`timer_create` + `TIMER_TOLERANCE`), `pin_to_cpu()` (`ThreadCtl(_NTO_TCTL_RUNMASK)`), `print_platform()` (`ClockPeriod`, `_syspage_ptr`) | The 1 kHz latency benchmark that compares QNX with Linux |
| Memory APIs | `src/memwrite.c` (`mem_offset64`, `shm_ctl_special`, `posix_typed_mem_open`, `MAP_PHYS`) | Investigates why DRAM writes are slower on QNX on this board |
| Target and host tools | `on`, `slay`, `pidin`, `hogs` on the Pi; `dumpifs` on the host | Benchmark orchestration; boot image analysis |

Things we found about QNX on the Pi 5 along the way, with fixes or workarounds:

- The Quick Start image does not boot with Pi 5 bootloaders from 2026-06-17 on: its `config.txt` says `kernel_address=0x8000000`, but the IFS is linked to run at 0x80000 and newer firmware no longer relocates it. Setting `kernel_address=0x80000` fixes it ([docs/02, known issue](docs/02-rpi5-dual-boot.md#known-issue-qsti-does-not-boot-with-newer-pi-5-bootloaders); upstream PR [qnx/bsp_raspberrypi-bcm2712-rpi5#4](https://github.com/qnx/bsp_raspberrypi-bcm2712-rpi5/pull/4)).
- QNX starts its graphics stack even with no monitor attached, and the 1080p scan-out costs about 0.5 GB/s of DRAM bandwidth ([memwrite](results/2026-11-27-memwrite/)).
- QNX's default `memset` is 8× slower than its NEON variant; `LIBC_STRINGS=aarch64_neon` selects it ([membench](results/2026-11-25-membench/)).
- The firmware runs QNX at 2.4 GHz for the first 60 s after boot, then 1.5 GHz; `initial_turbo=0` makes the clock predictable.

## Build and run

| | |
| --- | --- |
| QNX version | QNX SDP 8.0.5 (QNX 8.0.0 kernel), Quick Start Target Image for Raspberry Pi 5 (20260902) |
| Target | Raspberry Pi 5 Model B, 8 GB, booting from microSD; Adafruit CRICKIT HAT; USB camera |
| Toolchain | `qcc -Vgcc_ntoaarch64le` (GCC 12.2.0) on an x86_64 Linux host; SDP packages `com.qnx.qnx800.target.sf.camapi` and `com.qnx.qnx800.target.bsp.i2c` for the camera and I2C headers |
| Linux comparison | Raspberry Pi OS trixie, kernel 6.18.60 (stock) and 6.18.65 PREEMPT_RT, GCC 14.2 |

```bash
# On the SDP host
source ~/qnx800/qnxsdp-env.sh
sh tools/fetch_onnxruntime.sh              # ONNX Runtime 1.24.4 headers and library, SHA-256 pinned
make qnx                                   # build/qnx/{tracker,servod,crickit,rt_loop,...}
scp build/qnx/{tracker,servod,crickit} tools/{nova_start.sh,nova.slm,nova_tracker.sh,camera_yuyv.sh,demo_failover.sh,servo_check.sh} qnxuser@<pi>:bin/
scp models/ultraface/version-RFB-320.onnx qnxuser@<pi>:models/ultraface-rfb320.onnx

# On the Pi (QNX 8.0)
sudo apk add onnxruntime                   # once
sudo /bin/sh ~/bin/nova_start.sh           # the whole robot, launched and monitored by SLM
sudo slay -s KILL tracker                  # from another shell: crash the AI and watch it recover
sudo ~/bin/rt_loop -p 1000 -d 60 -P 80 -c 3 -x    # 1 kHz loop latency, high-resolution timer

# On Linux (same sources, natively on the Pi)
make && sudo sh tools/install_tracker_linux.sh
```

The [codelab](docs/codelab.md) walks through every step, including the QNX license, flashing the SD card, wiring and finding your own servo map. Details: [docs/01](docs/01-host-sdp-setup.md) (host), [docs/02](docs/02-rpi5-dual-boot.md) (Pi), [docs/05](docs/05-latency-benchmark.md) (benchmark), [docs/06](docs/06-tracker.md) (tracker, servod, the robot).

## Results

**Scheduling latency.** QNX 8.0 vs Linux (stock and PREEMPT_RT) on the same Pi 5 at a fixed 1.5 GHz: a 1 ms `SCHED_FIFO` loop on CPU 3 while CPUs 0 to 2 run a background load, 5 minutes × 3 runs per condition (900 000 wake-ups each).

![Idle and memory load](results/2026-11-25-suite/tail-latency-cpu-memory.svg)

![Pipe IPC and UDP load](results/2026-11-25-suite/tail-latency-kernel.svg)

| Worst wake-up per run (µs) | idle | memory 3 × 600 MB/s | pipe IPC | UDP 20k pps |
| --- | --- | --- | --- | --- |
| Linux stock | 13 / 12 / 13 | 93 / 71 / 83 | 13 / 13 / 16 | 15 / 12 / 15 |
| Linux PREEMPT_RT | 13 / 12 / 10 | 61 / 65 / 102 | 16 / 15 / 14 | 13 / 9 / 13 |
| **QNX 8.0** | **5 / 5 / 5** | **61 / 63 / 59** | **11 / 8 / 8** | **8 / 6 / 6** |

QNX has the shortest and most repeatable worst case in every condition; Linux has the lower median under memory and IPC load. Details, percentiles and caveats: [results/2026-11-25-suite](results/2026-11-25-suite/).

**The whole robot loop** (camera → face detection → servo command), 60 s × 3 runs per condition:

| callback → servo, p50 / max (ms) | idle | memory 3 × 600 MB/s |
| --- | --- | --- |
| Linux stock | 23.2 / 34.4 (28.3 fps) | 30.2 / 33.6 (29.3 fps) |
| Linux PREEMPT_RT | 23.3 / 26.2 (29.4 fps) | 32.1 / 35.9 (29.3 fps) |
| QNX 8.0 | 27.1 / 29.8 (29.3 fps) | **79.6 / 99.4 (12.3 fps)** |

Idle, all three keep up with the camera. Under memory load QNX's face detector slows 3×: on this Pi 5 QNX's DRAM write bandwidth is lower than Linux's, so the same load nearly fills the memory bus. Scheduling stays tight, but a throughput workload like inference feels the bandwidth. We traced part of it to the always-on display scan-out and ruled out five other causes ([memwrite](results/2026-11-27-memwrite/)). Because servod moves the head on its own profile, slower vision means a later reaction, not unsafe motion. Details: [results/2026-11-27-nova](results/2026-11-27-nova/).

## Hardware

| Part | Notes |
| --- | --- |
| Raspberry Pi 5, 8 GB | With the active cooler. Two microSD cards for the comparison: QNX 8.0 and Raspberry Pi OS |
| Robot head kit | The Nova robot head from cleoqode, hardware only: shell, five hobby servos, USB eye camera. Its Arduino Mega and servo/power board are not used |
| Adafruit CRICKIT HAT | Drives the servos over I2C (seesaw, 0x49). Powered from its own 5 V DC jack and wired to the Pi with SDA, SCL and GND only. Port 2 neck yaw (pan), port 4 face nod joint (tilt), port 3 neck lift (held upright), port 1 face yaw (held at home); servo map in [docs/06](docs/06-tracker.md). A PCA9685 also works (`-a 0x40`) |
| USB camera | The kit's eye camera (USB 05a3:9320, 640x480 YUYV): camera unit 5 on QNX after `tools/camera_yuyv.sh`, `/dev/video0` on Linux |
| 5 V / 4 A USB-C supply | For the Pi; a 5 V / 3 A PD charger undervolted the board |

Any pan/tilt head with hobby servos and a UVC camera works; [the codelab](docs/codelab.md) shows how to find its servo map.

## Guides

**Start here: [the codelab](docs/codelab.md)**, a step-by-step tutorial from an empty SD card to a face-tracking robot head that survives its AI crashing (about 3 hours). The numbered guides hold the details and the measurements.

1. [Host and QNX SDP setup](docs/01-host-sdp-setup.md): WSL2 host, myQNX license, QNX Software Center, SDP 8.0.5, toolchain check
2. [Pi 5 setup: Linux and QNX boot media](docs/02-rpi5-dual-boot.md): Raspberry Pi OS, building and flashing the QNX image, the bootloader known issue
3. [Inference, camera and actuator setup](docs/03-hardware-inference.md): the early options for inference, camera and servos
4. [QNX vs Linux comparison plan](docs/04-comparison-plan.md): test conditions, PREEMPT_RT kernel, fairness controls
5. [Latency benchmark](docs/05-latency-benchmark.md): `rt_loop`, QNX timers, background loads, serial console capture
6. [Tracker](docs/06-tracker.md): camera → face detection → servos, servod, the robot's servo map, per-stage timing on QNX and Linux

## Repository layout

| Path | Contents |
| --- | --- |
| `src/tracker/` | Camera → detect → servo pipeline with per-stage timing: QNX camera API or Linux V4L2, face detection on ONNX Runtime (`face_ort.c`), servos over I2C or through servod, behaviour (greeting, looking around) in `tracker.c` |
| `src/servod/` | QNX resource manager exposing the servos as `/dev/servo/{pan,tilt,face}`, with limits, a motion profile, a watchdog and least privilege |
| `src/crickit.c` | CRICKIT HAT bring-up tool: board info, set or ramp one servo port, LED |
| `src/rt_loop.c` | Periodic real-time loop latency benchmark (QNX 8.0 and Linux from one source) |
| `src/memload.c`, `src/kernload.c`, `src/membench.c`, `src/memwrite.c`, `src/cpufreq.c` | Background loads and measurement helpers |
| `models/ultraface/`, `models/sface/` | UltraFace RFB-320 face detector and SFace face recognizer (ONNX), with their licences |
| `assets/logo/` | Logo, Devpost thumbnail, social preview, video end card |
| `assets/demo/` | The crash replay from the demo video, as a GIF for this page |
| `Makefile` | `make` for Linux, `make qnx` for QNX 8.0 aarch64le |
| `tools/nova_start.sh`, `tools/nova.slm`, `tools/nova_tracker.sh`, `tools/nova_autostart.sh`, `tools/nova_log.sh` | Start the whole robot on QNX under its own SLM instance, which launches and monitors servod and the tracker; start it at boot; follow its log |
| `tools/demo_failover.sh` | Fault-isolation demo: crash the vision process, watch it recover |
| `tools/camera_yuyv.sh`, `tools/servo_check.sh`, `tools/nod.sh` | Camera fix, servo bring-up check, a nod for video |
| `tools/fetch_onnxruntime.sh`, `tools/install_tracker_linux.sh` | ONNX Runtime for both OSes; Linux install for the comparison |
| `tools/run_suite.sh`, `tools/tracker_suite.sh`, `tools/tracker_compare.py`, `tools/plot_latency.py` | Latency suite and robot-loop suite, tables and plots |
| `tools/build-rt-kernel.sh`, `tools/install-rt-kernel.sh`, `tools/bl_switch.sh`, `tools/udpblast.c`, `tools/uart-capture.ps1` | PREEMPT_RT kernel, bootloader bisecting, UDP load, serial console capture |
| `tools/oak_record.py`, `tools/make_logo.py` | Demo video recording (OAK-D) and the logo |
| `results/` | Raw data, plots and run notes, one folder per run set ([index](results/README.md)) |
| `docs/` | The codelab, setup guides and the experiment plan |

## Credits and license

- Face detector: UltraFace RFB-320 from [Ultra-Light-Fast-Generic-Face-Detector-1MB](https://github.com/Linzaer/Ultra-Light-Fast-Generic-Face-Detector-1MB), MIT licence, in `models/ultraface/`.
- Face recognizer: SFace from the [OpenCV Zoo](https://github.com/opencv/opencv_zoo/tree/main/models/face_recognition_sface), Apache 2.0, in `models/sface/`.
- [ONNX Runtime](https://onnxruntime.ai) 1.24.4, MIT licence, fetched by `tools/fetch_onnxruntime.sh` and not committed.
- Robot head: the Nova kit from cleoqode, hardware only.

This project: [Apache License 2.0](LICENSE).
