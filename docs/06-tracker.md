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

`-a 0x49` selects the CRICKIT HAT: its seesaw firmware gets a 50 Hz PWM frequency on the servo pins and a 16-bit duty cycle per pulse (servo ports 1 to 4 are seesaw pins 17, 16, 15, 14; pan is port 1, tilt port 2). `-a 0x40` drives a PCA9685 instead. Bring-up on QNX: `sudo /bin/sh tools/servo_check.sh /dev/i2c1 0x49` moves pan, then tilt, through 90°, 60°, 120° and back.

Wiring and bring-up:

- Only SDA (pin 3), SCL (pin 5) and GND (pin 6) run between the Pi and the CRICKIT, on jumper wires. The CRICKIT is powered from its own 5 V DC jack and the Pi from USB-C, so servo current never shares the Pi's supply and the CRICKIT does not back-power the Pi through the 5 V header pins. It also leaves room for the Pi's active cooler.
- Nova has five servos and the CRICKIT has four ports: port 1 face yaw (pan), port 2 face pitch (tilt), port 3 neck lift and port 4 the small nodding joint (both held at a fixed pose), and the neck yaw servo at the base stays unplugged (vertical axis, no gravity load).
- `crickit -i /dev/i2c1 info` reads the seesaw hardware ID and firmware date; `crickit -i /dev/i2c1 set PORT US` moves one port without resetting the others, which is how the hold pose for ports 3 and 4 is found.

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

`servod` (`src/servod/servod.c`) is a QNX resource manager that owns the servos and registers `/dev/servo/pan` and `/dev/servo/tilt`. Writing a pulse width (`echo 1500 > /dev/servo/pan`) or an angle (`echo 90d > /dev/servo/pan`) moves a servo; `cat` returns the current pulse. Each `write()` is a QNX message to servod, handled at the sender's priority. A watchdog parks both servos at neutral when no command arrives for `-t` ms. `tracker -i /dev/servo` sends its commands through servod instead of touching I2C itself. Registering a path needs root (`PROCMGR_AID_PATHSPACE`).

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

The servos are parked 0.3 s after the crash, and a restarted tracker is back on camera frames 0.3 s after it starts (the 3 s pause is there so the parked pose is visible on video). Going through servod adds about 18 µs per frame to detected → servo (14 to 39 µs, vs 0.1 µs in direct dry-run mode), about 2% of the ~1 ms capture → servo path.

With a bright target in view the QNX detector found it in 317 of 319 frames; the 6-of-592 result above was the scene, not the OS.
