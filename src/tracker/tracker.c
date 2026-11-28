/*
 * tracker: point Nova's head at a target seen by its camera, and time every stage of the
 * loop on QNX 8.0 or Linux from one source.
 *
 * Per frame:  capture (driver timestamp) -> callback (frame handed to us)
 *             -> detect (target centre in the image) -> servo command written.
 * At the end it prints percentiles of each stage, the end-to-end capture->servo latency
 * and the frame-interval jitter; -o writes one CSV row per frame.
 *
 *   tracker [-d /dev/video0] [-u 5] [-W 640] [-H 480] [-t seconds] [-P prio]
 *           [-i /dev/i2c1 | -i /dev/servo] [-a 0x49] [-k gain] [-s max_step_us] [-x] [-y]
 *           [-T threshold | -r red_min | -F face_model.onnx [-j threads] [-c min_score]]
 *           [-B] [-R recog.onnx -D faces_dir [-m min_similarity] [-E name]] [-S stall_ms] [-o frames.csv]
 *   Without -i the servos are not driven (dry run); everything else still runs.
 *   Targets: the brightest spot (-T, default), a red object (-r), or a face (-F: UltraFace
 *   on ONNX Runtime, face_ort.c; -j inference threads, default 1 = in the camera thread).
 *   Each frame moves a servo by at most -s microseconds, so a noisy detection cannot swing
 *   the head. -x / -y flip the pan / tilt direction if the camera is mounted differently.
 *   On Nova, pan is the neck yaw and tilt the face nod joint (see servo.c); the face yaw
 *   does not turn the camera and is held still.
 *   -B adds Nova's behaviour: a new face is greeted with two nods, and with nobody in view
 *   the head slowly looks around. -S (default 3000 ms): exit with status 3 when the camera
 *   stops delivering frames, so nova_start.sh can restart the camera service.
 *   -R adds face recognition (SFace, face_ort.c) against the faces enrolled in -D: a new
 *   face is greeted with the nod only if it is someone enrolled (cosine similarity >= -m,
 *   averaged over 5 frames, up to 3 tries); a stranger is watched, not greeted. -E name
 *   enrols the face in view: 30 frames are averaged into <faces_dir>/<name>.emb (then
 *   <name>.2.emb, ...: enrol each person a few times, facing a little left, right, up) and
 *   the tracker exits. Run it without -i so the head stays still.
 *
 * Copyright 2026 Chanseok Kang
 * SPDX-License-Identifier: Apache-2.0
 */
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "tracker.h"

#ifndef MAX_FRAMES
#define MAX_FRAMES 100000
#endif

struct sample {
    int64_t cap, cb, det, servo; /* CLOCK_MONOTONIC ns */
    float cx, cy;                /* target in [-0.5, 0.5], NaN if none */
    int pan_us, tilt_us;
};

static struct sample *log_;
static int nframes;         /* frames recorded in log_ (at most MAX_FRAMES) */
static long frames_total;   /* frames handled, recorded or not */
static volatile int stop;
static int prio = 0, threshold = 230, red_min = 0; /* red_min > 0: track a red target */
static const char *face_model;                     /* -F: track a face with this model */
static int face_threads = 1;
static float face_min = 0.7f;
static double gain = 80.0; /* servo us per unit of normalized error and frame (Nova: 100 us ~ 0.2 of the image) */
static double max_step = 20; /* servo microseconds per frame */
static int pan_sign = 1, tilt_sign = 1;
static double pan_us = 1500, tilt_us = 1500;
static int64_t t_start_ns, t_first_ns;
static volatile int64_t t_last_ns;

/* -B: Nova's behaviour on top of tracking. A face that appears after 5 s without one
 * gets a greeting (two nods); with nobody in view the head slowly looks around. */
static int behave;
#define GREET_AFTER_NS 5000000000LL /* a face is "new" after 5 s without one */
#define IDLE_AFTER_NS 6000000000LL  /* look around after 6 s without a face */
#define NOD_NS 2000000000LL         /* two nods, 1 s each: slow enough for servod's accel limit */
#define NOD_DEPTH_US 150            /* about 13 degrees; servod can just cover it in half a nod */
#define SCAN_PERIOD_S 12.0
#define SCAN_RANGE_US 150
static int64_t last_face_ns, nod_start_ns, idle_start_ns;
static int idle;

