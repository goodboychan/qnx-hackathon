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

/* A luma (Y) view of one camera frame. step = bytes between neighbouring Y samples
 * (1 for planar NV12, 2 for packed YUYV). */
struct frame {
    const uint8_t *y;
    int width, height, stride, step;
    int64_t t_capture_ns; /* driver timestamp, CLOCK_MONOTONIC */
};

typedef void (*frame_cb)(const struct frame *f, void *arg);

/* Camera back end: cam_qnx.c (QNX camera API) or cam_v4l2.c (Linux V4L2). */
int cam_open(const char *dev, int unit, int width, int height);
int cam_run(frame_cb cb, void *arg, volatile int *stop); /* blocks until *stop */
void cam_close(void);
const char *cam_describe(void);

/* PCA9685 servo driver over I2C (servo.c). dev == NULL -> dry run (no hardware). */
int servo_open(const char *dev, int addr);
int servo_set_us(int channel, int pulse_us);
void servo_close(void);

int64_t now_ns(void);

#endif
