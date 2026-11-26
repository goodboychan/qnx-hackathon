/*
 * crickit: bring-up tool for the Adafruit CRICKIT HAT (seesaw firmware) over I2C.
 *
 *   crickit -i /dev/i2c1 info            hardware ID and firmware version
 *   crickit -i /dev/i2c1 set PORT US     servo port 1-4 to a pulse width in microseconds
 *   crickit -i /dev/i2c1 ramp PORT FROM TO MS   move smoothly (eased), one step per 20 ms servo frame
 *   crickit -i /dev/i2c1 off PORT        stop the pulses on a port (servo goes limp)
 *   crickit -i /dev/i2c1 led R G B       set the on-board NeoPixel (checks that writes work)
 *
 * "set" does not reset the seesaw, so other ports keep their pulses. Use it to find the
 * pulse widths that hold the head in a good pose before running servod or tracker.
 * QNX: /dev/i2cN via devctl(); Linux: /dev/i2c-N via i2c-dev. Default address 0x49.
 *
 * Copyright 2026 Chanseok Kang
 * SPDX-License-Identifier: Apache-2.0
 */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef __QNX__
#include <devctl.h>
#include <hw/i2c.h>
#else
#include <linux/i2c-dev.h>
#include <sys/ioctl.h>
#endif

#define STATUS_BASE 0x00
#define STATUS_HW_ID 0x01
#define STATUS_VERSION 0x02
#define TIMER_BASE 0x08
#define TIMER_PWM 0x01
#define TIMER_FREQ 0x02
#define SEESAW_HW_ID_SAMD09 0x55
#define NEOPIXEL_BASE 0x0E
#define NEOPIXEL_PIN 0x01
#define NEOPIXEL_BUF_LENGTH 0x03
#define NEOPIXEL_BUF 0x04
#define NEOPIXEL_SHOW 0x05
#define CRICKIT_STATUS_LED_PIN 27 /* the on-board NeoPixel */

static const uint8_t servo_pin[4] = { 3, 2, 1, 0 }; /* PWM index of servo ports 1-4 (seesaw pins 17, 16, 15, 14) */
static int fd, addr = 0x49;

static int i2c_send(const uint8_t *buf, int len)
{
#ifdef __QNX__
    struct {
        i2c_send_t hdr;
        uint8_t data[8];
    } msg = { 0 };
    msg.hdr.slave.addr = (uint32_t)addr;
    msg.hdr.slave.fmt = I2C_ADDRFMT_7BIT;
    msg.hdr.len = (uint32_t)len;
    msg.hdr.stop = 1;
    memcpy(msg.data, buf, (size_t)len);
    return devctl(fd, DCMD_I2C_SEND, &msg, sizeof msg.hdr + (size_t)len, NULL);
#else
    return write(fd, buf, (size_t)len) == len ? 0 : errno;
#endif
}

static int i2c_recv(uint8_t *buf, int len)
{
#ifdef __QNX__
    struct {
        i2c_recv_t hdr;
        uint8_t data[8];
    } msg = { 0 };
    msg.hdr.slave.addr = (uint32_t)addr;
    msg.hdr.slave.fmt = I2C_ADDRFMT_7BIT;
    msg.hdr.len = (uint32_t)len;
    msg.hdr.stop = 1;
    int rc = devctl(fd, DCMD_I2C_RECV, &msg, sizeof msg, NULL);
    if (rc == EOK)
        memcpy(buf, msg.data, (size_t)len);
    return rc;
#else
    return read(fd, buf, (size_t)len) == len ? 0 : errno;
#endif
}

/* seesaw reads: write the register address, wait for the firmware, then read. */
static int seesaw_read(uint8_t base, uint8_t reg, uint8_t *buf, int len)
{
    const uint8_t a[2] = { base, reg };
    int rc = i2c_send(a, 2);
    if (rc)
        return rc;
    usleep(1000);
    return i2c_recv(buf, len);
}

/* set_freq: also (re)program the 50 Hz period. Only needed once per port: rewriting it
 * restarts the timer, which mangles the pulse in flight and makes a ramping servo shudder. */
static int set_pulse(int port, int us, int set_freq)
{
    const uint8_t pin = servo_pin[port - 1];
    const uint8_t freq[5] = { TIMER_BASE, TIMER_FREQ, pin, 0, 50 };
    int rc = set_freq ? i2c_send(freq, 5) : 0;
    if (rc)
        return rc;
    const unsigned duty = us > 0 ? (unsigned)((long)us * 65535 / 20000) : 0;
    const uint8_t pwm[5] = { TIMER_BASE, TIMER_PWM, pin, (uint8_t)(duty >> 8), (uint8_t)(duty & 0xff) };
    return i2c_send(pwm, 5);
}

