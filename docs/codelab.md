# Codelab: a fail-safe AI robot head on QNX 8.0

*The tutorial our robot kit never got.*

In this codelab you turn a servo robot head into a face-tracking robot that stays safe when its AI crashes. A Raspberry Pi 5 runs QNX 8.0. The face detector and the motor control run as separate QNX processes, so you can kill the AI in the middle of a move and watch the head turn back home and recover on its own.

**Time:** about 3 hours, half of it one-time setup. **Level:** comfortable with a Linux shell and `make`; no QNX experience needed.

## What you'll build

```
 USB camera ──frames──► tracker ──writes /dev/servo/pan, tilt──► servod ──I2C──► CRICKIT HAT ──► servos
                        (vision: face detection,                 (motion: limits, smooth
                         may crash or stall)                      moves, 300 ms watchdog)
                              ▲
                              └── nova_start.sh restarts it after any exit
```

- **tracker** finds faces with a neural network (UltraFace on ONNX Runtime) and decides where the head should look.
- **servod** is a QNX resource manager. It owns the servos and publishes them as files under `/dev/servo`. It clamps every command, moves the joints along a smooth profile and sends the head home when the tracker goes silent.
- **nova_start.sh** starts both and restarts the tracker whenever it exits.

## What you'll learn

- How to get QNX 8.0 running on a Raspberry Pi 5, including a fix for current bootloaders.
- How to drive hobby servos over I2C from QNX, and how to find a robot's servo map safely when the servos have no position feedback.
- How to read a USB camera through the QNX camera API, and what to do when the camera offers only MJPEG by default.
- How to run on-device AI on QNX with ONNX Runtime.
- How to write a QNX resource manager that turns a safety boundary into a file, and how to prove it by crashing the AI.

## What you'll need

| Item | Notes |
| --- | --- |
| Raspberry Pi 5 (4 or 8 GB) | With an active cooler and a 5 V / 5 A USB-C supply; 3 A chargers sag under load |
| microSD card, 32 GB or more | For the QNX image |
| Adafruit CRICKIT HAT for Raspberry Pi | Drives the servos over I2C (seesaw firmware at address 0x49), with its own 5 V DC input |
| 5 V DC supply, 3 A or more, for the CRICKIT | Servo power, kept separate from the Pi |
| Servo head with 2 to 4 hobby servos and a USB camera | We used a robot head kit; any pan/tilt head works |
| 3 female-to-female jumper wires | SDA, SCL, GND |
| x86_64 host: Windows with WSL2 Ubuntu 24.04, or Ubuntu 22.04/24.04 | The QNX SDP runs on x86_64 hosts only |

Everything else is in this repository: <https://github.com/goodboychan/qnx-hackathon>.

---

## Step 1. Set up the QNX SDP host (30 min, one time)

The QNX Software Development Platform (SDP) 8.0 provides the cross-compiler `qcc` and the headers for the camera and I2C APIs. A free non-commercial license is available.

