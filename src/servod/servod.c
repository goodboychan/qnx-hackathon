/*
 * servod: QNX resource manager that owns the pan/tilt servos.
 *
 * It registers /dev/servo/pan and /dev/servo/tilt. Writing a pulse width in
 * microseconds ("1500") or an angle ("90d") moves the servo; reading returns the
 * current pulse width. Clients such as tracker use plain open()/write(); on QNX each
 * write() is a message to this process, delivered at the client's priority
 * (priority inheritance), so the vision process never touches the I2C bus itself.
 *
 * Safety: if no command arrives for -t milliseconds after the first one, both servos
 * go back to neutral (1500 us). A crashed or hung vision process therefore leaves the
 * head in a safe pose instead of wherever it was last pointed.
 *
 *   servod [-i /dev/i2c1] [-a 0x40] [-t timeout_ms] [-v]
 *   Without -i it runs as a dry run (no I2C), which is enough to test clients.
 *
 * Copyright 2026 Chanseok Kang
 * SPDX-License-Identifier: Apache-2.0
 */
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#define THREAD_POOL_PARAM_T dispatch_context_t
#include <sys/iofunc.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>

#include "../tracker/tracker.h"

#define NEUTRAL_US 1500
#define MIN_US 500
#define MAX_US 2500

struct servo_attr {
    iofunc_attr_t attr; /* must be first */
    int channel;
    const char *name;
    atomic_int pulse_us;
};

static struct servo_attr servos[2] = {
    { .channel = 0, .name = "pan", .pulse_us = NEUTRAL_US },
    { .channel = 1, .name = "tilt", .pulse_us = NEUTRAL_US },
};
static pthread_mutex_t bus_lock = PTHREAD_MUTEX_INITIALIZER;
static atomic_llong last_cmd_ns; /* 0 = no command yet */
static int timeout_ms = 500, verbose;

static void set_pulse(struct servo_attr *s, int us)
{
    if (us < MIN_US)
        us = MIN_US;
    if (us > MAX_US)
        us = MAX_US;
    pthread_mutex_lock(&bus_lock); /* one I2C transaction at a time */
    servo_set_us(s->channel, us);
    pthread_mutex_unlock(&bus_lock);
    atomic_store(&s->pulse_us, us);
}

/* "1500" -> 1500 us, "90d" -> 90 degrees mapped onto 500..2500 us. */
static int parse(const char *buf, int *us)
{
    char *end;
    double v = strtod(buf, &end);
    if (end == buf)
        return -1;
    *us = (*end == 'd' || *end == 'D') ? (int)(MIN_US + v / 180.0 * (MAX_US - MIN_US) + 0.5) : (int)(v + 0.5);
    return 0;
}

static int io_write(resmgr_context_t *ctp, io_write_t *msg, iofunc_ocb_t *ocb)
{
    int status = iofunc_write_verify(ctp, msg, ocb, NULL);
    if (status != EOK)
        return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE)
        return ENOSYS;

    char buf[32];
    size_t nbytes = _IO_WRITE_GET_NBYTES(msg);
    size_t n = nbytes < sizeof buf - 1 ? nbytes : sizeof buf - 1;
    if (resmgr_msgget(ctp, buf, n, sizeof msg->i) == -1)
        return errno;
    buf[n] = '\0';

    int us;
    if (parse(buf, &us) != 0)
        return EINVAL;
    struct servo_attr *s = (struct servo_attr *)ocb->attr;
    set_pulse(s, us);
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    atomic_store(&last_cmd_ns, (long long)ts.tv_sec * 1000000000LL + ts.tv_nsec);
    if (verbose)
        printf("%s <- %d us\n", s->name, us);

    _IO_SET_WRITE_NBYTES(ctp, nbytes);
    ocb->attr->flags |= IOFUNC_ATTR_MTIME | IOFUNC_ATTR_CTIME;
    return EOK;
}