static int set_led(int r, int g, int b)
{
    const uint8_t pin[3] = { NEOPIXEL_BASE, NEOPIXEL_PIN, CRICKIT_STATUS_LED_PIN };
    const uint8_t len[4] = { NEOPIXEL_BASE, NEOPIXEL_BUF_LENGTH, 0, 3 };
    const uint8_t buf[7] = { NEOPIXEL_BASE, NEOPIXEL_BUF, 0, 0, (uint8_t)g, (uint8_t)r, (uint8_t)b }; /* GRB order */
    const uint8_t show[2] = { NEOPIXEL_BASE, NEOPIXEL_SHOW };
    int rc = i2c_send(pin, 3);
    rc = rc ? rc : i2c_send(len, 4);
    rc = rc ? rc : i2c_send(buf, 7);
    return rc ? rc : i2c_send(show, 2);
}

static int usage(const char *p)
{
    fprintf(stderr, "usage: %s -i i2c_dev [-a addr] info | set PORT(1-4) US(500-2500) | ramp PORT FROM TO MS | off PORT | led R G B\n", p);
    return 2;
}

int main(int argc, char **argv)
{
    const char *dev = NULL;
    int opt;
    while ((opt = getopt(argc, argv, "i:a:")) != -1) {
        switch (opt) {
        case 'i': dev = optarg; break;
        case 'a': addr = (int)strtol(optarg, NULL, 0); break;
        default: return usage(argv[0]);
        }
    }
    if (!dev || optind >= argc)
        return usage(argv[0]);
    fd = open(dev, O_RDWR);
    if (fd < 0) {
        perror(dev);
        return 1;
    }
#ifndef __QNX__
    if (ioctl(fd, I2C_SLAVE, addr) < 0) {
        perror("I2C_SLAVE");
        return 1;
    }
#endif
    const char *cmd = argv[optind];
    int rc;
    if (strcmp(cmd, "info") == 0) {
        uint8_t id = 0, v[4] = { 0 };
        rc = seesaw_read(STATUS_BASE, STATUS_HW_ID, &id, 1);
        if (rc) {
            fprintf(stderr, "no answer from 0x%02x on %s: %s\n", addr, dev, strerror(rc));
            return 1;
        }
        printf("hw_id 0x%02x%s\n", id, id == SEESAW_HW_ID_SAMD09 ? " (seesaw SAMD09)" : " (unexpected)");
        rc = seesaw_read(STATUS_BASE, STATUS_VERSION, v, 4);
        if (rc) {
            fprintf(stderr, "version read failed: %s\n", strerror(rc));
            return 1;
        }
        const unsigned product = (unsigned)v[0] << 8 | v[1], date = (unsigned)v[2] << 8 | v[3];
        /* date code: bits 15-9 year since 2000, 8-5 month, 4-0 day */
        printf("product %u, firmware date 20%02u-%02u-%02u\n", product, date >> 9, (date >> 5) & 0xf, date & 0x1f);
        return 0;
    }
    if ((strcmp(cmd, "set") == 0 && optind + 2 < argc) || (strcmp(cmd, "off") == 0 && optind + 1 < argc)) {
        const int port = atoi(argv[optind + 1]);
        const int us = cmd[0] == 's' ? atoi(argv[optind + 2]) : 0;
        if (port < 1 || port > 4 || (cmd[0] == 's' && (us < 500 || us > 2500)))
            return usage(argv[0]);
        rc = set_pulse(port, us, 1);
        if (rc) {
            fprintf(stderr, "port %d: %s\n", port, strerror(rc));
            return 1;
        }
        printf("port %d -> %s%d us\n", port, us ? "" : "off, ", us);
        return 0;
    }
    if (strcmp(cmd, "ramp") == 0 && optind + 4 < argc) {
        const int port = atoi(argv[optind + 1]), from = atoi(argv[optind + 2]), to = atoi(argv[optind + 3]);
        const int ms = atoi(argv[optind + 4]);
        if (port < 1 || port > 4 || from < 500 || from > 2500 || to < 500 || to > 2500 || ms < 0)
            return usage(argv[0]);
        const int steps = ms / 20 > 0 ? ms / 20 : 1; /* one update per 50 Hz servo frame */
        for (int i = 1; i <= steps; i++) {
            /* smoothstep easing: slow start and stop, so motions look natural */
            const double t = (double)i / steps, e = t * t * (3 - 2 * t);
            rc = set_pulse(port, from + (int)((to - from) * e + (to > from ? 0.5 : -0.5)), i == 1);
            if (rc) {
                fprintf(stderr, "port %d: %s\n", port, strerror(rc));
                return 1;
            }
            usleep(20000);
        }
        printf("port %d ramped %d -> %d us in %d ms\n", port, from, to, ms);
        return 0;
    }
    if (strcmp(cmd, "led") == 0 && optind + 3 < argc) {
        rc = set_led(atoi(argv[optind + 1]), atoi(argv[optind + 2]), atoi(argv[optind + 3]));
        if (rc) {
            fprintf(stderr, "led: %s\n", strerror(rc));
            return 1;
        }
        return 0;
    }
    return usage(argv[0]);
}
