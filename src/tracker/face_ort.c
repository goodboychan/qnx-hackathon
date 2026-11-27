/*
 * Face detector for tracker: UltraFace (Ultra-Light-Fast-Generic-Face-Detector-1MB,
 * models/ultraface, MIT licence) run on the CPU through the ONNX Runtime C API.
 * The same file builds for QNX 8.0 (onnxruntime package from the QNX repository) and
 * Linux (the official onnxruntime build), so inference cost can be compared directly.
 *
 * Per frame: the camera image (NV12 or YUYV) is sampled down to the model's input size
 * (320x240), converted to RGB and normalised as UltraFace expects ((x - 127) / 128, planar
 * CHW); the model returns a score and a box (normalised corners) for each of its anchors.
 * The best-scoring face, refined by averaging the boxes that overlap it, is the target.
 *
 * Inference runs in the calling thread when threads == 1, so on QNX it inherits the
 * tracker's real-time priority; more threads use ONNX Runtime's own pool (not spinning).
 *
 * Copyright 2026 Chanseok Kang
 * SPDX-License-Identifier: Apache-2.0
 */
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <onnxruntime_c_api.h>

#include "tracker.h"

static const OrtApi *ort;
static OrtEnv *env;
static OrtSession *session;
static OrtMemoryInfo *meminfo;
static OrtValue *input;
static float *in_buf;
static int in_w, in_h;
static char *in_name, *out_name[2]; /* out_name[0] = scores, out_name[1] = boxes */

/* TRACKER_ORT_TIMING=1: time the steps of face_detect() and print them at the end.
 * TRACKER_COPY_FRAME=1: copy the camera frame into ordinary memory before reading it. */
static int timing, copy_frame;
static int64_t t_pre, t_inf, t_copy, max_pre, max_inf, max_copy;
static long runs;
static uint8_t *copy_buf;
static float last_box[4]; /* last detected face, corners normalised to the frame */
static size_t copy_len;

/* The QNX onnxruntime package prints hundreds of harmless "Schema error ... already
 * registered" lines (its libonnx registers the operator schemas twice) while the
 * environment and session are created. Hide stderr for those two calls; errors still come
 * back as OrtStatus and are printed. TRACKER_ORT_VERBOSE=1 shows everything. */
static int quiet_begin(void)
{
    if (getenv("TRACKER_ORT_VERBOSE"))
        return -1;
    fflush(stderr);
    const int saved = dup(2), devnull = open("/dev/null", O_WRONLY);
    if (devnull >= 0) {
        dup2(devnull, 2);
        close(devnull);
    }
    return saved;
}

static void quiet_end(int saved)
{
    if (saved < 0)
        return;
    fflush(stderr);
    dup2(saved, 2);
    close(saved);
}

static int ok(OrtStatus *st)
{
    if (!st)
        return 1;
    fprintf(stderr, "onnxruntime: %s\n", ort->GetErrorMessage(st));
    ort->ReleaseStatus(st);
    return 0;
}