static int io_read(resmgr_context_t *ctp, io_read_t *msg, iofunc_ocb_t *ocb)
{
    int status = iofunc_read_verify(ctp, msg, ocb, NULL);
    if (status != EOK)
        return status;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE)
        return ENOSYS;
    char buf[16];
    int len = snprintf(buf, sizeof buf, "%d\n", atomic_load(&((struct servo_attr *)ocb->attr)->pulse_us));
    if (ocb->offset >= len) { /* EOF after one value per open */
        _IO_SET_READ_NBYTES(ctp, 0);
        return EOK;
    }
    int nbytes = len - (int)ocb->offset;
    if (nbytes > (int)_IO_READ_GET_NBYTES(msg))
        nbytes = (int)_IO_READ_GET_NBYTES(msg);
    SETIOV(ctp->iov, buf + ocb->offset, nbytes);
    ocb->offset += nbytes;
    _IO_SET_READ_NBYTES(ctp, nbytes);
    return _RESMGR_NPARTS(1);
}

/* Return to neutral when commands stop arriving. */
static void *watchdog(void *arg)
{
    (void)arg;
    int parked = 0;
    for (;;) {
        usleep(50000);
        long long last = atomic_load(&last_cmd_ns);
        if (!last)
            continue;
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        long long idle_ms = ((long long)ts.tv_sec * 1000000000LL + ts.tv_nsec - last) / 1000000;
        if (idle_ms >= timeout_ms && !parked) {
            set_pulse(&servos[0], NEUTRAL_US);
            set_pulse(&servos[1], NEUTRAL_US);
            printf("servod: no command for %lld ms, servos parked at neutral\n", idle_ms);
            fflush(stdout);
            parked = 1;
        } else if (idle_ms < timeout_ms) {
            parked = 0;
        }
    }
    return NULL;
}

int main(int argc, char **argv)
{
    const char *i2c_dev = NULL;
    int addr = 0x40, opt;
    while ((opt = getopt(argc, argv, "i:a:t:v")) != -1) {
        switch (opt) {
        case 'i': i2c_dev = optarg; break;
        case 'a': addr = (int)strtol(optarg, NULL, 0); break;
        case 't': timeout_ms = atoi(optarg); break;
        case 'v': verbose = 1; break;
        default:
            fprintf(stderr, "usage: %s [-i /dev/i2cN] [-a addr: 0x40 PCA9685, 0x49 CRICKIT HAT] [-t timeout_ms] [-v]\n", argv[0]);
            return 2;
        }
    }
    if (servo_open(i2c_dev, addr) != 0)
        return 1;
    set_pulse(&servos[0], NEUTRAL_US);
    set_pulse(&servos[1], NEUTRAL_US);

    dispatch_t *dpp = dispatch_create();
    if (!dpp) {
        perror("dispatch_create");
        return 1;
    }
    static resmgr_connect_funcs_t connect_funcs;
    static resmgr_io_funcs_t io_funcs;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect_funcs, _RESMGR_IO_NFUNCS, &io_funcs);
    io_funcs.write = io_write;
    io_funcs.read = io_read;

    for (int i = 0; i < 2; i++) {
        char path[64];
        snprintf(path, sizeof path, "/dev/servo/%s", servos[i].name);
        iofunc_attr_init(&servos[i].attr, S_IFCHR | 0666, NULL, NULL);
        if (resmgr_attach(dpp, NULL, path, _FTYPE_ANY, 0, &connect_funcs, &io_funcs, &servos[i].attr) == -1) {
            perror(path);
            return 1;
        }
    }

    pthread_t wd;
    pthread_create(&wd, NULL, watchdog, NULL);

    /* A small thread pool: requests run at the sending client's priority. */
    thread_pool_attr_t pool = { 0 };
    pool.handle = dpp;
    pool.context_alloc = dispatch_context_alloc;
    pool.block_func = dispatch_block;
    pool.unblock_func = dispatch_unblock;
    pool.handler_func = dispatch_handler;
    pool.context_free = dispatch_context_free;
    pool.lo_water = 1;
    pool.hi_water = 3;
    pool.increment = 1;
    pool.maximum = 4;
    thread_pool_t *tp = thread_pool_create(&pool, POOL_FLAG_EXIT_SELF);
    if (!tp) {
        perror("thread_pool_create");
        return 1;
    }
    printf("servod: /dev/servo/{pan,tilt} ready (%s, watchdog %d ms)\n", i2c_dev ? i2c_dev : "dry run", timeout_ms);
    fflush(stdout);
    thread_pool_start(tp); /* does not return */
    return 0;
}
