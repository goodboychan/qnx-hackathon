/*
 * servod: QNX resource manager that owns the pan/tilt servos.
 *
 * It registers /dev/servo/pan, /dev/servo/tilt and /dev/servo/face. Writing a pulse width in
 * microseconds ("1500") or an angle ("90d") moves the servo; reading returns the
 * current pulse width. Clients such as tracker use plain open()/write(); on QNX each
 * write() is a message to this process, delivered at the client's priority
 * (priority inheritance), so the vision process never touches the I2C bus itself.
 *
 * Safety, all enforced here rather than trusted to clients:
 *  - limits: every pulse is clamped to the axis range (servo.c), so no client can drive
 *    a joint into its mechanical stop;
 *  - smooth motion: a 50 Hz thread moves each servo toward its target with a limited
 *    acceleration (-A) and speed (-s, microseconds per 20 ms servo frame), so every move
 *    speeds up and slows down gently, never a jump;
 *  - watchdog: if no command arrives for -t milliseconds after the first one, both axes
 *    ramp back to their home pose (head looking straight ahead). A crashed or hung vision
 *    process therefore leaves the head in a safe pose instead of wherever it last pointed.
 *
 *   servod [-i /dev/i2c1] [-a 0x49] [-t timeout_ms] [-s max_us_per_frame] [-A accel] [-U user] [-v]
 *   Without -i it runs as a dry run (no I2C), which is enough to test clients.
 *   Start it as root: registering /dev/servo needs PROCMGR_AID_PATHSPACE. With -U it then
 *   becomes that user and locks itself out of setuid (least privilege, drop_privileges()).
 *
 * Copyright 2026 Chanseok Kang
 * SPDX-License-Identifier: Apache-2.0
 */
#include <errno.h>
#include <grp.h>
#include <pwd.h>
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
#include <sys/procmgr.h>

#include "../tracker/tracker.h"

#define FRAME_US 20000 /* one 50 Hz servo frame */

struct servo_attr {
    iofunc_attr_t attr; /* must be first */
    int axis;
    const struct axis_cfg *cfg;
    atomic_int target_us; /* where clients want the servo */
    atomic_int pulse_us;  /* what is being sent now (ramps toward target_us) */
    double pos, vel;      /* motion thread only: position (us) and speed (us per frame) */
};

static struct servo_attr servos[AXIS_COUNT] = {
    { .axis = AXIS_PAN },
    { .axis = AXIS_TILT },
    { .axis = AXIS_FACE },
};
static atomic_llong last_cmd_ns; /* 0 = no command yet */
static int timeout_ms = 500, slew_us = 10, verbose;
static double accel_us = 1.0; /* speed change per frame, us per frame per frame */

static int clamp_axis(const struct axis_cfg *c, int us)
{
    return us < c->min_us ? c->min_us : us > c->max_us ? c->max_us : us;
}

