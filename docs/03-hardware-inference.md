# 3. Inference, Camera and Actuator Setup

The Hailo-8 QNX driver will not be released during the hackathon (QNX Discord reply, Nov 23). Inference defaults to TFLite on the Pi 5 CPU, with OpenMV N6/AE3 offload as the second test condition.

```mermaid
flowchart LR
  subgraph A[Path A]
    CAM[Pi Camera Module 3] -->|CSI| QSF[QSF camera] --> TFL[TFLite inference<br/>Pi 5 CPU]
  end
  subgraph B[Path B]
    OMV[OpenMV N6/AE3<br/>camera + NPU] -->|UART detections| RM[/dev/vision<br/>resource manager/]
  end
  TFL --> CTRL[Control process]
  RM --> CTRL
  CTRL -->|I2C| PCA[CRICKIT HAT seesaw] -->|PWM| SERVO[Pan/tilt servos]
```

Both paths feed the same control process, so the only thing that changes between them is where inference runs.

## Path A: TFLite on the Pi 5 CPU (default)

- Start from the QNX [AI workshop hand-landmark demo](https://github.com/qnx/QNX-AI-workshop) (updated November 2026): QNX Sensor Framework → OpenCV → TFLite (MediaPipe palm + landmark models) → GTK4, with results published over ROS 2. It builds on the Pi itself (`sudo ./configure.sh && ./build.sh`), so no host SDP is needed for it.
- Verified cameras: Pi Camera Module 3, Logitech C270 and C920 (USB). Camera units on the Pi 5: CAM/DISP 0 = unit 3, CAM/DISP 1 = unit 4, USB = unit 5.
- An older alternative is the QNX [AI Camera App](https://gitlab.com/qnx/projects/ai-camera-app) (QSF + TFLite, Apache 2.0).
- Build it with the cross-compile steps in its README. Packages for self-hosted builds may not all be public yet.
- The repo was created in April 2025, before Pi 5 support (January 2026). It may need changes for 8.0.5 and the Pi 5.
- Run inference at a low priority with a sporadic scheduling budget, supervised by HAM.

## Path B: Offload inference to OpenMV

- OpenMV handles the camera and NPU inference and sends only detections (coordinates, confidence, timestamp) to the Pi 5 over UART.
- On QNX, wrap the receiver in a resource manager exposed as `/dev/vision`.
- Connect the OpenMV hardware UART to the Pi 5 GPIO UART. Whether QNX recognises OpenMV's USB virtual COM port is unverified.

| Board | NPU | YOLO speed | Features | Use |
| --- | --- | --- | --- | --- |
| [OpenMV N6](https://docs.openmv.io/openmvcam/quickref/openmv-n6.html) | 600 GOPS INT8 | 30 FPS | 1 MP global shutter, swappable modules | Default pick |
| [OpenMV AE3](https://docs.openmv.io/openmvcam/quickref/openmv-ae3.html) | 204 + 46 GOPS | 25 FPS | 30×30 mm, ToF and IMU | Head-mounted demo |

## Actuators: Pi 5 + I2C servo driver

- The Pi 5 writes angles to a PCA9685 over I2C; the PCA9685 generates PWM in hardware.
- The QNX Pi 5 BSP includes the I2C driver `i2c-dwc-rpi5` ([BSP docs](https://www.qnx.com/developers/docs/BSP8.0/com.qnx.doc.bsp_raspberrypi.bcm2712.rpi5_8.0/topic/driver_commands.html)).
- Tracking uses only two servos (pan and tilt); the other axes stay fixed.
- Direct PWM from Pi 5 GPIO is on hold: hardware PWM support is unverified, and software PWM would mix with the jitter being measured.

**Adafruit CRICKIT HAT (chosen):** It replaces Nova's Mini Mega and Nova's servo/power board. Its seesaw firmware drives four servo channels from hardware timers. Adafruit's library is Linux Python; `src/tracker/servo.c` implements the seesaw servo commands in C for both OSes (`-a 0x49`). Servo power comes from the CRICKIT 5V DC jack ([Adafruit guide](https://learn.adafruit.com/adafruit-crickit-hat-for-raspberry-pi-linux-computers)). Pan is the neck yaw (port 2) and tilt the face nod joint (port 4); the face yaw (port 1) is held at home, and the neck lift (port 3) holds the head up. See [docs/06](06-tracker.md) for the measured servo map.

## Camera options

| Camera | Connection | On QNX | Decision |
| --- | --- | --- | --- |
| Raspberry Pi Camera Module 3 | CSI (CAM/DISP0) | Officially supported by QSTI | Needed for path A |
| Logitech C270 / C920 | USB | Verified by the QNX AI workshop (unit 5) | Simplest option for path A |
| Arducam 16MP | CSI | Unverified | Test whether QSF detects it |
| Arducam OV7675 | Parallel (DVP) | No driver | Excluded |
| OpenMV N6 / AE3 | UART | Just read serial | Path B |

## Wiring notes

- PCA9685 VCC to Pi 5 3.3V; SDA/SCL to the Pi 5 I2C pins. 3.3V logic, so no level shifter is needed.
- Servo power (V+) from a separate 5–6V supply. Do not draw it from the Pi 5's 5V pin.
- Tie together the grounds of the OpenMV, Pi 5, PCA9685 and servo supply.
- OpenMV N6 I/O is not 5V tolerant ([N6 docs](https://docs.openmv.io/openmvcam/quickref/openmv-n6.html)).
- Keep the Pi 5 outside the robot body and run only the servo cables to it.
