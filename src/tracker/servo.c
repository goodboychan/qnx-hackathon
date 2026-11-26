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
#define SEESAW_STATUS_BASE 0x00
#define SEESAW_STATUS_SWRST 0x7F
#define SEESAW_TIMER_BASE 0x08
#define SEESAW_TIMER_PWM 0x01
#define SEESAW_TIMER_FREQ 0x02
/* CRICKIT seesaw firmware addresses TIMER outputs by PWM index, not by pin number:
 * servo ports 1..4 (seesaw pins 17, 16, 15, 14) are PWM outputs 3, 2, 1, 0 (Adafruit_Crickit). */
static const uint8_t crickit_servo_pin[4] = { 3, 2, 1, 0 };

static int fd = -1, slave = 0x40, dry = 1, crickit = 0;
static int servod_fd[2] = { -1, -1 }; /* /dev/servo/{pan,tilt} when going through servod */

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
    dry = dev == NULL;
    if (dry)
        return 0;
    if (strncmp(dev, "/dev/servo", 10) == 0) {
        const char *names[2] = { "pan", "tilt" };
        for (int i = 0; i < 2; i++) {
            char path[128];
            snprintf(path, sizeof path, "%s/%s", dev, names[i]);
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
    if (crickit) {
        const uint8_t reset[3] = { SEESAW_STATUS_BASE, SEESAW_STATUS_SWRST, 0xFF };
        int rc = i2c_write(reset, 3);
        usleep(500000); /* seesaw restarts after a software reset */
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
    if (channel >= 0 && channel < 2 && servod_fd[channel] >= 0) {
        char buf[16];
        int n = snprintf(buf, sizeof buf, "%d", pulse_us);
        return write(servod_fd[channel], buf, (size_t)n) == n ? 0 : errno;
    }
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

void servo_close(void)
{
    for (int i = 0; i < 2; i++)
        if (servod_fd[i] >= 0)
            close(servod_fd[i]);
    servod_fd[0] = servod_fd[1] = -1;
    if (fd >= 0)
        close(fd);
    fd = -1;
}