/* -R/-D/-m/-E: face recognition (needs -F). */
static const char *id_model, *faces_dir, *enroll_name;
static float id_min = 0.30f;
#define MAX_FACES 32
#define ID_FRAMES 5      /* embeddings averaged before deciding who it is */
#define ID_TRIES 3       /* windows of ID_FRAMES before calling it a stranger */
#define ENROLL_FRAMES 30 /* embeddings averaged into an enrolled face */
static char known_name[MAX_FACES][64];
static float known_emb[MAX_FACES][FACE_EMB_DIM];
static int nknown;
static float acc[FACE_EMB_DIM];
static int acc_n, identifying, id_try;
static volatile int id_ready; /* set once the recognition model is loaded (load_id below) */

/* -S: if no camera frame arrives for this long, exit with status 3 so a supervisor can
 * restart the camera service (QNX's sometimes stops delivering frames). */
static int stall_ms = 3000;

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
#ifdef HAVE_ORT
    if (face_model) {
        float score;
        return face_detect(f, face_min, cx, cy, &score) > 0;
    }
#endif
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

static void unit(float *v)
{
    double n = 0;
    for (int i = 0; i < FACE_EMB_DIM; i++)
        n += (double)v[i] * v[i];
    n = sqrt(n);
    for (int i = 0; i < FACE_EMB_DIM; i++)
        v[i] = n > 0 ? (float)(v[i] / n) : 0;
}

/* Add this frame's face embedding to acc; return the number accumulated, -1 on error. */
static int accumulate(const struct frame *f)
{
#ifdef HAVE_ORT
    float e[FACE_EMB_DIM];
    if (!__atomic_load_n(&id_ready, __ATOMIC_ACQUIRE) || face_embed(f, e) != 0)
        return -1;
    for (int i = 0; i < FACE_EMB_DIM; i++)
        acc[i] += e[i];
    return ++acc_n;
#else
    (void)f;
    return -1;
#endif
}

/* The enrolled face closest to acc (normalised), or -1 if none is at least id_min. */
static int who(float *best_sim)
{
    unit(acc);
    int best = -1;
    *best_sim = -1;
    for (int k = 0; k < nknown; k++) {
        float d = 0;
        for (int i = 0; i < FACE_EMB_DIM; i++)
            d += acc[i] * known_emb[k][i];
        if (d > *best_sim) {
            *best_sim = d;
            best = k;
        }
    }
    return *best_sim >= id_min ? best : -1;
}

static void load_faces(void)
{
    DIR *d = opendir(faces_dir);
    struct dirent *de;
    while (d && (de = readdir(d)) && nknown < MAX_FACES) {
        const size_t len = strlen(de->d_name);
        if (len < 5 || strcmp(de->d_name + len - 4, ".emb") != 0 || len - 4 >= sizeof known_name[0])
            continue;
        char path[512];
        snprintf(path, sizeof path, "%s/%s", faces_dir, de->d_name);
        FILE *fp = fopen(path, "rb");
        if (fp && fread(known_emb[nknown], sizeof(float), FACE_EMB_DIM, fp) == FACE_EMB_DIM) {
            memcpy(known_name[nknown], de->d_name, len - 4);
            known_name[nknown][len - 4] = '\0';
            char *dot = strrchr(known_name[nknown], '.'); /* name.2.emb: a second view of name */
            if (dot && dot[1] && strspn(dot + 1, "0123456789") == strlen(dot + 1))
                *dot = '\0';
            nknown++;
        }
        if (fp)
            fclose(fp);
    }
    if (d)
        closedir(d);
}

/* Load the recognition model in the background: creating the SFace session takes about
 * half a second, and tracking should not wait for it (after a crash the tracker must be
 * back on camera frames as fast as possible). Until it is loaded, new faces are greeted
 * once it is, a few frames later. */
