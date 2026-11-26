/*
 * tracker: point a pan/tilt head at the brightest spot in a USB webcam image, and time
 * every stage of the loop on QNX 8.0 or Linux from one source.
 *
 * Per frame:  capture (driver timestamp) -> callback (frame handed to us)
 *             -> detect (luma centroid of the brightest pixels) -> servo command written.
 * At the end it prints percentiles of each stage, the end-to-end capture->servo latency
 * and the frame-interval jitter; -o writes one CSV row per frame.
 *
 *   tracker [-d /dev/video0] [-u 5] [-W 640] [-H 480] [-t seconds] [-P prio]
 *           [-i /dev/i2c1 | -i /dev/servo] [-a 0x49] [-k gain] [-s max_step_us] [-b neck_gain] [-x] [-y]
 *           [-T threshold | -r red_min] [-o frames.csv]
 *   Without -i the servos are not driven (dry run); everything else still runs.
 *   Each frame moves a servo by at most -s microseconds (default 20, about 3.6 degrees),
 *   so a noisy detection cannot swing the head. -x / -y flip the pan / tilt direction
 *   if the camera is mounted differently. -b sets how fast the neck (base yaw) follows
 *   the face; -b 0 keeps the neck still.
 *
 * Copyright 2026 Chanseok Kang
 * SPDX-License-Identifier: Apache-2.0
 */
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "tracker.h"

#define MAX_FRAMES 100000

struct sample {
    int64_t cap, cb, det, servo; /* CLOCK_MONOTONIC ns */
    float cx, cy;                /* target in [-0.5, 0.5], NaN if none */
    int pan_us, tilt_us, base_us;
};

static struct sample *log_;
static int nframes;
static volatile int stop;
static int prio = 0, threshold = 230, red_min = 0; /* red_min > 0: track a red target */
static double gain = 300.0; /* servo microseconds per unit of normalized error */
static double max_step = 20; /* servo microseconds per frame */
static int pan_sign = 1, tilt_sign = -1;
static double pan_us = 1500, tilt_us = 1500, base_us = 1500;
static double base_gain = 0.05; /* neck yaw: fraction of the face's offset taken per frame (0 = off) */
#define BASE_DEADBAND_US 40     /* face this close to centre: neck stays still */
#define BASE_MAX_STEP_US 6      /* per frame, about 180 us/s: the neck turns slowly */
static int64_t t_start_ns, t_first_ns, t_last_ns;

int64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static void on_signal(int s)
{
    (void)s;
    stop = 1;
}

/* Centroid of the target pixels, sampled every 4th pixel and row. The target is either
 * the brightest pixels (luma >= threshold) or, with -r, strongly red pixels: Cr - Cb >=
 * red_min. Red separates a target from lamps and screens, which on a video-range camera
 * all clip at the same luma (235). */
static int detect(const struct frame *f, float *cx, float *cy)
{
    long sx = 0, sy = 0, n = 0;
    for (int y = 0; y < f->height; y += 4) {
        const uint8_t *row = f->y + (long)y * f->stride;
        const long crow = (long)(y >> f->uv_yshift) * f->uv_stride;
        for (int x = 0; x < f->width; x += 4) {
            int hit;
            if (red_min > 0) {
                const long c = crow + (long)(x >> f->uv_xshift) * f->uv_step;
                hit = (int)f->v[c] - (int)f->u[c] >= red_min;
            } else {
                hit = row[(long)x * f->step] >= threshold;
            }
            if (hit) {
                sx += x;
                sy += y;
                n++;
            }
        }
    }
    if (n < 4)
        return 0;
    *cx = (float)sx / n / f->width - 0.5f;
    *cy = (float)sy / n / f->height - 0.5f;
    return 1;
}

