# When the AI Crashes, the Robot Doesn't

![A robot head in profile with a camera eye; an arrow swings it back home](assets/logo/social-2x1.png)

**A face-tracking robot head on QNX 8.0, running on a real Raspberry Pi 5 that drives real servos (no QEMU, no simulator), built so that a failing AI cannot make it move badly.** The vision and the motion run as separate QNX processes: kill the AI in the middle of a move and within 0.3 s the head turns back home, then tracking resumes on its own, with no reboot.

![Replay at a quarter of real speed: the tracker is killed; 301 ms later servod reports the silence and turns the head home, then SLM restarts the tracker, which finds the face and greets it again](assets/demo/crash-replay.gif)

*The crash from the demo video, replayed at 1/4 speed. The four lines are the robot's own log for this run.*

The head came as a kit whose maker has since disappeared, along with the tutorials it promised. We replaced its Arduino Mega with a Raspberry Pi 5 running QNX 8.0 and an Adafruit CRICKIT HAT, and wrote everything that runs on it from scratch, including [the tutorial it never got](docs/codelab.md).

- **Demo video (2:58):** [youtu.be/gEOLMjhV1A4](https://youtu.be/gEOLMjhV1A4)
- **Codelab:** [docs/codelab.md](docs/codelab.md), from an empty SD card to a fail-safe tracking head in about 3 hours
- **Category:** Robotics & Medical
- **Hardware, not emulation:** QNX 8.0 on a Raspberry Pi 5, an Adafruit CRICKIT HAT and the servos of a Creoqode Nova head. The crash timings in this README come from the robot's own log.

### Where to look

| What to check | In the video | In the repository |
| --- | --- | --- |
| It runs on QNX 8.0 on the device | 2:30: `uname -a` on the robot, `pidin` with both processes as uid 1000, SLM listing its components | [How this project uses QNX 8.0](#how-this-project-uses-qnx-80), [Build and run](#build-and-run) |
| A failing AI cannot move the motors badly | 0:00 and 1:43 the tracker is killed and restarted; 2:01 it is frozen, then flooded with an impossible angle; 2:16 a shell writes the same angle to `/dev/servo/pan` and gets the same limit; 2:38 each failure repeated 20 times | `io_write()` and `motion()` in [`src/servod/servod.c`](src/servod/servod.c); [`tools/nova.slm`](tools/nova.slm); [`tools/nova_trials.sh`](tools/nova_trials.sh) |
| It works as a product, not a test rig | 0:14 it recognises and greets me; 1:26 one command starts everything; it looks around when nobody is there | [`tools/nova_start.sh`](tools/nova_start.sh), [`tools/nova_autostart.sh`](tools/nova_autostart.sh) |
| Someone else can build it | | [The codelab](docs/codelab.md) |

### Repeated on the robot

[`tools/nova_trials.sh`](tools/nova_trials.sh) injects each failure 20 times into the running robot and reads servod's own report of the silence ("no command for N ms") from the log. On 2026-12-14 all 60 runs passed:

| Failure, 20 runs each | Passed | servod took over, median / worst |
| --- | --- | --- |
| Tracker killed (`slay -s KILL tracker`) | 20/20 | 312 / 319 ms |
| Tracker frozen (`slay -s STOP tracker`) | 20/20 | 312 / 320 ms |
| Tracker frozen, then `9999` written to `/dev/servo/pan` 40 times | 20/20 | 314 / 320 ms; pan never read above its 1570 µs limit |

In every freeze and wild run the head was home again within the 4 s the script allows (after a kill the new tracker can take the head before it gets there, so that is not checked), and after every run the tracker steered again on its own.

## Why it matters

Robots that share space with people, such as home and companion robots, telepresence heads and service robots in care settings, increasingly let a learned model decide where their motors go. That model is the least predictable software on the robot: it can crash, stall on a slow frame or output an impossible value, and it often runs in the same process, or on the same unprotected OS, as the code that drives the motors. Safety standards for these robots, such as ISO 13482 for personal care robots, expect unexpected motion to be controlled even when software fails.

This project shows a pattern for that on a commodity board. The AI runs in its own QNX process and never touches the motors. A separate resource manager owns them, clamps every command to the joint limits and parks the joints when the AI goes quiet, and SLM restarts the AI. The same split carries over to any robot where a model sits next to a motor: swap UltraFace for a pose or grasp model, and the servo files for a motor driver.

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
- **Faces stay on the robot.** Camera frames are processed in memory on the Pi and are never saved or sent anywhere; the tracker has no network code. Enrolling someone stores only the name you choose and a 128-number SFace embedding in `models/faces/<name>.emb` (`<name>.2.emb` and so on for later enrolments of the same person), and deleting those files makes the robot forget them.
- **It behaves like a product.** One command starts everything (`nova_start.sh`). It slowly looks around when nobody is there.
- **It fails safe.** The tracker never touches the motors. It writes target positions to `/dev/servo`, which belongs to servod. When the tracker dies or stalls, servod notices the silence after 300 ms and brings the head home on its own smooth profile. QNX's System Launch and Monitor (SLM) restarts the tracker at once, and tracking resumes. Freeze the tracker instead (`slay -s STOP tracker`) and servod still brings the head home; write a wild angle (`echo 9999 > /dev/servo/pan`) and servod holds the head at the joint limit.
- **Neither process holds root while the robot runs.** servod needs root only to register `/dev/servo`, then becomes an ordinary user and locks itself out of setuid; the tracker is started as an ordinary user.

## How this project uses QNX 8.0

Everything here builds with the QNX SDP 8.0 toolchain and runs on the Pi 5 under QNX 8.0. Each row points at the QNX-specific code.

| QNX technology | Where | What it does here |
| --- | --- | --- |
| Resource manager and Neutrino message passing | `src/servod/servod.c`: `main()` (`dispatch_create`, `resmgr_attach`, thread pool), `io_write()`, `io_read()` | The servos become files, `/dev/servo/{pan,tilt,face}`. Each `write()` is a message to servod, handled at the sender's priority; servod clamps it and moves the joint itself |
| Microkernel process isolation and restart | `motion()` in `servod.c` (the watchdog); `tools/demo_failover.sh` | Kill the vision process: the head goes home 0.3 s later, the tracker is restarted, tracking resumes. Nothing else on the Pi notices |
| System Launch and Monitor (SLM) and boot | `tools/nova.slm`, started by `tools/nova_start.sh` as its own instance (`slm -n /dev/slm-nova`); `tools/nova_tracker.sh`; `tools/nova_autostart.sh` | Starts the camera setup, servod (ready when `/dev/servo/pan` exists) and the tracker in dependency order, and restarts any that exits. `nova_autostart.sh enable` hooks it into the system's `post_startup.sh` and has the system start the camera service with Nova's configuration, so Nova starts at power-on |
| Abilities and least privilege | `drop_privileges()` in `servod.c` (`setuid`, `procmgr_ability()` locking `PROCMGR_AID_SETUID`); `on -u` in the launch scripts | servod keeps root only to register its paths at start-up; the tracker never has it |
| Real-time scheduling without root | `on_frame()` in `src/tracker/tracker.c` (`pthread_setschedparam`, `SCHED_FIFO` 60); `on -C 3` | The camera callback, including face detection, runs at a fixed real-time priority on its own core |
| QNX Sensor Framework camera API | `src/tracker/cam_qnx.c` (`camera_open`, `camera_start_viewfinder`, `frametimestamp`); `tools/camera_yuyv.sh` | USB camera frames with monotonic capture timestamps; the sensor service restarted with a YUYV configuration for a camera that offers MJPEG first |
| BSP I2C resource manager | `i2c_write()` in `src/tracker/servo.c` (`devctl(DCMD_I2C_SEND)`) | Drives the CRICKIT HAT's seesaw servo outputs |
| QNX open-source packages | `src/tracker/face_ort.c`; `tools/fetch_onnxruntime.sh` | ONNX Runtime 1.24.4 from the QNX package repository (`apk add onnxruntime`) runs the UltraFace face detector and the SFace face recognizer |
| Target and host tools | `on`, `slay`, `pidin`, `slmctl` on the Pi; `dumpifs` on the host | Starting the tracker on one core as an ordinary user, the crash demo, checking the robot's processes; boot image analysis |

Found along the way, with a fix:

- The Quick Start image does not boot with Pi 5 bootloaders from 2026-06-17 on: its `config.txt` says `kernel_address=0x8000000`, but the IFS is linked to run at 0x80000 and newer firmware no longer relocates it. Setting `kernel_address=0x80000` fixes it ([docs/02, known issue](docs/02-rpi5-dual-boot.md#known-issue-qsti-does-not-boot-with-newer-pi-5-bootloaders); upstream PR [qnx/bsp_raspberrypi-bcm2712-rpi5#4](https://github.com/qnx/bsp_raspberrypi-bcm2712-rpi5/pull/4)).

## Build and run

| | |
| --- | --- |
| QNX version | QNX SDP 8.0.5 (QNX 8.0.0 kernel), Quick Start Target Image for Raspberry Pi 5 (20260902) |
| Target | Raspberry Pi 5 Model B, 8 GB, booting from microSD; Adafruit CRICKIT HAT; USB camera |
| Toolchain | `qcc -Vgcc_ntoaarch64le` (GCC 12.2.0) on an x86_64 Linux host; SDP packages `com.qnx.qnx800.target.sf.camapi` and `com.qnx.qnx800.target.bsp.i2c` for the camera and I2C headers |

```bash
# On the SDP host
source ~/qnx800/qnxsdp-env.sh
sh tools/fetch_onnxruntime.sh              # ONNX Runtime 1.24.4 headers and library, SHA-256 pinned
make qnx                                   # build/qnx/{tracker,servod,crickit}
scp build/qnx/{tracker,servod,crickit} tools/{nova_start.sh,nova.slm,nova_tracker.sh,camera_yuyv.sh,demo_failover.sh,servo_check.sh} qnxuser@<pi>:bin/
scp models/ultraface/version-RFB-320.onnx qnxuser@<pi>:models/ultraface-rfb320.onnx

# On the Pi (QNX 8.0)
sudo apk add onnxruntime                   # once
sudo /bin/sh ~/bin/nova_start.sh           # the whole robot, launched and monitored by SLM
sudo slay -s KILL tracker                  # from another shell: crash the AI and watch it recover
```

The [codelab](docs/codelab.md) walks through every step, including the QNX license, flashing the SD card, wiring and finding your own servo map. Details: [docs/01](docs/01-host-sdp-setup.md) (host), [docs/02](docs/02-rpi5-dual-boot.md) (Pi), [docs/06](docs/06-tracker.md) (tracker, servod, the robot). The tracker also builds on Raspberry Pi OS for development (`make`, then `tools/install_tracker_linux.sh`).

## Hardware

| Part | Notes |
| --- | --- |
| Raspberry Pi 5, 8 GB | With the active cooler, booting QNX 8.0 from a microSD card |
| Robot head kit | The Nova robot head from Creoqode, hardware only: shell, five hobby servos, USB eye camera. Its Arduino Mega and servo/power board are not used |
| Adafruit CRICKIT HAT | Drives the servos over I2C (seesaw, 0x49). Powered from its own 5 V DC jack and wired to the Pi with SDA, SCL and GND only. Port 2 neck yaw (pan), port 4 face nod joint (tilt), port 3 neck lift (held upright), port 1 face yaw (held at home); servo map in [docs/06](docs/06-tracker.md). A PCA9685 also works (`-a 0x40`) |
| USB camera | The kit's eye camera (USB 05a3:9320, 640x480 YUYV): camera unit 5 on QNX after `tools/camera_yuyv.sh`, `/dev/video0` on Linux |
| 5 V / 4 A USB-C supply | For the Pi; a 5 V / 3 A PD charger undervolted the board |

Any pan/tilt head with hobby servos and a UVC camera works; [the codelab](docs/codelab.md) shows how to find its servo map.

## Guides

**Start here: [the codelab](docs/codelab.md)**, a step-by-step tutorial from an empty SD card to a face-tracking robot head that survives its AI crashing (about 3 hours). The numbered guides hold the details.

- [01. Host and QNX SDP setup](docs/01-host-sdp-setup.md): WSL2 host, myQNX license, QNX Software Center, SDP 8.0.5, toolchain check
- [02. Pi 5 setup](docs/02-rpi5-dual-boot.md): building and flashing the QNX image, the bootloader known issue
- [03. Inference, camera and actuator setup](docs/03-hardware-inference.md): the early options for inference, camera and servos
- [06. Tracker](docs/06-tracker.md): camera → face detection → servos, servod, the robot's servo map, per-stage timing

## Repository layout

| Path | Contents |
| --- | --- |
| `src/tracker/` | Camera → detect → servo pipeline with per-stage timing: QNX camera API or Linux V4L2, face detection on ONNX Runtime (`face_ort.c`), servos over I2C or through servod, behaviour (greeting, looking around) in `tracker.c` |
| `src/servod/` | QNX resource manager exposing the servos as `/dev/servo/{pan,tilt,face}`, with limits, a motion profile, a watchdog and least privilege |
| `src/crickit.c` | CRICKIT HAT bring-up tool: board info, set or ramp one servo port, LED |
| `models/ultraface/`, `models/sface/` | UltraFace RFB-320 face detector and SFace face recognizer (ONNX), with their licences |
| `assets/logo/` | Logo, Devpost thumbnail, social preview, video end card |
| `assets/demo/` | The crash replay from the demo video, as a GIF for this page |
| `Makefile` | `make` for Linux, `make qnx` for QNX 8.0 aarch64le |
| `tools/nova_start.sh`, `tools/nova.slm`, `tools/nova_tracker.sh`, `tools/nova_autostart.sh`, `tools/nova_log.sh` | Start the whole robot on QNX under its own SLM instance, which launches and monitors servod and the tracker; start it at boot; follow its log |
| `tools/demo_failover.sh` | Fault-isolation demo: crash the vision process, watch it recover |
| `tools/camera_yuyv.sh`, `tools/servo_check.sh`, `tools/nod.sh` | Camera fix, servo bring-up check, a nod for video |
| `tools/fetch_onnxruntime.sh`, `tools/install_tracker_linux.sh` | ONNX Runtime headers and library for the build; a Linux development build of the tracker |
| `tools/bl_switch.sh`, `tools/uart-capture.ps1` | Bootloader bisecting for the boot fix, serial console capture |
| `tools/oak_record.py`, `tools/make_logo.py`, `tools/make_video_graphics.py` | Demo video recording (OAK-D), the logo and the video's diagrams |
| `docs/` | The codelab and the setup guides |

## Credits and license

- Face detector: UltraFace RFB-320 from [Ultra-Light-Fast-Generic-Face-Detector-1MB](https://github.com/Linzaer/Ultra-Light-Fast-Generic-Face-Detector-1MB), MIT licence, in `models/ultraface/`.
- Face recognizer: SFace from the [OpenCV Zoo](https://github.com/opencv/opencv_zoo/tree/main/models/face_recognition_sface), Apache 2.0, in `models/sface/`.
- [ONNX Runtime](https://onnxruntime.ai) 1.24.4, MIT licence, fetched by `tools/fetch_onnxruntime.sh` and not committed.
- Robot head: the Nova kit from Creoqode, hardware only.

This project: [Apache License 2.0](LICENSE).
