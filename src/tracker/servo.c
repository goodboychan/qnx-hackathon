/*
 * PCA9685 16-channel PWM driver over I2C, for hobby servos at 50 Hz.
 * QNX: the BSP I2C resource manager (/dev/i2cN) via devctl(DCMD_I2C_SEND).
 * Linux: i2c-dev (/dev/i2c-N) via ioctl(I2C_SLAVE) + write().
 * If the device is a servod directory (/dev/servo), pulses are written as text to
 * /dev/servo/pan and /dev/servo/tilt instead, and servod owns the I2C bus.
 *
 * Adafruit CRICKIT HAT (I2C address 0x49) is driven through its seesaw firmware
 * instead of a PCA9685: the TIMER module sets a 50 Hz PWM on the servo pins and a
 * 16-bit duty cycle per pin. Channels 0-3 map to CRICKIT servo ports 1-4.
 *
 * The seesaw keeps generating the last pulse on every port until it is told otherwise
 * or powered off, so opening the CRICKIT does NOT reset it: a reset would drop the
 * pulse that holds Nova's neck up (port 3, set once with tools `crickit`) and the head
 * would fall forward.
 *
 * Copyright 2026 Chanseok Kang
 * SPDX-License-Identifier: Apache-2.0
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "tracker.h"

#ifdef __QNX__
#include <devctl.h>
#include <hw/i2c.h>
#else
#include <linux/i2c-dev.h>
#include <sys/ioctl.h>
#endif

#define PCA_MODE1 0x00
#define PCA_PRESCALE 0xFE
#define PCA_LED0_ON_L 0x06
#define PCA_OSC_HZ 25000000
#define SERVO_HZ 50

#define CRICKIT_ADDR 0x49
#define SEESAW_TIMER_BASE 0x08
#define SEESAW_TIMER_PWM 0x01
#define SEESAW_TIMER_FREQ 0x02
/* CRICKIT seesaw firmware addresses TIMER outputs by PWM index, not by pin number:
 * servo ports 1..4 (seesaw pins 17, 16, 15, 14) are PWM outputs 3, 2, 1, 0 (Adafruit_Crickit). */
static const uint8_t crickit_servo_pin[4] = { 3, 2, 1, 0 };

static int fd = -1, slave = 0x40, dry = 1, crickit = 0;

/* Nova on the CRICKIT HAT, measured 2026-11-27 with a still target: neck yaw at the base
 * (port 2): +100 us turns the robot to its left and moves the target 0.18 of the image
 * width; face nod joint (port 4): +100 us looks up, 0.20 of the image height; face yaw
 * (port 1): +100 us moves the target only 0.02, because the camera does not turn with
 * the face shell, so it is held at home. Port 3 holds the neck up at 700 us (800 leaned the
 * head forward). The face pitch push rod servo binds and is unplugged. Tilt never goes
 * below level (1650 us): lower, the face's weight leans on the neck lift, which folded once
 * during a deep nod (2026-11-28), and at 1550 us the bottom of the face touches the frame. */
static const struct axis_cfg crickit_axes[AXIS_COUNT] = {
    { "pan", 1, 1320, 1070, 1570, -1 },
    { "tilt", 3, 1650, 1650, 1850, +1 },
    { "face", 0, 1500, 1200, 1800, +1 },
};
static const struct axis_cfg pca_axes[AXIS_COUNT] = {
    { "pan", 0, 1500, 600, 2400, +1 },
    { "tilt", 1, 1500, 600, 2400, +1 },
    { "face", 2, 1500, 600, 2400, +1 },
};
static const struct axis_cfg *axes = pca_axes;
static int servod_fd[AXIS_COUNT] = { -1, -1, -1 }; /* /dev/servo/<axis> when going through servod */

static int i2c_write(const uint8_t *buf, int len)
{
    if (dry)
        return 0;
#ifdef __QNX__
    struct {
        i2c_send_t hdr;
        uint8_t data[8];
    } msg;
    if (len > (int)sizeof msg.data)
        return EINVAL;
    msg.hdr.slave.addr = (uint32_t)slave;
    msg.hdr.slave.fmt = I2C_ADDRFMT_7BIT;
    msg.hdr.len = (uint32_t)len;
    msg.hdr.stop = 1;
    memcpy(msg.data, buf, (size_t)len);
    return devctl(fd, DCMD_I2C_SEND, &msg, sizeof msg.hdr + (size_t)len, NULL);
#else
    return write(fd, buf, (size_t)len) == len ? 0 : errno;
#endif
}