static void *load_id(void *arg)
{
    (void)arg;
#ifdef HAVE_ORT
    if (face_id_open(id_model) != 0) {
        fprintf(stderr, "tracker: cannot load the recognition model %s\n", id_model);
        return NULL;
    }
    load_faces();
    /* one entry per person, with the number of enrolled views: "chanseok (3 views)" */
    int people = 0;
    char who_list[MAX_FACES * 80] = "";
    for (int k = 0; k < nknown; k++) {
        int first = 1, views = 0;
        for (int j = 0; j < nknown; j++) {
            if (strcmp(known_name[j], known_name[k]) == 0) {
                views++;
                if (j < k)
                    first = 0;
            }
        }
        if (!first)
            continue;
        const size_t used = strlen(who_list);
        if (views > 1)
            snprintf(who_list + used, sizeof who_list - used, "%s%s (%d views)", people ? ", " : "", known_name[k],
                     views);
        else
            snprintf(who_list + used, sizeof who_list - used, "%s%s", people ? ", " : "", known_name[k]);
        people++;
    }
    printf("# recognition: %s, %d enrolled %s%s%s, similarity >= %.2f%s\n", id_model, people,
           people == 1 ? "person" : "people", people ? ": " : "", who_list, id_min,
           enroll_name ? "; enrolling, keep your face in view" : "");
    fflush(stdout);
    __atomic_store_n(&id_ready, 1, __ATOMIC_RELEASE);
#endif
    return NULL;
}

static void enroll(const struct frame *f, int found)
{
    if (!found || stop || accumulate(f) < ENROLL_FRAMES)
        return;
    unit(acc);
    char path[512];
    snprintf(path, sizeof path, "%s/%s.emb", faces_dir, enroll_name);
    for (int i = 2; access(path, F_OK) == 0 && i < 100; i++) /* keep earlier views */
        snprintf(path, sizeof path, "%s/%s.%d.emb", faces_dir, enroll_name, i);
    FILE *fp = fopen(path, "wb");
    if (!fp || fwrite(acc, sizeof(float), FACE_EMB_DIM, fp) != FACE_EMB_DIM) {
        perror(path);
    } else {
        float self = 0; /* how close the enrolled face is to the ones already known */
        int k = who(&self);
        printf("# enrolled %s from %d frames: %s", enroll_name, ENROLL_FRAMES, path);
        if (k >= 0 && strcmp(known_name[k], enroll_name) != 0)
            printf(" (warning: similar to %s, %.2f)", known_name[k], self);
        printf("\n");
    }
    if (fp)
        fclose(fp);
    stop = 1;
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
    /* Once the log is full, keep tracking and commanding the servos; only stop recording.
     * (Returning here would also starve the stall watchdog and stop the head after
     * MAX_FRAMES frames, about 57 minutes at 29.4 fps.) */
    static struct sample scratch;
    struct sample *s = nframes < MAX_FRAMES ? &log_[nframes] : &scratch;
    if (nframes == MAX_FRAMES && frames_total == MAX_FRAMES) {
        printf("# frame log full (%d frames): tracking continues, later frames are not recorded\n", MAX_FRAMES);
        fflush(stdout);
    }
    s->cap = f->t_capture_ns;
    s->cb = now_ns();
    if (!t_first_ns) {
        t_first_ns = s->cb;
        printf("# first frame %.0f ms after start\n", (t_first_ns - t_start_ns) / 1e6);
        fflush(stdout);
        /* The first servo command waits for the first frame: through servod, an earlier one
         * would arm its watchdog while the camera is still starting (a spurious "head
         * returning home" in the log, after every restart). */
        servo_set_axis(AXIS_FACE, servo_axis(AXIS_FACE)->home_us); /* unused joint: hold it at home */
    }
    t_last_ns = s->cb;

    float cx = 0, cy = 0;
    int found = detect(f, &cx, &cy);
    if (enroll_name)
        enroll(f, found);
    s->det = now_ns();

    int nod_us = 0, nodding = 0;
    if (behave) {
        const int64_t t = s->cb;
        nodding = nod_start_ns && t - nod_start_ns < NOD_NS;
        if (nodding) /* the face may leave the frame while the head dips: it has not left */
            last_face_ns = t;
        if (found && !nodding) {
            if (!last_face_ns || t - last_face_ns > GREET_AFTER_NS) {
                if (id_model && !enroll_name) { /* find out who it is before greeting */
                    identifying = 1;
                    id_try = 0;
                    acc_n = 0;
                    memset(acc, 0, sizeof acc);
                } else {
                    nod_start_ns = t;
                    printf("# %.1f s: hello - new face, nodding\n", (t - t_start_ns) / 1e9);
                    fflush(stdout);
                }
            }
            if (identifying && accumulate(f) >= ID_FRAMES) {
                float sim;
                const int k = who(&sim);
                if (k < 0 && ++id_try < ID_TRIES) { /* maybe still turning towards us: look again */
                    acc_n = 0;
                    memset(acc, 0, sizeof acc);
                    goto decided;
                }
                identifying = 0;
                if (k >= 0) {
                    nod_start_ns = t;
                    printf("# %.1f s: hello, %s (similarity %.2f) - nodding\n", (t - t_start_ns) / 1e9,
                           known_name[k], sim);
                } else {
                    printf("# %.1f s: a face I do not know (best similarity %.2f)\n", (t - t_start_ns) / 1e9,
                           sim);
                }
                fflush(stdout);
            }
        decided:
            last_face_ns = t;
            idle = 0;
        } else if (t - (last_face_ns ? last_face_ns : t_first_ns) > IDLE_AFTER_NS) {
            const struct axis_cfg *p = servo_axis(AXIS_PAN), *tc = servo_axis(AXIS_TILT);
            if (!idle) {
                idle = 1;
                idle_start_ns = t;
                printf("# %.1f s: nobody in view, looking around\n", (t - t_start_ns) / 1e9);
                fflush(stdout);
            }
            const double want = p->home_us + SCAN_RANGE_US * sin((t - idle_start_ns) / 1e9 * 2 * M_PI / SCAN_PERIOD_S);
            pan_us += clamp(want - pan_us, -3, 3); /* slow: about 90 us/s */
            tilt_us += clamp(tc->home_us - tilt_us, -3, 3);
        }
        if (nodding) /* |sin| over the window = two dips */
            nod_us = -(int)(NOD_DEPTH_US * fabs(sin(M_PI * 2.0 * (double)(t - nod_start_ns) / NOD_NS)));
    }

    if (found) { /* proportional step toward the target (camera moves with the head) */
        /* target right of centre (cx > 0) -> turn the camera right; target below centre
         * (cy > 0) -> turn it down. Each axis's dir says which pulse direction that is. */
        const struct axis_cfg *p = servo_axis(AXIS_PAN), *t = servo_axis(AXIS_TILT);
        pan_us = clamp(pan_us + p->dir * clamp(pan_sign * gain * cx, -max_step, max_step), p->min_us, p->max_us);
        if (!nodding) /* the nod moves the face in the image; do not chase it */
            tilt_us = clamp(tilt_us - t->dir * clamp(tilt_sign * gain * cy, -max_step, max_step), t->min_us, t->max_us);
    }
    servo_set_axis(AXIS_PAN, (int)pan_us);
    const struct axis_cfg *tc = servo_axis(AXIS_TILT);
    double nod_base = tilt_us; /* near the lower limit, lift the head first so the whole nod fits */
    if (nodding && tc->dir > 0 && nod_base < tc->min_us + NOD_DEPTH_US)
        nod_base = tc->min_us + NOD_DEPTH_US;
    if (nodding && tc->dir < 0 && nod_base > tc->max_us - NOD_DEPTH_US)
        nod_base = tc->max_us - NOD_DEPTH_US;
    servo_set_axis(AXIS_TILT, (int)nod_base + tc->dir * nod_us); /* nod = look down */
    s->servo = now_ns();
    s->cx = found ? cx : 0.0f / 0.0f;
    s->cy = found ? cy : 0.0f / 0.0f;
    s->pan_us = (int)pan_us;
    s->tilt_us = (int)tilt_us;
    if (nframes < MAX_FRAMES)
        nframes++;
    frames_total++;
}