1. Create a myQNX account at [qnx.com/getqnx](https://qnx.com/getqnx), accept the non-commercial license and deploy it to your email. Approval can take up to 30 minutes.
2. Download and run the QNX Software Center installer on the host, then install SDP 8.0.5 and the two extra packages this project uses. [docs/01](01-host-sdp-setup.md) has the details, including how to keep your password out of the shell history.

```bash
QSC=~/qnx/qnxsoftwarecenter/qnxsoftwarecenter_clt
$QSC @$HOME/.qsc_auth -syncLicenseKeys -mirror
$QSC @$HOME/.qsc_auth -cleanInstall -mirrorBaseline qnx800 -installBaseline com.qnx.qnx800 -destination ~/qnx800
$QSC @$HOME/.qsc_auth -destination ~/qnx800 -installPackage com.qnx.qnx800.target.sf.camapi
$QSC @$HOME/.qsc_auth -destination ~/qnx800 -installPackage com.qnx.qnx800.target.bsp.i2c
source ~/qnx800/qnxsdp-env.sh
qcc -V                 # gcc_ntoaarch64le must be in the list
```

**Checkpoint:** `qcc -V` lists `gcc_ntoaarch64le`.

## Step 2. Put QNX 8.0 on the Raspberry Pi 5 (30 min, one time)

QNX provides a ready-made Quick Start Target Image (QSTI) for the Pi 5.

```bash
$QSC @$HOME/.qsc_auth -destination ~/qnx800 -setExperimentalEnabled=true \
    -installPackage com.qnx.qnx800.quickstart.rpi5
cd ~/qnx800/images/rpi5 && sh ./unpack_rpi5_image.sh      # -> rpi5/rpi5.img
```

Flash `rpi5.img` to the microSD card with Raspberry Pi Imager (**Use custom**, no OS customisation).

**Before the first boot, fix one line.** Pi 5 bootloaders from 2026-06-17 on load the image exactly where `kernel_address` says, but the QNX image is linked to run at 0x80000. Open `config.txt` on the card's boot partition and change:

```
kernel_address=0x8000000      # as shipped
kernel_address=0x80000        # use this
```

Without it the Pi shows a black screen and never joins the network. The full analysis is in [docs/02](02-rpi5-dual-boot.md#known-issue-qsti-does-not-boot-with-newer-pi-5-bootloaders), and the fix is documented upstream in [the BSP repository](https://github.com/qnx/bsp_raspberrypi-bcm2712-rpi5/pull/4).

Boot the Pi with Ethernet connected and log in as `qnxuser`:

```bash
ssh qnxuser@qnxpi.local       # or the Pi's IP address
uname -a                      # QNX qnxpi 8.0.0 ... RaspberryPi5 aarch64le
passwd                        # change the default password
```

**Checkpoint:** `uname -a` says QNX 8.0.0.

## Step 3. Build and install (15 min)

On the host:

```bash
git clone https://github.com/goodboychan/qnx-hackathon && cd qnx-hackathon
source ~/qnx800/qnxsdp-env.sh
sh tools/fetch_onnxruntime.sh     # ONNX Runtime 1.24.4 headers and library, SHA-256 checked
make qnx                          # -> build/qnx/{tracker,servod,crickit,...}
```

Copy the programs, scripts and face model to the Pi:

```bash
PI=qnxuser@qnxpi.local
ssh $PI 'mkdir -p ~/bin ~/models'
scp build/qnx/{tracker,servod,crickit} \
    tools/{camera_yuyv.sh,nova_start.sh,nova.slm,nova_tracker.sh,nova_log.sh,nova_autostart.sh,demo_failover.sh,servo_check.sh} $PI:bin/
scp models/ultraface/version-RFB-320.onnx $PI:models/ultraface-rfb320.onnx
scp models/sface/sface-2021dec.onnx $PI:models/sface-2021dec.onnx     # face recognition, used in Step 9
```

On the Pi, install the ONNX Runtime package from the QNX open-source repository (the same build the host linked against):

```bash
sudo apk add onnxruntime
```

**Checkpoint:** `~/bin/tracker -h` prints its usage, which lists `-F face_model.onnx`.

## Step 4. Wire the CRICKIT HAT (15 min)

Do not stack the CRICKIT on the header: the active cooler is in the way, and you do not want servo current on the Pi's 5 V rail. Three jumper wires are enough, because the CRICKIT has its own power input.

| Pi 5 header pin | CRICKIT |
| --- | --- |
| Pin 3 (GPIO 2, SDA) | SDA |
| Pin 5 (GPIO 3, SCL) | SCL |
| Pin 6 (GND) | GND |

Power the CRICKIT from its 5 V DC jack and switch it on. Plug the servos into the servo ports, but keep the head supported by hand the first time: a hobby servo jumps straight to the first pulse it receives.

With the tools copied in Step 3, check that the Pi can talk to the board:

```bash
~/bin/crickit -i /dev/i2c1 info         # hw_id 0x55 (seesaw SAMD09), product 3957
~/bin/crickit -i /dev/i2c1 led 0 0 40   # the CRICKIT's NeoPixel turns blue
```

**Checkpoint:** `info` prints the seesaw hardware ID and the LED lights up.

## Step 5. Find your servo map, safely (30 min)

Hobby servos have no position feedback, so the software must know each joint's home, direction and limits. You find them by moving one joint at a time, in small steps, with the head supported.

1. Start from where the joint is. `crickit ... ramp` moves smoothly from one pulse width to another and does not reset the other ports:

```bash
~/bin/crickit -i /dev/i2c1 ramp 2 1500 1400 800    # port 2 from 1500 us to 1400 us in 0.8 s
```

2. For each port, note which way a larger pulse moves the joint, the pulse that looks straight ahead (home), and how far it can go before it binds or hums. Stop at once if a servo hums, heats or strains.
3. A joint that carries weight (our neck lift) must be held before anything else moves. Set it once; the CRICKIT keeps sending the last pulse even after every program exits:

```bash
~/bin/crickit -i /dev/i2c1 set 3 700        # our neck lift: 700 us holds the head upright
```

4. Write your map into `crickit_axes` in `src/tracker/servo.c`: one row per axis with the PWM channel, home, minimum, maximum and direction. Ours:

```c
{ "pan",  1, 1320, 1070, 1570, -1 },   /* port 2, neck yaw: larger pulse turns to the robot's left */
{ "tilt", 3, 1650, 1650, 1850, +1 },   /* port 4, face nod joint: larger pulse looks up */
{ "face", 0, 1500, 1200, 1800, +1 },   /* port 1, face yaw: held at home */
```

The channel is the CRICKIT's **PWM index, not the port number**: ports 1, 2, 3, 4 are PWM 3, 2, 1, 0. The seesaw firmware silently ignores the wrong number, which looks exactly like a dead servo.

5. Rebuild, copy `servod` and `tracker` again, and let servod move each axis 100 µs either side of its home and back:

```bash
sudo /bin/sh ~/bin/servo_check.sh /dev/i2c1 0x49
```

**Checkpoint:** pan moves a little each way and back to home, then tilt does the same, with no jumps and no humming.

## Step 6. Read the camera (15 min)

The USB camera is camera unit 5 on the Pi 5 image. Run the tracker without `-i`: it then reads the camera and runs the face detector but does not touch the servos (a dry run).

```bash
~/bin/tracker -u 5 -W 640 -H 480 -t 10 -F ~/models/ultraface-rfb320.onnx
```

If it prints a list of frame types and stops, your camera offers MJPEG first and the camera service picked it. Many cheap UVC cameras do. They also offer uncompressed YUYV, and this script restarts the camera service with YUYV 640x480 as the default (a reboot restores the stock setup):

```bash
sudo /bin/sh ~/bin/camera_yuyv.sh
```

**Checkpoint:** with your face in view, the summary shows about 29 fps, `callback -> detected` (the face detector) around 26 ms, and `target found in` most frames.

## Step 7. Close the loop through servod (15 min)

Start the servo server. It needs root only to register its paths under `/dev` and open the I2C bus; `-U` then makes it an ordinary user for good:

```bash
sudo ~/bin/servod -i /dev/i2c1 -a 0x49 -t 300 -s 10 -A 1 -U qnxuser &
# servod: /dev/servo/{pan,tilt,face} ready (/dev/i2c1, watchdog 300 ms, max 10 us/frame, accel 1.0, uid 1000)
```

The servos are now files. Try them from the shell:

```bash
echo 1400 > /dev/servo/pan     # the head turns, smoothly
cat /dev/servo/pan             # the pulse being sent right now
```

Each `write()` is a QNX message to servod, delivered at the writer's priority. servod clamps the value to the axis limits, moves toward it on its own 50 Hz profile, and 300 ms after the last command sends the head home. No client can drive a joint into its stop or leave it pointing somewhere odd.

Now let the tracker steer, at real-time priority on its own core (QNX allows `SCHED_FIFO` priorities up to 63 without root):

```bash
on -C 3 ~/bin/tracker -u 5 -W 640 -H 480 -t 60 -P 60 -s 8 -F ~/models/ultraface-rfb320.onnx -i /dev/servo
```

**Checkpoint:** the head turns to keep your face in the centre of the image as you move.

## Step 8. Crash the AI on purpose (10 min)

This is the point of the design. With servod and the tracker running, open a second shell on the Pi and kill the tracker the way a crash would:

```bash
sudo slay -s KILL tracker
```

servod prints `no command for 3xx ms, head returning home` and the head turns back to look straight ahead. Nothing else on the Pi notices.

`tools/demo_failover.sh` runs the whole sequence with timestamps: servod, the tracker under a respawn loop, a SIGKILL after N seconds, the head going home, the restart:

```bash
sudo slay servod                                  # stop the servod from Step 7 first
sudo /bin/sh ~/bin/demo_failover.sh /dev/i2c1 15 300 face
```

**Checkpoint:** after the kill, servod reports the watchdog about 0.3 s later, and the restarted tracker prints `first frame ... ms after start` and finds your face again.

## Step 9. One command for the whole robot, and faces it knows (15 min)

`nova_start.sh` is the product version of Step 8. It starts its own instance of QNX's System Launch and Monitor (SLM) with `nova.slm`, which describes three components and their dependencies: the camera fix, servod (ready once `/dev/servo/pan` exists) and the tracker with behaviour switched on (`-B`): a two-dip nod for a new face, and a slow look around when nobody has been in view for a few seconds. SLM restarts the tracker as soon as it exits for any reason, and if the camera had stopped delivering frames, `nova_tracker.sh` restarts the camera service first.

```bash
sudo slay servod tracker 2>/dev/null
sudo /bin/sh ~/bin/nova_start.sh            # Ctrl-C to stop, or `touch /tmp/nova.stop`
sh ~/bin/nova_log.sh                        # from another shell: the log, live
```

**Checkpoint:** walk into view and the head nods hello; step away and it starts looking around. Kill the tracker again: the log shows `slm: Component 'tracker' ... terminated unexpectedly` and the restart. `sudo slmctl -n /dev/slm-nova "listall -v"` lists the components and their state.

Two more ways to misbehave, both in the demo video: freeze the tracker, then flood servod with an impossible angle. This one-liner does both and lets the tracker go again:

```sh
slay -s STOP tracker; sleep 4; i=0; while [ $i -lt 60 ]; do echo 9999 > /dev/servo/pan; sleep 0.05; i=$((i+1)); done; sleep 3; slay -s CONT tracker
```

About 0.3 s after the freeze, servod sends the head home. The 9999 µs requests turn the head only as far as the pan limit, and 0.3 s after the last one it goes home again. When the tracker resumes, it sees the gap in its frames and exits; `nova_tracker.sh` restarts the camera service and SLM restarts the tracker.

To start Nova at power-on, run `sudo /bin/sh ~/bin/nova_autostart.sh enable` (copy `nova_autostart.sh` to `~/bin` first). It adds Nova to the end of the system's `post_startup.sh` and has the system start the camera service with Nova's YUYV configuration, so the service comes up only once: restarting it while it is still bringing the USB camera up can break the camera's stream until the camera is unplugged. `disable` restores the original file. Only enable it when the servo supply stays on, so the neck keeps holding the head across reboots.

**Teach it who you are.** The kit this codelab grew out of was meant to recognise faces; a second network does that here. Sit in front of the camera and enrol yourself, without `-i` so the head stays still. Run it two or three times, facing a little left, right and up; each run adds one view (`you.emb`, `you.2.emb`, ...):

```bash
~/bin/tracker -u 5 -t 30 -F ~/models/ultraface-rfb320.onnx \
    -R ~/models/sface-2021dec.onnx -D ~/models/faces -E you
# enrolled you from 30 frames: /data/home/qnxuser/models/faces/you.emb
```

Start Nova again: `nova_tracker.sh` switches recognition on as soon as a face is enrolled. Now only people it knows get the nod, and the log names them (`hello, you (similarity 0.64) - nodding`); a face it does not know is followed but not greeted. Recognition loads in the background, so it never delays the restart after a crash.

**Checkpoint:** you get the nod and your name in the log; someone who is not enrolled gets `a face I do not know`.

`sh ~/bin/nova_log.sh` follows the log with only the lines that matter (toybox `tail -f` cannot follow a file on QNX 8.0).

## Step 10 (optional). Measure it (20 min)

Every frame is timestamped from the camera to the servo command. Add `-o frames.csv` to the tracker for one row per frame (`capture_ns`, `callback_ns`, `detected_ns`, `servo_ns`, the face position and the servo pulses), and the run ends with a table of each stage's min, average, percentiles and max.

The same sources build for Linux (`make` on Raspberry Pi OS uses a V4L2 camera back end), so you can compare operating systems on the same robot. `tools/tracker_suite.sh` runs the loop idle and under memory load; `tools/run_suite.sh` measures the wake-up latency of a 1 ms real-time loop. Our results and their caveats: [results/2026-11-25-suite](../results/2026-11-25-suite/) (scheduling latency) and [results/2026-11-27-nova](../results/2026-11-27-nova/) (the robot loop).

## Troubleshooting

| Symptom | Check |
| --- | --- |
| Black screen, no network after flashing | `kernel_address=0x80000` in `config.txt` (Step 2) |
| `crickit info` fails | SDA/SCL swapped, GND missing, or the CRICKIT not powered from its own jack |
| A servo never moves but `led` works | PWM index instead of port number in `crickit_axes` (Step 5) |
| A servo hums or gets warm | It is pushing against a stop: narrow its limits, or unplug it |
| Servos shudder while moving | A program rewriting the PWM frequency on every step; servod and `crickit` set it once |
| Tracker lists frame types and exits | Run `camera_yuyv.sh` (Step 6) |
| Frames stop after a while | Camera cable pulled tight as the head turns, or the camera service stalled: give the cable slack; `nova_start.sh` restarts the service |
| `servod` cannot register `/dev/servo` | It needs root: start it with `sudo` |
| Pi undervoltage, random resets | Use a 5 V / 5 A supply for the Pi, and power the servos from the CRICKIT's own jack |

## Where to go next

- Add behaviours: `src/tracker/tracker.c` has the greeting nod and the idle scan as small state machines; gestures or gaze are next.
- Try another detector: `src/tracker/face_ort.c` wraps the ONNX Runtime C API; any model with a similar output can replace UltraFace.
- Read [docs/06](06-tracker.md) for every tracker option and the measurements behind this codelab.