int face_open(const char *model, int threads)
{
    timing = getenv("TRACKER_ORT_TIMING") != NULL;
    copy_frame = getenv("TRACKER_COPY_FRAME") != NULL;
    const OrtApiBase *base = OrtGetApiBase();
    ort = base ? base->GetApi(ORT_API_VERSION) : NULL;
    if (!ort) {
        fprintf(stderr, "onnxruntime: C API version %d not available\n", ORT_API_VERSION);
        return -1;
    }
    OrtSessionOptions *opt = NULL;
    int q = quiet_begin();
    OrtStatus *st = ort->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "tracker", &env);
    quiet_end(q);
    if (!ok(st) || !ok(ort->CreateSessionOptions(&opt)) || !ok(ort->SetIntraOpNumThreads(opt, threads)) ||
        !ok(ort->SetInterOpNumThreads(opt, 1)) || !ok(ort->SetSessionGraphOptimizationLevel(opt, ORT_ENABLE_ALL)) ||
        /* idle pool threads sleep instead of spinning, so they do not steal the CPU */
        !ok(ort->AddSessionConfigEntry(opt, "session.intra_op.allow_spinning", "0")))
        return -1;
    q = quiet_begin();
    st = ort->CreateSession(env, model, opt, &session);
    quiet_end(q);
    ort->ReleaseSessionOptions(opt);
    if (!ok(st))
        return -1;

    OrtAllocator *alloc;
    size_t nin = 0, nout = 0;
    if (!ok(ort->GetAllocatorWithDefaultOptions(&alloc)) || !ok(ort->SessionGetInputCount(session, &nin)) ||
        !ok(ort->SessionGetOutputCount(session, &nout)))
        return -1;
    if (nin != 1 || nout != 2) {
        fprintf(stderr, "%s: expected 1 input and 2 outputs (scores, boxes), got %zu and %zu\n", model, nin, nout);
        return -1;
    }
    if (!ok(ort->SessionGetInputName(session, 0, alloc, &in_name)))
        return -1;
    OrtTypeInfo *ti;
    const OrtTensorTypeAndShapeInfo *tsi;
    int64_t dims[4];
    size_t nd = 0;
    if (!ok(ort->SessionGetInputTypeInfo(session, 0, &ti)) || !ok(ort->CastTypeInfoToTensorInfo(ti, &tsi)) ||
        !ok(ort->GetDimensionsCount(tsi, &nd)) || nd != 4 || !ok(ort->GetDimensions(tsi, dims, 4)) || dims[1] != 3) {
        fprintf(stderr, "%s: expected a 1x3xHxW float input\n", model);
        return -1;
    }
    ort->ReleaseTypeInfo(ti);
    in_h = (int)dims[2];
    in_w = (int)dims[3];

    /* UltraFace names its outputs "scores" and "boxes"; fall back to that order otherwise */
    for (size_t i = 0; i < 2; i++) {
        char *name;
        if (!ok(ort->SessionGetOutputName(session, i, alloc, &name)))
            return -1;
        const int is_boxes = strstr(name, "box") != NULL;
        const int is_scores = strstr(name, "score") != NULL;
        out_name[is_boxes ? 1 : is_scores ? 0 : (int)i] = name;
    }
    if (!out_name[0] || !out_name[1]) {
        fprintf(stderr, "%s: cannot tell the scores and boxes outputs apart\n", model);
        return -1;
    }

    const size_t n = (size_t)3 * in_w * in_h;
    in_buf = malloc(n * sizeof *in_buf);
    const int64_t shape[4] = { 1, 3, in_h, in_w };
    if (!in_buf || !ok(ort->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &meminfo)) ||
        !ok(ort->CreateTensorWithDataAsOrtValue(meminfo, in_buf, n * sizeof *in_buf, shape, 4,
                                                ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &input)))
        return -1;
    return 0;
}

const char *face_describe(void)
{
    static char d[96];
    snprintf(d, sizeof d, "%dx%d input, ONNX Runtime %s", in_w, in_h, OrtGetApiBase()->GetVersionString());
    return d;
}

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* Camera frame -> RGB, normalised, planar, at the model's input size (nearest sample).
 * YCbCr to RGB with BT.601 video-range coefficients (Y 16..235), which is what the
 * camera delivers. */
static void preprocess(const struct frame *f)
{
    float *r = in_buf, *g = in_buf + in_w * in_h, *b = in_buf + 2 * in_w * in_h;
    for (int oy = 0; oy < in_h; oy++) {
        const int y = oy * f->height / in_h;
        const uint8_t *row = f->y + (long)y * f->stride;
        const long crow = (long)(y >> f->uv_yshift) * f->uv_stride;
        for (int ox = 0; ox < in_w; ox++) {
            const int x = ox * f->width / in_w;
            const long c = crow + (long)(x >> f->uv_xshift) * f->uv_step;
            const float Y = 1.164f * ((float)row[(long)x * f->step] - 16.0f);
            const float U = (float)f->u[c] - 128.0f, V = (float)f->v[c] - 128.0f;
            const float R = clampf(Y + 1.596f * V, 0, 255);
            const float G = clampf(Y - 0.392f * U - 0.813f * V, 0, 255);
            const float B = clampf(Y + 2.017f * U, 0, 255);
            *r++ = (R - 127.0f) / 128.0f;
            *g++ = (G - 127.0f) / 128.0f;
            *b++ = (B - 127.0f) / 128.0f;
        }
    }
}

static float iou(const float *a, const float *b)
{
    const float x1 = a[0] > b[0] ? a[0] : b[0], y1 = a[1] > b[1] ? a[1] : b[1];
    const float x2 = a[2] < b[2] ? a[2] : b[2], y2 = a[3] < b[3] ? a[3] : b[3];
    const float inter = (x2 > x1 && y2 > y1) ? (x2 - x1) * (y2 - y1) : 0;
    const float ua = (a[2] - a[0]) * (a[3] - a[1]) + (b[2] - b[0]) * (b[3] - b[1]) - inter;
    return ua > 0 ? inter / ua : 0;
}