static void *stall_watch(void *arg)
{
    (void)arg;
    while (!stop) {
        usleep(200000);
        const int64_t last = t_last_ns ? t_last_ns : t_start_ns;
        const int64_t limit = (int64_t)(t_last_ns ? stall_ms : stall_ms + 5000) * 1000000LL; /* allow start-up */
        if (!stop && now_ns() - last > limit) {
            fprintf(stderr, "tracker: no camera frame for %lld ms, exiting with status 3\n",
                    (long long)((now_ns() - last) / 1000000));
            _exit(3);
        }
    }
    return NULL;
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
    while ((opt = getopt(argc, argv, "d:u:W:H:t:P:i:a:k:s:xyT:r:F:j:c:BR:D:m:E:S:o:h")) != -1) {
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
        case 'x': pan_sign = -pan_sign; break;
        case 'y': tilt_sign = -tilt_sign; break;
        case 'T': threshold = atoi(optarg); break;
        case 'r': red_min = atoi(optarg); break;
        case 'F': face_model = optarg; break;
        case 'j': face_threads = atoi(optarg) > 0 ? atoi(optarg) : 1; break;
        case 'c': face_min = (float)atof(optarg); break;
        case 'B': behave = 1; break;
        case 'R': id_model = optarg; break;
        case 'D': faces_dir = optarg; break;
        case 'm': id_min = (float)atof(optarg); break;
        case 'E': enroll_name = optarg; break;
        case 'S': stall_ms = atoi(optarg); break;
        case 'o': csv = optarg; break;
        default:
            fprintf(stderr,
                    "usage: %s [-d /dev/videoN (Linux)] [-u camera_unit (QNX, 5=USB)] [-W w] [-H h] [-t s] [-P prio]\n"
                    "          [-i i2c_dev | /dev/servo] [-a addr: 0x49 CRICKIT HAT, 0x40 PCA9685] [-k gain]\n"
                    "          [-s max_step_us] [-x flip pan] [-y flip tilt]\n"
                    "          [-T luma_threshold | -r red_min | -F face_model.onnx [-j threads] [-c min_score]]\n"
                    "          [-B greet faces, look around when alone] [-S stall_ms] [-o frames.csv]\n"
                    "          [-R recognition.onnx -D faces_dir [-m min_similarity] [-E enrol_name]]\n",
                    argv[0]);
            return 2;
        }
    }
    if (enroll_name && (!id_model || !face_model)) {
        fprintf(stderr, "-E needs -F, -R and -D\n");
        return 2;
    }
    t_start_ns = now_ns();
    log_ = calloc(MAX_FRAMES, sizeof *log_);
    if (!log_ || cam_open(cam_dev, unit, width, height) != 0)
        return 1;
    if (servo_open(i2c_dev, addr) != 0)
        return 1;
    if (face_model) {
#ifdef HAVE_ORT
        if (face_open(face_model, face_threads) != 0)
            return 1;
        if (id_model) {
            if (!faces_dir) {
                fprintf(stderr, "-R needs -D faces_dir\n");
                return 2;
            }
            pthread_t lt;
            pthread_create(&lt, NULL, load_id, NULL);
            pthread_detach(lt);
        }
#else
        fprintf(stderr, "this tracker was built without ONNX Runtime (see tools/fetch_onnxruntime.sh)\n");
        return 1;
#endif
    }
    pan_us = servo_axis(AXIS_PAN)->home_us; /* start looking straight ahead */
    tilt_us = servo_axis(AXIS_TILT)->home_us;
    printf("# %s, servos: %s, prio %d, %.0f s, target: ", cam_describe(), i2c_dev ? i2c_dev : "dry run", prio,
           seconds);
    if (face_model) {
#ifdef HAVE_ORT
        printf("face (%s, %s, %d thread%s, score >= %.2f)\n", face_model, face_describe(), face_threads,
               face_threads > 1 ? "s" : "", face_min);

#endif
    } else if (red_min > 0)
        printf("red (Cr - Cb >= %d)\n", red_min);
    else
        printf("bright (luma >= %d)\n", threshold);

    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGALRM, on_signal);
    alarm((unsigned)seconds);
    pthread_t sw;
    if (stall_ms > 0)
        pthread_create(&sw, NULL, stall_watch, NULL);
    cam_run(on_frame, NULL, &stop);
    cam_close();
    servo_close();
#ifdef HAVE_ORT
    if (face_model)
        face_close();
#endif

    int n = nframes, found = 0;
    int64_t *v = malloc(sizeof(int64_t) * (size_t)(n > 0 ? n : 1));
    const double span = n > 1 ? (t_last_ns - t_first_ns) / 1e9 : 0;
    printf("frames %ld (%.1f fps over %.1f s)\n", frames_total, span > 0 ? (frames_total - 1) / span : 0.0, span);
    if (frames_total > n)
        printf("# statistics below are over the first %d frames (the frame log size)\n", n);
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
            fprintf(fp, "frame,capture_ns,callback_ns,detected_ns,servo_ns,cx,cy,pan_us,tilt_us\n");
            for (int i = 0; i < n; i++)
                fprintf(fp, "%d,%lld,%lld,%lld,%lld,%.4f,%.4f,%d,%d\n", i, (long long)log_[i].cap,
                        (long long)log_[i].cb, (long long)log_[i].det, (long long)log_[i].servo, log_[i].cx,
                        log_[i].cy, log_[i].pan_us, log_[i].tilt_us);
            fclose(fp);
        }
    }
    return 0;
}
