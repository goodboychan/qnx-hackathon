# 6. Tracker: camera → detect → servo, timed end to end

`tracker` turns a pan/tilt head toward the brightest spot in a USB webcam image (point a phone flashlight at it) and timestamps every stage of each frame. One source tree, two camera back ends:

| Part | QNX 8.0 | Linux |
| --- | --- | --- |
| Camera | QNX Sensor Framework camera API (`camera_open`, `camera_start_viewfinder`), `src/tracker/cam_qnx.c`; USB webcam = camera unit 5 on the Pi 5 QSTI | V4L2 mmap capture of YUYV, `src/tracker/cam_v4l2.c` |
| Frame timestamp | `camera_buffer_t.frametimestamp` (µs, `CLOCK_MONOTONIC`) | `v4l2_buffer.timestamp` (`CLOCK_MONOTONIC`) |
| Servos, 50 Hz: Adafruit CRICKIT HAT (seesaw, I2C 0x49) or PCA9685 (0x40) | BSP I2C resource manager, `devctl(fd, DCMD_I2C_SEND, ...)` | i2c-dev, `ioctl(I2C_SLAVE)` + `write()` |

Detection is deliberately simple and constant-time (centroid of luma ≥ threshold on a 4×4 sampling grid), so stage timings reflect the OS and the camera path rather than the detector. A TFLite model (path A in [docs/03](03-hardware-inference.md)) can replace `detect()` later.

## Build

```bash
make                      # build/linux/tracker
make qnx                  # build/qnx/tracker (needs the SDP packages com.qnx.qnx800.target.sf.camapi
                          # and com.qnx.qnx800.target.bsp.i2c for camera_api.h / hw/i2c.h)
```

## Run

```bash
# QNX (USB webcam, servos on a PCA9685 at 0x40)
sudo tracker -u 5 -W 640 -H 480 -t 60 -P 70 -i /dev/i2c1 -a 0x49 -o frames.csv   # CRICKIT HAT
# Linux
sudo ./build/linux/tracker -d /dev/video0 -W 640 -H 480 -t 60 -P 70 -i /dev/i2c-1 -a 0x49 -o frames.csv
```

`-a 0x49` selects the CRICKIT HAT: its seesaw firmware gets a 50 Hz PWM frequency and a 16-bit duty cycle per servo output. The firmware addresses its timer outputs by PWM index, not pin number: servo ports 1 to 4 (seesaw pins 17, 16, 15, 14) are PWM outputs 3, 2, 1, 0; writes that name the pin number are silently ignored. `-a 0x40` drives a PCA9685 instead. Bring-up on QNX: `sudo /bin/sh tools/servo_check.sh /dev/i2c1 0x49` moves pan, then tilt, a little either side of home through servod.

Wiring and bring-up:

- Only SDA (pin 3), SCL (pin 5) and GND (pin 6) run between the Pi and the CRICKIT, on jumper wires. The CRICKIT is powered from its own 5 V DC jack and the Pi from USB-C, so servo current never shares the Pi's supply and the CRICKIT does not back-power the Pi through the 5 V header pins. It also leaves room for the Pi's active cooler.
- Nova has five servos and the CRICKIT has four ports. Measured on the robot one port at a time (2026-11-27), then checked with a still target in view: each joint was moved 100 µs while tracker logged where the target appeared in the image.