/* Copy the frame (luma and chroma) with memcpy, i.e. long sequential bursts. */
static const struct frame *copied(const struct frame *f, struct frame *g)
{
    const size_t ylen = (size_t)f->height * f->stride;
    const int nv12 = f->uv_yshift == 1;
    const size_t clen = nv12 ? (size_t)(f->height >> 1) * f->uv_stride : 0;
    if (copy_len < ylen + clen) {
        free(copy_buf);
        copy_buf = malloc(ylen + clen);
        copy_len = copy_buf ? ylen + clen : 0;
        if (!copy_buf)
            return f;
    }
    *g = *f;
    memcpy(copy_buf, f->y, ylen);
    g->y = copy_buf;
    if (nv12) { /* NV12: interleaved CbCr plane */
        memcpy(copy_buf + ylen, f->u, clen);
        g->u = copy_buf + ylen;
        g->v = g->u + 1;
    } else { /* packed YUYV: chroma lives in the same rows */
        g->u = copy_buf + (f->u - f->y);
        g->v = copy_buf + (f->v - f->y);
    }
    return g;
}

int face_detect(const struct frame *f, float min_score, float *cx, float *cy, float *score)
{
    struct frame g;
    const int64_t t0 = now_ns();
    if (copy_frame)
        f = copied(f, &g);
    const int64_t t1 = now_ns();
    preprocess(f);
    const int64_t t2 = now_ns();
    OrtValue *out[2] = { NULL, NULL };
    const char *in_names[1] = { in_name };
    const char *out_names[2] = { out_name[0], out_name[1] };
    if (!ok(ort->Run(session, NULL, in_names, (const OrtValue *const *)&input, 1, out_names, 2, out)))
        return -1;
    if (timing) {
        const int64_t t3 = now_ns();
        t_copy += t1 - t0;
        t_pre += t2 - t1;
        t_inf += t3 - t2;
        max_copy = t1 - t0 > max_copy ? t1 - t0 : max_copy;
        max_pre = t2 - t1 > max_pre ? t2 - t1 : max_pre;
        max_inf = t3 - t2 > max_inf ? t3 - t2 : max_inf;
        runs++;
    }

    float *scores, *boxes;
    OrtTensorTypeAndShapeInfo *info;
    size_t n = 0;
    int found = 0;
    if (ok(ort->GetTensorMutableData(out[0], (void **)&scores)) &&
        ok(ort->GetTensorMutableData(out[1], (void **)&boxes)) && ok(ort->GetTensorTypeAndShape(out[1], &info)) &&
        ok(ort->GetTensorShapeElementCount(info, &n))) {
        ort->ReleaseTensorTypeAndShapeInfo(info);
        n /= 4; /* anchors */
        size_t best = 0;
        for (size_t i = 1; i < n; i++) /* scores: [background, face] per anchor */
            if (scores[2 * i + 1] > scores[2 * best + 1])
                best = i;
        if (n > 0 && scores[2 * best + 1] >= min_score) {
            /* average the confident boxes that overlap the best one: a steadier centre */
            const float *bb = boxes + 4 * best;
            float sw = 0, sx = 0, sy = 0, sb[4] = { 0, 0, 0, 0 };
            for (size_t i = 0; i < n; i++) {
                const float s = scores[2 * i + 1];
                const float *b = boxes + 4 * i;
                if (s >= min_score && iou(b, bb) > 0.5f) {
                    sw += s;
                    sx += s * (b[0] + b[2]) * 0.5f;
                    sy += s * (b[1] + b[3]) * 0.5f;
                    for (int k = 0; k < 4; k++)
                        sb[k] += s * b[k];
                }
            }
            for (int k = 0; k < 4; k++)
                last_box[k] = sb[k] / sw;
            *cx = sx / sw - 0.5f;
            *cy = sy / sw - 0.5f;
            *score = scores[2 * best + 1];
            found = 1;
        }
    }
    ort->ReleaseValue(out[0]);
    ort->ReleaseValue(out[1]);
    return found;
}

/* ---- Face recognition: SFace (OpenCV Zoo, Apache 2.0) on the same runtime ----
 * Input 1x3x112x112 RGB, 0..255 (the model normalises internally); output a 128-float
 * embedding. SFace was trained on faces aligned to five landmarks; UltraFace gives only a
 * box, so the crop is a square around the box with a 15% margin, which kept the same person
 * and other people apart in our tests (see docs/06-tracker.md). */
static OrtSession *id_session;
static OrtValue *id_input;
static float *id_buf;
static char *id_in_name, *id_out_name;

