/*
 * Linux camera back end: V4L2 memory-mapped capture of YUYV frames (UVC webcams).
 * The buffer timestamp is CLOCK_MONOTONIC (V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC), but its
 * reference point depends on the driver: uvcvideo stamps the start of exposure / start
 * of frame (V4L2_BUF_FLAG_TSTAMP_SRC_SOE), while QNX camapi stamps the moment the buffer
 * was filled. The source is reported in cam_describe() so results are read correctly.
 *
 * Copyright 2026 Chanseok Kang
 * SPDX-License-Identifier: Apache-2.0
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <linux/videodev2.h>

#include "tracker.h"

#define NBUF 4
static int fd = -1;
static void *bufs[NBUF];
static size_t lens[NBUF];
static int width, height, stride;
static char desc[160];
static int ts_reported;

static int xioctl(int req, void *arg)
{
    int r;
    do
        r = ioctl(fd, req, arg);
    while (r < 0 && errno == EINTR);
    return r;
}

int cam_open(const char *dev, int unit, int w, int h)
{
    (void)unit;
    fd = open(dev ? dev : "/dev/video0", O_RDWR);
    if (fd < 0) {
        perror(dev ? dev : "/dev/video0");
        return -1;
    }
    struct v4l2_format fmt = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE };
    fmt.fmt.pix.width = (unsigned)w;
    fmt.fmt.pix.height = (unsigned)h;
    fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_YUYV;
    fmt.fmt.pix.field = V4L2_FIELD_NONE;
    if (xioctl(VIDIOC_S_FMT, &fmt) < 0 || fmt.fmt.pix.pixelformat != V4L2_PIX_FMT_YUYV) {
        fprintf(stderr, "camera does not offer YUYV at %dx%d\n", w, h);
        return -1;
    }
    width = (int)fmt.fmt.pix.width;
    height = (int)fmt.fmt.pix.height;
    stride = (int)fmt.fmt.pix.bytesperline;

    struct v4l2_requestbuffers req = { .count = NBUF, .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP };
    if (xioctl(VIDIOC_REQBUFS, &req) < 0 || req.count < 2) {
        perror("VIDIOC_REQBUFS");
        return -1;
    }
    for (unsigned i = 0; i < req.count && i < NBUF; i++) {
        struct v4l2_buffer b = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP, .index = i };
        if (xioctl(VIDIOC_QUERYBUF, &b) < 0)
            return -1;
        lens[i] = b.length;
        bufs[i] = mmap(NULL, b.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, b.m.offset);
        if (bufs[i] == MAP_FAILED || xioctl(VIDIOC_QBUF, &b) < 0)
            return -1;
    }
    snprintf(desc, sizeof desc, "Linux V4L2 %s %dx%d YUYV", dev ? dev : "/dev/video0", width, height);
    return 0;
}

int cam_run(frame_cb cb, void *arg, volatile int *stop)
{
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (xioctl(VIDIOC_STREAMON, &type) < 0) {
        perror("VIDIOC_STREAMON");
        return -1;
    }
    while (!*stop) {
        struct pollfd p = { .fd = fd, .events = POLLIN };
        if (poll(&p, 1, 200) <= 0)
            continue;
        struct v4l2_buffer b = { .type = V4L2_BUF_TYPE_VIDEO_CAPTURE, .memory = V4L2_MEMORY_MMAP };
        if (xioctl(VIDIOC_DQBUF, &b) < 0)
            continue;
        struct frame f = {
            .y = bufs[b.index], .width = width, .height = height, .stride = stride, .step = 2,
            .u = (const uint8_t *)bufs[b.index] + 1, .v = (const uint8_t *)bufs[b.index] + 3, /* Y0 Cb Y1 Cr */
            .uv_stride = stride, .uv_step = 4, .uv_xshift = 1,
            .t_capture_ns = (int64_t)b.timestamp.tv_sec * 1000000000LL + (int64_t)b.timestamp.tv_usec * 1000,
        };
        if (!ts_reported) {
            size_t len = strlen(desc);
            snprintf(desc + len, sizeof desc - len, ", timestamp=%s",
                     (b.flags & V4L2_BUF_FLAG_TSTAMP_SRC_MASK) == V4L2_BUF_FLAG_TSTAMP_SRC_SOE ? "start-of-exposure"
                                                                                                : "end-of-frame");
            fprintf(stderr, "# %s\n", desc);
            ts_reported = 1;
        }
        cb(&f, arg);
        xioctl(VIDIOC_QBUF, &b);
    }
    xioctl(VIDIOC_STREAMOFF, &type);
    return 0;
}

void cam_close(void)
{
    for (int i = 0; i < NBUF; i++)
        if (bufs[i] && bufs[i] != MAP_FAILED)
            munmap(bufs[i], lens[i]);
    if (fd >= 0)
        close(fd);
    fd = -1;
}

const char *cam_describe(void)
{
    return desc;
}