/* "1500" -> 1500 us, "90d" -> 90 degrees mapped onto 500..2500 us. */
static int parse(const char *buf, int *us)
{
    char *end;
    double v = strtod(buf, &end);
    if (end == buf)
        return -1;
    *us = (*end == 'd' || *end == 'D') ? (int)(500 + v / 180.0 * 2000 + 0.5) : (int)(v + 0.5);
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
    us = clamp_axis(s->cfg, us);
    atomic_store(&s->target_us, us); /* the motion thread ramps toward it */
    atomic_store(&last_cmd_ns, now_ns());
    if (verbose) {
        printf("%s <- %d us\n", s->cfg->name, us);
        fflush(stdout);
    }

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

/* 50 Hz motion thread (the only place that touches the I2C bus after start-up), and the
 * watchdog that sends the head home when commands stop arriving.
 *
 * Each servo follows its target with a trapezoidal speed profile: it speeds up by at most
 * -A us/frame each frame, cruises at no more than -s us/frame, and starts braking as soon
 * as its stopping distance (v^2 / 2A) reaches the remaining distance. Moves therefore
 * start and stop smoothly instead of jerking at constant speed, and a target that keeps
 * changing (tracking) is followed without sudden reversals. */
static void step_axis(struct servo_attr *s)
{
    const double tgt = atomic_load(&s->target_us), d = tgt - s->pos;
    if (d > -0.5 && d < 0.5 && s->vel > -accel_us && s->vel < accel_us) {
        s->pos = tgt;
        s->vel = 0;
    } else {
        const double dir = d > 0 ? 1 : -1;
        const int braking = s->vel * dir > 0 && s->vel * s->vel / (2 * accel_us) >= d * dir;
        const double want = braking ? 0 : dir * slew_us;
        double dv = want - s->vel;
        if (dv > accel_us)
            dv = accel_us;
        if (dv < -accel_us)
            dv = -accel_us;
        s->vel += dv;
        s->pos += s->vel;
    }
    if (s->pos < s->cfg->min_us || s->pos > s->cfg->max_us) { /* braking can overshoot a target at a limit: stop there */
        s->pos = clamp_axis(s->cfg, (int)s->pos);
        s->vel = 0;
    }
    const int us = (int)(s->pos + (s->pos >= 0 ? 0.5 : -0.5));
    if (us != atomic_load(&s->pulse_us)) {
        static int last_err;
        int err = servo_set_axis(s->axis, us);
        if (err && err != last_err) /* report each new failure once, not 50 times a second */
            fprintf(stderr, "servod: %s: servo write failed: %s\n", s->cfg->name, strerror(err));
        last_err = err;
        atomic_store(&s->pulse_us, us);
    }
}

static void *motion(void *arg)
{
    (void)arg;
    int parked = 0;
    for (;;) {
        usleep(FRAME_US);
        for (int i = 0; i < AXIS_COUNT; i++)
            step_axis(&servos[i]);
        const long long last = atomic_load(&last_cmd_ns);
        if (!last)
            continue;
        const long long idle_ms = (now_ns() - last) / 1000000;
        if (idle_ms >= timeout_ms && !parked) {
            for (int i = 0; i < AXIS_COUNT; i++)
                atomic_store(&servos[i].target_us, servos[i].cfg->home_us);
            printf("servod: no command for %lld ms, head returning home\n", idle_ms);
            fflush(stdout);
            parked = 1;
        } else if (idle_ms < timeout_ms) {
            parked = 0;
        }
    }
    return NULL;
}

int64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

/* Least privilege: root is needed only to register /dev/servo (PROCMGR_AID_PATHSPACE) and to
 * open the I2C bus. After that servod runs as an ordinary user and locks itself out of
 * setuid, so a bug in it, or a client that subverts it, cannot reach anything beyond the
 * servos it already holds. "who" is a user name or uid[:gid]. */
static void drop_privileges(const char *who)
{
    uid_t uid;
    gid_t gid;
    char *end;
    unsigned long n = strtoul(who, &end, 10);
    if (end != who && (*end == '\0' || *end == ':')) {
        uid = (uid_t)n;
        gid = *end == ':' ? (gid_t)strtoul(end + 1, NULL, 10) : (gid_t)n;
    } else {
        struct passwd *pw = getpwnam(who);
        if (!pw) {
            fprintf(stderr, "servod: no user %s\n", who);
            exit(1);
        }
        uid = pw->pw_uid;
        gid = pw->pw_gid;
    }
    if (setgroups(0, NULL) == -1 || setgid(gid) == -1 || setuid(uid) == -1) {
        perror("servod: dropping root");
        exit(1);
    }
    int rc = procmgr_ability(0, PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_SETUID,
                             PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_SPAWN_SETUID,
                             PROCMGR_AID_EOL);
    if (rc != EOK)
        fprintf(stderr, "servod: warning: locking setuid: %s\n", strerror(rc));
}

int main(int argc, char **argv)
{
    const char *i2c_dev = NULL, *run_as = NULL;
    int addr = 0x49, opt;
    while ((opt = getopt(argc, argv, "i:a:t:s:A:U:v")) != -1) {
        switch (opt) {
        case 'i': i2c_dev = optarg; break;
        case 'a': addr = (int)strtol(optarg, NULL, 0); break;
        case 't': timeout_ms = atoi(optarg); break;
        case 's': slew_us = atoi(optarg) > 0 ? atoi(optarg) : 1; break;
        case 'A': accel_us = atof(optarg) > 0 ? atof(optarg) : 0.1; break;
        case 'U': run_as = optarg; break;
        case 'v': verbose = 1; break;
        default:
            fprintf(stderr,
                    "usage: %s [-i /dev/i2cN] [-a addr: 0x49 CRICKIT HAT, 0x40 PCA9685] [-t timeout_ms]\n"
                    "          [-s max_us_per_20ms_frame] [-A accel_us_per_frame_per_frame] [-U user|uid[:gid]] [-v]\n",
                    argv[0]);
            return 2;
        }
    }
    if (servo_open(i2c_dev, addr) != 0)
        return 1;
    /* Start at home. Servos already holding the home pose do not move; ones that are not
     * jump there once, as any hobby servo does on its first pulse. */
    for (int i = 0; i < AXIS_COUNT; i++) {
        servos[i].cfg = servo_axis(servos[i].axis);
        atomic_store(&servos[i].target_us, servos[i].cfg->home_us);
        atomic_store(&servos[i].pulse_us, servos[i].cfg->home_us);
        servos[i].pos = servos[i].cfg->home_us;
        servos[i].vel = 0;
        servo_set_axis(servos[i].axis, servos[i].cfg->home_us);
    }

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

    for (int i = 0; i < AXIS_COUNT; i++) {
        char path[64];
        snprintf(path, sizeof path, "/dev/servo/%s", servos[i].cfg->name);
        iofunc_attr_init(&servos[i].attr, S_IFCHR | 0666, NULL, NULL);
        if (resmgr_attach(dpp, NULL, path, _FTYPE_ANY, 0, &connect_funcs, &io_funcs, &servos[i].attr) == -1) {
            perror(path);
            return 1;
        }
    }

    if (run_as)
        drop_privileges(run_as);

    pthread_t mt;
    pthread_create(&mt, NULL, motion, NULL);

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
    printf("servod: /dev/servo/{pan,tilt,face} ready (%s, watchdog %d ms, max %d us/frame, accel %.1f, uid %d)\n",
           i2c_dev ? i2c_dev : "dry run", timeout_ms, slew_us, accel_us, (int)getuid());
    fflush(stdout);
    thread_pool_start(tp); /* does not return */
    return 0;
}