int face_id_open(const char *model)
{
    if (!ort || !env)
        return -1;
    OrtSessionOptions *opt = NULL;
    if (!ok(ort->CreateSessionOptions(&opt)) || !ok(ort->SetIntraOpNumThreads(opt, 1)) ||
        !ok(ort->SetSessionGraphOptimizationLevel(opt, ORT_ENABLE_ALL)) ||
        !ok(ort->AddSessionConfigEntry(opt, "session.intra_op.allow_spinning", "0")))
        return -1;
    const int saved = quiet_begin();
    OrtStatus *st = ort->CreateSession(env, model, opt, &id_session);
    quiet_end(saved);
    ort->ReleaseSessionOptions(opt);
    OrtAllocator *alloc;
    if (!ok(st) || !ok(ort->GetAllocatorWithDefaultOptions(&alloc)) ||
        !ok(ort->SessionGetInputName(id_session, 0, alloc, &id_in_name)) ||
        !ok(ort->SessionGetOutputName(id_session, 0, alloc, &id_out_name)))
        return -1;
    id_buf = calloc(3 * FACE_ID_SIZE * FACE_ID_SIZE, sizeof *id_buf);
    const int64_t shape[4] = { 1, 3, FACE_ID_SIZE, FACE_ID_SIZE };
    if (!id_buf || !ok(ort->CreateTensorWithDataAsOrtValue(meminfo, id_buf, 3 * FACE_ID_SIZE * FACE_ID_SIZE * sizeof *id_buf,
                                                           shape, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &id_input)))
        return -1;
    return 0;
}

int face_embed(const struct frame *f, float emb[FACE_EMB_DIM])
{
    if (!id_session)
        return -1;
    /* square crop around the last box, 15% margin, in pixels */
    const float bw = (last_box[2] - last_box[0]) * f->width, bh = (last_box[3] - last_box[1]) * f->height;
    const float side = (bw > bh ? bw : bh) * 1.15f;
    const float cx = (last_box[0] + last_box[2]) * 0.5f * f->width, cy = (last_box[1] + last_box[3]) * 0.5f * f->height;
    const int n = FACE_ID_SIZE;
    float *r = id_buf, *g = id_buf + n * n, *b = id_buf + 2 * n * n;
    for (int oy = 0; oy < n; oy++) {
        int y = (int)(cy - side / 2 + (oy + 0.5f) * side / n);
        y = y < 0 ? 0 : y >= f->height ? f->height - 1 : y;
        const uint8_t *row = f->y + (long)y * f->stride;
        const long crow = (long)(y >> f->uv_yshift) * f->uv_stride;
        for (int ox = 0; ox < n; ox++) {
            int x = (int)(cx - side / 2 + (ox + 0.5f) * side / n);
            x = x < 0 ? 0 : x >= f->width ? f->width - 1 : x;
            const long c = crow + (long)(x >> f->uv_xshift) * f->uv_step;
            const float Y = 1.164f * ((float)row[(long)x * f->step] - 16.0f);
            const float U = (float)f->u[c] - 128.0f, V = (float)f->v[c] - 128.0f;
            *r++ = clampf(Y + 1.596f * V, 0, 255);
            *g++ = clampf(Y - 0.392f * U - 0.813f * V, 0, 255);
            *b++ = clampf(Y + 2.017f * U, 0, 255);
        }
    }
    OrtValue *out = NULL;
    const char *in_names[1] = { id_in_name }, *out_names[1] = { id_out_name };
    if (!ok(ort->Run(id_session, NULL, in_names, (const OrtValue *const *)&id_input, 1, out_names, 1, &out)))
        return -1;
    float *e;
    int rc = -1;
    if (ok(ort->GetTensorMutableData(out, (void **)&e))) {
        double norm = 0;
        for (int i = 0; i < FACE_EMB_DIM; i++)
            norm += (double)e[i] * e[i];
        norm = sqrt(norm);
        for (int i = 0; i < FACE_EMB_DIM; i++)
            emb[i] = norm > 0 ? (float)(e[i] / norm) : 0;
        rc = 0;
    }
    ort->ReleaseValue(out);
    return rc;
}

void face_close(void)
{
    if (id_input)
        ort->ReleaseValue(id_input);
    if (id_session)
        ort->ReleaseSession(id_session);
    free(id_buf);
    id_input = NULL;
    id_session = NULL;
    id_buf = NULL;
    if (!ort)
        return;
    if (timing && runs)
        printf("face_detect steps (ms, avg/max over %ld): copy %.2f/%.2f  preprocess %.2f/%.2f  inference %.2f/%.2f\n",
               runs, t_copy / 1e6 / runs, max_copy / 1e6, t_pre / 1e6 / runs, max_pre / 1e6, t_inf / 1e6 / runs,
               max_inf / 1e6);
    if (input)
        ort->ReleaseValue(input);
    if (meminfo)
        ort->ReleaseMemoryInfo(meminfo);
    if (session)
        ort->ReleaseSession(session);
    if (env)
        ort->ReleaseEnv(env);
    free(in_buf);
    input = NULL;
    meminfo = NULL;
    session = NULL;
    env = NULL;
    in_buf = NULL;
}