static int reg_write(uint8_t reg, uint8_t val)
{
    const uint8_t b[2] = { reg, val };
    return i2c_write(b, 2);
}

int servo_open(const char *dev, int addr)
{
    slave = addr;
    crickit = addr == CRICKIT_ADDR;
    axes = crickit ? crickit_axes : pca_axes;
    dry = dev == NULL;
    if (dry)
        return 0;
    if (strncmp(dev, "/dev/servo", 10) == 0) {
        for (int i = 0; i < AXIS_COUNT; i++) {
            char path[128];
            snprintf(path, sizeof path, "%s/%s", dev, axes[i].name);
            servod_fd[i] = open(path, O_WRONLY);
            if (servod_fd[i] < 0) {
                perror(path);
                return -1;
            }
        }
        return 0;
    }
    fd = open(dev, O_RDWR);
    if (fd < 0) {
        perror(dev);
        return -1;
    }
#ifndef __QNX__
    if (ioctl(fd, I2C_SLAVE, addr) < 0) {
        perror("I2C_SLAVE");
        return -1;
    }
#endif
    if (crickit) { /* no software reset: it would release the neck (see above) */
        int rc = 0;
        for (int ch = 0; ch < 4 && !rc; ch++) {
            const uint8_t freq[5] = { SEESAW_TIMER_BASE, SEESAW_TIMER_FREQ, crickit_servo_pin[ch], 0, SERVO_HZ };
            rc = i2c_write(freq, 5);
        }
        if (rc) {
            fprintf(stderr, "CRICKIT (seesaw) init at 0x%02x on %s failed: %s\n", addr, dev, strerror(rc));
            return -1;
        }
        return 0;
    }
    const uint8_t prescale = (uint8_t)(PCA_OSC_HZ / (4096.0 * SERVO_HZ) + 0.5) - 1;
    int rc = reg_write(PCA_MODE1, 0x10);          /* sleep, so the prescaler can be set */
    rc = rc ? rc : reg_write(PCA_PRESCALE, prescale);
    rc = rc ? rc : reg_write(PCA_MODE1, 0x20);    /* wake, register auto-increment */
    usleep(1000);                                 /* oscillator start-up (500 us) */
    rc = rc ? rc : reg_write(PCA_MODE1, 0xA0);    /* restart PWM channels */
    if (rc) {
        fprintf(stderr, "PCA9685 init at 0x%02x on %s failed: %s\n", addr, dev, strerror(rc));
        return -1;
    }
    return 0;
}

int servo_set_us(int channel, int pulse_us)
{
    if (servod_fd[0] >= 0) /* through servod only the axes are reachable */
        return channel >= 0 && channel < AXIS_COUNT ? servo_set_axis(channel, pulse_us) : EINVAL;
    if (crickit) {
        if (channel < 0 || channel > 3)
            return EINVAL;
        const unsigned duty = (unsigned)((long)pulse_us * 65535 / (1000000 / SERVO_HZ));
        const uint8_t b[5] = { SEESAW_TIMER_BASE, SEESAW_TIMER_PWM, crickit_servo_pin[channel], (uint8_t)(duty >> 8),
                               (uint8_t)(duty & 0xff) };
        return i2c_write(b, 5);
    }
    const int off = pulse_us * 4096 / (1000000 / SERVO_HZ);
    const uint8_t b[5] = { (uint8_t)(PCA_LED0_ON_L + 4 * channel), 0, 0, (uint8_t)(off & 0xff), (uint8_t)(off >> 8) };
    return i2c_write(b, 5);
}

const struct axis_cfg *servo_axis(int axis)
{
    return axis >= 0 && axis < AXIS_COUNT ? &axes[axis] : NULL;
}

int servo_set_axis(int axis, int pulse_us)
{
    const struct axis_cfg *a = servo_axis(axis);
    if (!a)
        return EINVAL;
    if (pulse_us < a->min_us)
        pulse_us = a->min_us;
    if (pulse_us > a->max_us)
        pulse_us = a->max_us;
    if (servod_fd[axis] >= 0) { /* servod applies its own limits and slew rate */
        char buf[16];
        int n = snprintf(buf, sizeof buf, "%d", pulse_us);
        return write(servod_fd[axis], buf, (size_t)n) == n ? 0 : errno;
    }
    return servo_set_us(a->channel, pulse_us);
}

void servo_close(void)
{
    for (int i = 0; i < AXIS_COUNT; i++) {
        if (servod_fd[i] >= 0)
            close(servod_fd[i]);
        servod_fd[i] = -1;
    }
    if (fd >= 0)
        close(fd);
    fd = -1;
}
