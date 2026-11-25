# 6. Tracker: camera → detect → servo, timed end to end

`tracker` turns a pan/tilt head toward the brightest spot in a USB webcam image (point a phone flashlight at it) and timestamps every stage of each frame. One source tree, two camera back ends:

| Part | QNX 8.0 | Linux |
| --- | --- | --- |
| Camera | QNX Sensor Framework camera API (`camera_open`, `camera_start_viewfinder`), `src/tracker/cam_qnx.c`; USB webcam = camera unit 5 on the Pi 5 QSTI | V4L2 mmap capture of YUYV, `src/tracker/cam_v4l2.c` |
| Frame timestamp | `camera_buffer_t.frametimestamp` (µs, `CLOCK_MONOTONIC`) | `v4l2_buffer.timestamp` (`CLOCK_MONOTONIC`) |
| Servos (PCA9685, 50 Hz) | BSP I2C resource manager, `devctl(fd, DCMD_I2C_SEND, ...)` | i2c-dev, `ioctl(I2C_SLAVE)` + `write()` |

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
sudo tracker -u 5 -W 640 -H 480 -t 60 -P 70 -i /dev/i2c1 -o frames.csv
# Linux
sudo ./build/linux/tracker -d /dev/video0 -W 640 -H 480 -t 60 -P 70 -i /dev/i2c-1 -o frames.csv
```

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
