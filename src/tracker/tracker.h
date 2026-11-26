/*
 * tracker: camera -> detect -> control -> servo pipeline with per-stage timing.
 * Shared declarations for the OS-specific camera back ends and the servo driver.
 *
 * Copyright 2026 Chanseok Kang
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef TRACKER_H
#define TRACKER_H

#include <stdint.h>

/* A view of one camera frame. step = bytes between neighbouring Y samples (1 for planar
 * NV12, 2 for packed YUYV). Chroma: the Cb (u) and Cr (v) sample for pixel (x, y) is at
 * u[(y >> uv_yshift) * uv_stride + (x >> uv_xshift) * uv_step], and the same for v. */
struct frame {
    const uint8_t *y;
    int width, height, stride, step;
    const uint8_t *u, *v;
    int uv_stride, uv_step, uv_xshift, uv_yshift;
    int64_t t_capture_ns; /* driver timestamp, CLOCK_MONOTONIC */
};

typedef void (*frame_cb)(const struct frame *f, void *arg);

/* Camera back end: cam_qnx.c (QNX camera API) or cam_v4l2.c (Linux V4L2). */
int cam_open(const char *dev, int unit, int width, int height);
int cam_run(frame_cb cb, void *arg, volatile int *stop); /* blocks until *stop */
void cam_close(void);
const char *cam_describe(void);

/* Servo driver (servo.c): PCA9685 (0x40) or CRICKIT HAT seesaw (0x49) over I2C, or a
 * servod directory (/dev/servo). dev == NULL -> dry run (no hardware). */
int servo_open(const char *dev, int addr);
int servo_set_us(int channel, int pulse_us); /* raw output channel, no limits */
void servo_close(void);

/* The tracking axes. Each maps to an output channel with a home pulse (head looking
 * straight ahead) and limits that keep the joint away from its mechanical stops.
 * AXIS_BASE turns the whole neck: the face (AXIS_PAN) follows the target quickly, and
 * the neck follows slowly so the face can return to centre. */
enum { AXIS_PAN, AXIS_TILT, AXIS_BASE, AXIS_COUNT };
struct axis_cfg {
    const char *name;
    int channel, home_us, min_us, max_us;
};
const struct axis_cfg *servo_axis(int axis); /* valid after servo_open() */
int servo_set_axis(int axis, int pulse_us);  /* clamped to the axis limits */

int64_t now_ns(void);

#endif