| Port | Joint | Home | Direction | Image shift per +100 µs | Use |
| --- | --- | --- | --- | --- | --- |
| 1 | face yaw | 1500 µs | pulse up = face turns to the robot's right | 0.02 of the width | held at home: it turns the face shell, not the camera |
| 2 | neck yaw (base) | 1320 µs | pulse up = robot turns to its left | 0.18 of the width | **pan**, limits 1070 to 1570 |
| 3 | neck lift | 700 µs (neck upright; 800 leans the head forward) | pulse up = leans forward | | held, set once with `crickit` |
| 4 | face nod joint | 1650 µs (face level) | pulse up = looks up | 0.20 of the height | **tilt**, limits 1650 to 1850 (never below level: the face's weight would lean on the neck lift) |

  The face pitch push rod servo binds, hums and heats in its whole range, so it is unplugged; its port now drives the neck yaw. A first version panned with the face yaw (port 1) and the neck following it; the head swung between its limits, because the face yaw barely moves the camera.
- `crickit -i /dev/i2c1 info` reads the seesaw hardware ID and firmware date (this board: hw_id 0x55, product 3957, firmware 2018-10-04). `crickit ... set PORT US` and `crickit ... ramp PORT FROM TO MS` move one port without resetting the others; `crickit ... led R G B` checks that writes reach the board.
- A hobby servo has no position feedback, so its first pulse always jumps to the commanded position. Find a joint's hold pose with the head supported by hand: start at the pose it is in, then ramp a little at a time. The neck needs the most care, since 1500 µs throws the head far forward.
- The seesaw keeps generating the last pulse on every port until it is told otherwise or powered off. `servo_open()` therefore never resets it (a reset drops the neck), and the neck stays up even if every process on the Pi dies.
- `tools/nod.sh` nods the face joint inside the checked range (eased ramps), for video.

Without `-i` the servos are not driven (dry run), so the camera path can be timed before the head is wired. `-T` sets the luma threshold (default 230), `-k` the proportional gain in servo microseconds per unit of normalized error (default 300).

## Output

```
frames 1800 (30.0 fps)
stage                       min      avg      p50      p99    p99.9      max   (microseconds)
capture -> callback         ...
callback -> detected        ...
detected -> servo           ...
capture -> servo            ...
frame interval              ...
```

- **capture → callback**: driver/framework delivery latency. **The two OSes stamp different moments**: QNX camapi stamps when the buffer was filled, Linux `uvcvideo` stamps the start of the frame (`V4L2_BUF_FLAG_TSTAMP_SRC_SOE`, printed as `timestamp=start-of-exposure`), so on Linux this stage includes the whole USB transfer of the frame (about 28 ms at 640x480, 30 fps) and the two are not directly comparable. Compare callback → servo and the frame-interval jitter across OSes instead.
- **callback → detected**: the detector on the CPU
- **detected → servo**: the two I2C writes to the PCA9685
- **capture → servo**: end to end, the number that matters for the control loop
- **frame interval**: camera cadence and its jitter

`-o` writes one row per frame (all timestamps, target position, servo pulses) for plotting.

The I2C device name on QNX depends on the BSP's `i2c-dwc-rpi5` instance; check with `ls /dev/i2c*` on the target (GPIO 2/3 is the usual bus for HATs).

## First runs (2026-11-25, Logitech C922, 640x480, dry run, normal priority, 20 s)

| Stage (µs) | QNX 8.0 avg / max | Linux 6.18 avg / max |
| --- | --- | --- |
| capture → callback | 991 / 1105 (buffer-filled stamp) | 28 858 / 31 981 (start-of-frame stamp) |
| callback → detected | 51 / 107 | 47 / 70 |
| frame interval | 33 328 (32 0xx to 35 9xx) | 33 331 (31 980 to 36 031) |

Both deliver 29.6 to 29.7 fps. The detector found the bright target in 6 of 592 frames on QNX (NV12) but 588 of 594 on Linux (YUYV) with the same threshold; exposure or luma range differs between the two capture paths and still needs checking.

## servod and the fault-isolation demo (QNX)

`servod` (`src/servod/servod.c`) is a QNX resource manager that owns the servos and registers `/dev/servo/pan` and `/dev/servo/tilt`. Writing a pulse width (`echo 1500 > /dev/servo/pan`) or an angle (`echo 90d > /dev/servo/pan`) sets a target; `cat` returns the pulse being sent now. Each `write()` is a QNX message to servod, handled at the sender's priority. `tracker -i /dev/servo` sends its commands through servod instead of touching I2C itself. Registering a path needs root (`PROCMGR_AID_PATHSPACE`).

servod enforces the safety rules itself instead of trusting clients:

- every target is clamped to the axis limits in the table above;
- a 50 Hz motion thread moves each servo toward its target by at most `-s` µs per 20 ms frame, so every move is a ramp;
- when no command arrives for `-t` ms, both axes ramp back home (head looking straight ahead);
- least privilege: root is needed only to register `/dev/servo` (`PROCMGR_AID_PATHSPACE`) and open the I2C bus. With `-U qnxuser` servod then becomes that user and locks itself out of setuid (`procmgr_ability()`, `drop_privileges()`), and `nova_start.sh` and `demo_failover.sh` start the tracker as that user with `on -u`, so neither process holds root while the robot runs.

`tracker` also limits itself to `-s` µs per frame (default 20) when it drives the servos directly.

`tools/demo_failover.sh` runs servod, starts tracker under a respawn loop, kills tracker with SIGKILL, and shows the recovery. Dry run on the Pi 5 (2026-11-25, C922 webcam):

```
12:53:49 starting tracker
# first frame 296 ms after start
12:53:57 >>> killing tracker (simulated crash)
12:53:57 tracker exited (status 137), restarting in 3 s
servod: no command for 304 ms, servos parked at neutral
12:53:58 servo positions 1 s after the crash: pan=1500 tilt=1500
12:54:00 starting tracker
# first frame 296 ms after start
```

servod starts ramping the servos home 0.3 s after the crash (they are parked by the 1 s check), and a restarted tracker is back on camera frames 0.3 s after it starts (the 3 s pause is there so the parked pose is visible on video). Going through servod adds about 18 µs per frame to detected → servo (14 to 39 µs, vs 0.1 µs in direct dry-run mode), about 2% of the ~1 ms capture → servo path.

With a bright target in view the QNX detector found it in 317 of 319 frames; the 6-of-592 result above was the scene, not the OS.

## On the robot (2026-11-27, QNX, Microsoft LifeCam Cinema on Nova's face, through servod)

First closed-loop run with the camera on the head, 30 s, `tracker -i /dev/servo -k 150 -s 10 -T 245`, servod `-t 500 -s 10`. There was no deliberate target: the run checked that the joints carry the camera, and the head followed bright spots in the room.

| Stage (µs) | min | p50 | p99 | max |
| --- | --- | --- | --- | --- |
| capture → callback | 959 | 969 | 1048 | 1143 |
| callback → detected | 58 | 59 | 70 | 109 |
| detected → servo (write to servod) | 12 | 15 | 25 | 38 |
| capture → servo | 1032 | 1044 | 1126 | 1285 |

29.6 fps over 29.5 s. Pan moved between 1451 and 1676 µs while keeping the spot within ±0.08 of the image centre; tilt sat at its lower limit (the spot was below the reachable range). When tracker exited, servod's watchdog fired after 511 ms and ramped the head home.

The camera Nova shipped with (USB `05a3:9320`, "HD USB Camera") lists MJPEG first in its UVC descriptors, then YUY2 (640x480 and 320x240 at 30 fps, larger sizes slower). With the stock sensor configuration the QNX camera service picks MJPEG, the camera API reports only a frame type it does not know (48, past the end of `camera_frametype_t`), and setting `CAMERA_IMGPROP_FORMAT` to YCbYCr or NV12 fails with EINVAL. `tools/camera_yuyv.sh` (run as root) restarts the sensor service with a copy of `/etc/config/sensor/sensor_rpi5.conf` whose USB camera unit has `default_video_format = ycbycr` and `default_video_resolution = 640, 480`; after that the camera opens as NV12 640x480 at 29.4 fps, with capture → callback 1.05 ms (p50) and 1.10 ms (p99). The system file is untouched, so a reboot restores the stock setup.

### Red target, after fixing the camera cable (2026-11-27)

With Nova's own camera (`tools/camera_yuyv.sh`), a phone showing a full-screen red image as the target, `tracker -i /dev/servo -k 150 -s 10 -r 120` and servod `-t 500 -s 10`, 40 s: 1164 frames at 29.4 fps, target found in 1091.

| Stage (µs) | min | p50 | p99 | max |
| --- | --- | --- | --- | --- |
| capture → callback | 1018 | 1045 | 1060 | 1139 |
| callback → detected | 68 | 73 | 84 | 115 |
| detected → servo | 12 | 15 | 20 | 34 |
| capture → servo | 1103 | 1133 | 1154 | 1288 |

The head kept the target near the image centre: median distance 0.05 of the frame width (pan) and 0.06 of the height (tilt), 90th percentile 0.24 and 0.26. Pan used its whole range (1200 to 1800 µs) and was at a limit in 455 frames, when the target was further out than the head may turn. Per-frame data: `results/2026-11-27-nova/qnx-red-target-40s.csv`.

An earlier run stopped receiving frames after 10.7 s, at the moment the head turned to its right limit: the USB cable to the camera was pulled tight, and the QNX camera service does not recover from the camera dropping off the bus until it is restarted (`tools/camera_yuyv.sh`). With slack in the cable the camera ran the full 40 s while the head moved.

## Face tracking (UltraFace on ONNX Runtime)

`tracker -F models/ultraface/version-RFB-320.onnx` tracks a face instead of a red or bright target. `src/tracker/face_ort.c` samples the camera frame down to 320x240, converts it to RGB, runs the UltraFace RFB-320 detector through the ONNX Runtime C API, and steers toward the best-scoring face (the boxes overlapping it are averaged for a steadier centre). The model and its MIT licence are in `models/ultraface/`.

ONNX Runtime 1.24.4 on both systems:

- QNX 8.0: the `onnxruntime` package from the QNX open-source repository (`sudo apk add onnxruntime` on the target). For cross-compiling, `sh tools/fetch_onnxruntime.sh` puts its headers and library in `third_party/onnxruntime-qnx`, and the Makefile builds tracker with `-F` when it finds them.
- Linux: the same script extracts `libonnxruntime` from the official 1.24.4 wheel (aarch64) into `third_party/onnxruntime-linux`; build natively on the Pi.

`-j N` sets the inference threads. With `-j 1` (default) inference runs inside the camera callback thread, so on QNX it runs at the tracker's priority and nothing else is scheduled on its behalf.

First timing on QNX (2026-11-27, 640x480 camera at 29.4 fps, no servos, 5 s per row; "detect" is the whole detector: down-sampling, colour conversion, inference and box decoding):

| Model | Threads | detect avg | p99 | max |
| --- | --- | --- | --- | --- |
| RFB-320 | 1 | 26.3 ms | 26.7 ms | 29.1 ms |
| RFB-320 | 2 | 18.3 ms | 19.1 ms | 20.7 ms |
| RFB-320 | 4 | 18.4 ms | 18.8 ms | 21.2 ms |
| slim-320 | 1 | 23.1 ms | 23.3 ms | 24.9 ms |
| slim-320 | 2 | 16.4 ms | 17.0 ms | 18.8 ms |

Every configuration keeps up with the camera (no frames dropped). With one thread the detector time varies by less than half a millisecond between the median and the 99th percentile. With no face in view, slim-320 reported a face in 30 to 40 of 136 frames at score 0.7 and RFB-320 in 0 or 1, so RFB-320 is the default.

The QNX onnxruntime package prints several hundred "Schema error ... already registered" lines while a session is created (its `libonnx` registers the operator schemas twice) and warns that it does not recognise the CPU vendor; neither affects the results. `face_ort.c` hides stderr during session creation; `TRACKER_ORT_VERBOSE=1` shows it.

### Face tracking on the robot (QNX)

40 s with a person moving in front of Nova, `tracker -F ... -s 8 -i /dev/servo` (one inference thread), servod `-t 500 -s 10 -A 1`: 1167 frames at 29.4 fps, a face found in 1139.

| Stage (µs) | min | p50 | p99 | max |
| --- | --- | --- | --- | --- |
| capture → callback | 1030 | 1063 | 1162 | 1321 |
| callback → detected (face detector) | 24939 | 26055 | 26637 | 28353 |
| detected → servo | 25 | 41 | 52 | 64 |
| capture → servo | 26038 | 27155 | 27764 | 29560 |

The face stayed within 0.05 of the image centre horizontally and 0.025 vertically (medians; 90th percentile 0.14 for both). Tilt spent much of the run at its upper limit (1850 µs) because the face was above the head. Per-frame data: `results/2026-11-27-nova/qnx-face-40s.csv`.

### QNX vs Linux on the robot

`tools/tracker_suite.sh` runs the same loop (direct I2C, one inference thread, CPU 3, `SCHED_FIFO` 60) idle and with three cores copying memory at 600 MB/s, 60 s × 3 runs, on QNX 8.0, PREEMPT_RT and stock Linux. Idle, all three keep the camera's 29.4 fps (detector 26.0 ms on QNX, 22.1 ms on Linux). Under memory load QNX's detector takes 78.7 ms and the tracker falls to 12.3 fps, while Linux slows by 30 to 40% and keeps 29.3 fps: QNX's DRAM write bandwidth on this Pi 5 is about half of Linux's. Table, analysis and caveats: [results/2026-11-27-nova](../results/2026-11-27-nova/). Compare runs with `tools/tracker_compare.py`.

### Face recognition (SFace)

The kit this head came from was meant to recognise faces; with `-R models/sface/sface-2021dec.onnx -D <faces_dir>` the tracker does. When a new face appears (no face for 5 s before), it embeds the face over 5 frames with SFace (OpenCV Zoo, Apache 2.0, `models/sface/`) on the same ONNX Runtime and compares it with the enrolled faces. Someone enrolled (cosine similarity at least `-m`, default 0.30) gets the greeting nod and is named in the log; otherwise it looks again, up to 3 windows of 5 frames, before calling the face a stranger, who is watched but not greeted.

```bash
# enrol: dry run (no -i), keep your face in view; run it 2 or 3 times facing a little left, right, up
~/bin/tracker -u 5 -t 30 -F ~/models/ultraface-rfb320.onnx -R ~/models/sface-2021dec.onnx -D ~/models/faces -E chanseok
# -> # enrolled chanseok from 30 frames: /data/home/qnxuser/models/faces/chanseok.emb (then chanseok.2.emb, ...)
```

`nova_tracker.sh` turns recognition on when the model and at least one enrolled face exist. The model loads in a background thread, so tracking starts without waiting for it (first frame 598 ms at start, 611 ms after a SIGKILL restart, against about 1.1 s when it loaded first). UltraFace gives no landmarks, so instead of SFace's usual five-point alignment the crop is a square around the face box with a 15% margin. On the robot, one enrolled view gave the owner 0.32 to 0.78; with three views (facing ahead, a little left, a little right) three runs in a row gave 0.39, 0.46 and 0.41, all greeted. In an offline check, other people's faces scored at most 0.27. With recognition on, the tracker ran at 27.8 fps and face detection plus embedding took at most 28.3 ms per frame.
