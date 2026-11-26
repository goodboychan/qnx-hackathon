/*
 * QNX camera back end: QNX Sensor Framework camera API (libcamapi).
 * USB webcams appear as camera unit 5 on the Pi 5 QSTI (unit 3/4 = CSI CAM/DISP 0/1).
 * The viewfinder callback runs on a camapi thread for every frame; frametimestamp is
 * the time the buffer was filled, in microseconds on CLOCK_MONOTONIC.
 *
 * Copyright 2026 Chanseok Kang
 * SPDX-License-Identifier: Apache-2.0
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <camera/camera_api.h>

#include "tracker.h"

static camera_handle_t handle = CAMERA_HANDLE_INVALID;
static frame_cb user_cb;
static void *user_arg;
static char desc[160];

int cam_open(const char *dev, int unit, int width, int height)
{
    (void)dev;
    int err = camera_open((camera_unit_t)unit, CAMERA_MODE_RO, &handle);
    if (err != EOK) {
        fprintf(stderr, "camera_open(unit %d): %s\n", unit, strerror(err));
        return -1;
    }
    camera_frametype_t types[16];
    uint32_t ntypes = 0, i;
    camera_frametype_t chosen = CAMERA_FRAMETYPE_UNSPECIFIED;
    camera_get_supported_vf_frame_types(handle, 16, &ntypes, types);
    for (i = 0; i < ntypes; i++) {
        if (types[i] == CAMERA_FRAMETYPE_NV12) {
            chosen = CAMERA_FRAMETYPE_NV12;
            break;
        }
        if (types[i] == CAMERA_FRAMETYPE_YCBYCR)
            chosen = CAMERA_FRAMETYPE_YCBYCR;
    }
    if (chosen == CAMERA_FRAMETYPE_UNSPECIFIED) {
        /* Some UVC cameras list MJPEG first and the camera service then reports only a
         * frame type it does not know, although the camera also offers YUY2. Ask for the
         * uncompressed formats anyway before giving up. */
        fprintf(stderr, "camera reports frame types:");
        for (i = 0; i < ntypes; i++)
            fprintf(stderr, " %d", (int)types[i]);
        fprintf(stderr, "; trying YCbYCr, then NV12\n");
        const camera_frametype_t tries[2] = { CAMERA_FRAMETYPE_YCBYCR, CAMERA_FRAMETYPE_NV12 };
        for (i = 0; i < 2 && chosen == CAMERA_FRAMETYPE_UNSPECIFIED; i++) {
            err = camera_set_vf_property(handle, CAMERA_IMGPROP_FORMAT, tries[i]);
            if (err == EOK)
                chosen = tries[i];
            else
                fprintf(stderr, "  frame type %d: %s\n", (int)tries[i], strerror(err));
        }
        if (chosen == CAMERA_FRAMETYPE_UNSPECIFIED)
            return -1;
    }
    camera_set_vf_property(handle, CAMERA_IMGPROP_FORMAT, chosen);
    camera_set_vf_property(handle, CAMERA_IMGPROP_CREATEWINDOW, 0);

    /* Smallest offered resolution at or above the request (fewer pixels = less work). */
    camera_res_t res[32];
    uint32_t nres = 0;
    if (camera_get_supported_vf_resolutions(handle, 32, &nres, res) == EOK && nres > 0) {
        int best = -1;
        for (i = 0; i < nres; i++) {
            if ((int)res[i].width < width || (int)res[i].height < height)
                continue;
            if (best < 0 || res[i].width * res[i].height < res[best].width * res[best].height)
                best = (int)i;
        }
        if (best >= 0)
            camera_set_vf_property(handle, CAMERA_IMGPROP_WIDTH, (int)res[best].width, CAMERA_IMGPROP_HEIGHT,
                                   (int)res[best].height);
    }
    int w = 0, h = 0;
    camera_get_vf_property(handle, CAMERA_IMGPROP_WIDTH, &w, CAMERA_IMGPROP_HEIGHT, &h);
    snprintf(desc, sizeof desc, "QNX camapi unit %d %dx%d %s, timestamp=buffer-filled", unit, w, h,
             chosen == CAMERA_FRAMETYPE_NV12 ? "NV12" : "YCbYCr");
    return 0;
}

static void vf_cb(camera_handle_t h, camera_buffer_t *buf, void *arg)
{
    (void)h;
    (void)arg;
    struct frame f = { .t_capture_ns = buf->frametimestamp * 1000 };
    if (buf->frametype == CAMERA_FRAMETYPE_NV12) {
        f.y = buf->framebuf;
        f.width = (int)buf->framedesc.nv12.width;
        f.height = (int)buf->framedesc.nv12.height;
        f.stride = (int)buf->framedesc.nv12.stride;
        f.step = 1;
        f.u = buf->framebuf + buf->framedesc.nv12.uv_offset; /* interleaved CbCr, half size */
        f.v = f.u + 1;
        f.uv_stride = (int)buf->framedesc.nv12.uv_stride;
        f.uv_step = 2;
        f.uv_xshift = f.uv_yshift = 1;
    } else if (buf->frametype == CAMERA_FRAMETYPE_YCBYCR) {
        f.y = buf->framebuf;
        f.width = (int)buf->framedesc.ycbycr.width;
        f.height = (int)buf->framedesc.ycbycr.height;
        f.stride = (int)buf->framedesc.ycbycr.stride;
        f.step = 2;
        f.u = buf->framebuf + 1; /* Y0 Cb Y1 Cr */
        f.v = buf->framebuf + 3;
        f.uv_stride = f.stride;
        f.uv_step = 4;
        f.uv_xshift = 1;
    } else {
        return;
    }
    user_cb(&f, user_arg);
}

int cam_run(frame_cb cb, void *arg, volatile int *stop)
{
    user_cb = cb;
    user_arg = arg;
    int err = camera_start_viewfinder(handle, vf_cb, NULL, NULL);
    if (err != EOK) {
        fprintf(stderr, "camera_start_viewfinder: %s\n", strerror(err));
        return -1;
    }
    while (!*stop)
        usleep(100000);
    camera_stop_viewfinder(handle);
    return 0;
}

void cam_close(void)
{
    if (handle != CAMERA_HANDLE_INVALID)
        camera_close(handle);
    handle = CAMERA_HANDLE_INVALID;
}

const char *cam_describe(void)
{
    return desc;
}