static double clamp(double v, double lo, double hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static void on_frame(const struct frame *f, void *arg)
{
    (void)arg;
    static int prio_set;
    if (prio > 0 && !prio_set) { /* run the whole pipeline at real-time priority */
        struct sched_param sp = { .sched_priority = prio };
        int rc = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
        if (rc)
            fprintf(stderr, "warning: SCHED_FIFO %d: %s\n", prio, strerror(rc));
        prio_set = 1;
    }
    if (nframes >= MAX_FRAMES)
        return;
    struct sample *s = &log_[nframes];
    s->cap = f->t_capture_ns;
    s->cb = now_ns();
    if (!t_first_ns) {
        t_first_ns = s->cb;
        printf("# first frame %.0f ms after start\n", (t_first_ns - t_start_ns) / 1e6);
        fflush(stdout);
    }
    t_last_ns = s->cb;

    float cx = 0, cy = 0;
    int found = detect(f, &cx, &cy);
    s->det = now_ns();

    if (found) { /* proportional step toward the target (camera moves with the head) */
        /* target right of centre (cx > 0) -> turn right (pan pulse up);
         * target below centre (cy > 0) -> look down (tilt pulse down on Nova) */
        const struct axis_cfg *p = servo_axis(AXIS_PAN), *t = servo_axis(AXIS_TILT);
        pan_us = clamp(pan_us + clamp(pan_sign * gain * cx, -max_step, max_step), p->min_us, p->max_us);
        tilt_us = clamp(tilt_us + clamp(tilt_sign * gain * cy, -max_step, max_step), t->min_us, t->max_us);
    }
    /* The neck follows the face: while the face is turned away from centre, turn the neck
     * the same way (robot's right = face pulse up, neck pulse down), and the visual loop
     * brings the face back toward centre as the neck catches up. */
    const struct axis_cfg *pc = servo_axis(AXIS_PAN), *bc = servo_axis(AXIS_BASE);
    const double off = pan_us - pc->home_us;
    if (found && base_gain > 0 && (off > BASE_DEADBAND_US || off < -BASE_DEADBAND_US)) /* only with a target */
        base_us = clamp(base_us - clamp(base_gain * off, -BASE_MAX_STEP_US, BASE_MAX_STEP_US), bc->min_us,
                        bc->max_us);
    servo_set_axis(AXIS_PAN, (int)pan_us);
    servo_set_axis(AXIS_TILT, (int)tilt_us);
    if (base_gain > 0)
        servo_set_axis(AXIS_BASE, (int)base_us);
    s->servo = now_ns();
    s->cx = found ? cx : 0.0f / 0.0f;
    s->cy = found ? cy : 0.0f / 0.0f;
    s->pan_us = (int)pan_us;
    s->tilt_us = (int)tilt_us;
    s->base_us = (int)base_us;
    nframes++;
}

static int cmp_i64(const void *a, const void *b)
{
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return (x > y) - (x < y);
}

static void report(const char *name, int64_t *v, int n)
{
    if (n <= 0)
        return;
    qsort(v, (size_t)n, sizeof *v, cmp_i64);
    double sum = 0;
    for (int i = 0; i < n; i++)
        sum += v[i];
#define P(q) (v[(int)((q) * (n - 1))] / 1000.0)
    printf("%-22s %8.1f %8.1f %8.1f %8.1f %8.1f %8.1f\n", name, v[0] / 1000.0, sum / n / 1000.0, P(0.5), P(0.99),
           P(0.999), v[n - 1] / 1000.0);
#undef P
}

int main(int argc, char **argv)
{
    const char *cam_dev = NULL, *i2c_dev = NULL, *csv = NULL;
    int unit = 5, width = 640, height = 480, addr = 0x49, opt;
    double seconds = 30;
    while ((opt = getopt(argc, argv, "d:u:W:H:t:P:i:a:k:s:b:xyT:r:o:h")) != -1) {
        switch (opt) {
        case 'd': cam_dev = optarg; break;
        case 'u': unit = atoi(optarg); break;
        case 'W': width = atoi(optarg); break;
        case 'H': height = atoi(optarg); break;
        case 't': seconds = atof(optarg); break;
        case 'P': prio = atoi(optarg); break;
        case 'i': i2c_dev = optarg; break;
        case 'a': addr = (int)strtol(optarg, NULL, 0); break;
        case 'k': gain = atof(optarg); break;
        case 's': max_step = atof(optarg); break;
        case 'b': base_gain = atof(optarg); break;
        case 'x': pan_sign = -pan_sign; break;
        case 'y': tilt_sign = -tilt_sign; break;
        case 'T': threshold = atoi(optarg); break;
        case 'r': red_min = atoi(optarg); break;
        case 'o': csv = optarg; break;
        default:
            fprintf(stderr,
                    "usage: %s [-d /dev/videoN (Linux)] [-u camera_unit (QNX, 5=USB)] [-W w] [-H h] [-t s] [-P prio]\n"
                    "          [-i i2c_dev | /dev/servo] [-a addr: 0x49 CRICKIT HAT, 0x40 PCA9685] [-k gain]\n"
                    "          [-s max_step_us] [-b neck_gain, 0 = neck off] [-x flip pan] [-y flip tilt]\n"
                    "          [-T luma_threshold | -r red_min] [-o frames.csv]\n",
                    argv[0]);
            return 2;
        }
    }
    t_start_ns = now_ns();
    log_ = calloc(MAX_FRAMES, sizeof *log_);
    if (!log_ || cam_open(cam_dev, unit, width, height) != 0)
        return 1;
    if (servo_open(i2c_dev, addr) != 0)
        return 1;
    pan_us = servo_axis(AXIS_PAN)->home_us; /* start looking straight ahead */
    tilt_us = servo_axis(AXIS_TILT)->home_us;
    base_us = servo_axis(AXIS_BASE)->home_us;
    servo_set_axis(AXIS_PAN, (int)pan_us);
    servo_set_axis(AXIS_TILT, (int)tilt_us);
    if (base_gain > 0)
        servo_set_axis(AXIS_BASE, (int)base_us);
    printf("# %s, servos: %s, prio %d, %.0f s, target: ", cam_describe(), i2c_dev ? i2c_dev : "dry run", prio,
           seconds);
    if (red_min > 0)
        printf("red (Cr - Cb >= %d)\n", red_min);
    else
        printf("bright (luma >= %d)\n", threshold);

    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGALRM, on_signal);
    alarm((unsigned)seconds);
    cam_run(on_frame, NULL, &stop);
    cam_close();
    servo_close();

    int n = nframes, found = 0;
    int64_t *v = malloc(sizeof(int64_t) * (size_t)(n > 0 ? n : 1));
    const double span = n > 1 ? (t_last_ns - t_first_ns) / 1e9 : 0;
    printf("frames %d (%.1f fps over %.1f s)\n", n, span > 0 ? (n - 1) / span : 0.0, span);
    printf("%-22s %8s %8s %8s %8s %8s %8s   (microseconds)\n", "stage", "min", "avg", "p50", "p99", "p99.9", "max");
#define STAGE(name, a, b)                                                                                              \
    do {                                                                                                               \
        for (int i = 0; i < n; i++)                                                                                    \
            v[i] = log_[i].b - log_[i].a;                                                                              \
        report(name, v, n);                                                                                            \
    } while (0)
    STAGE("capture -> callback", cap, cb);
    STAGE("callback -> detected", cb, det);
    STAGE("detected -> servo", det, servo);
    STAGE("capture -> servo", cap, servo);
#undef STAGE
    for (int i = 1; i < n; i++)
        v[i - 1] = log_[i].cap - log_[i - 1].cap;
    report("frame interval", v, n - 1);
    for (int i = 0; i < n; i++)
        found += log_[i].cx == log_[i].cx;
    printf("target found in %d of %d frames\n", found, n);

    if (csv) {
        FILE *fp = fopen(csv, "w");
        if (fp) {
            fprintf(fp, "frame,capture_ns,callback_ns,detected_ns,servo_ns,cx,cy,pan_us,tilt_us,base_us\n");
            for (int i = 0; i < n; i++)
                fprintf(fp, "%d,%lld,%lld,%lld,%lld,%.4f,%.4f,%d,%d,%d\n", i, (long long)log_[i].cap,
                        (long long)log_[i].cb, (long long)log_[i].det, (long long)log_[i].servo, log_[i].cx,
                        log_[i].cy, log_[i].pan_us, log_[i].tilt_us, log_[i].base_us);
            fclose(fp);
        }
    }
    return 0;
}
