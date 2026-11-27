#!/usr/bin/env python3
"""Record the demo video from a third-person camera: a Luxonis OAK-D (depthai 3.x).

    python oak_record.py out.h264 [--seconds 60] [--width 1920 --height 1080 --fps 30]

The OAK-D encodes H.264 on the device, so the host only writes the bitstream. A sidecar
CSV (out.h264.csv) gives each frame's host wall-clock time (UTC, seconds), which lines the
video up with the timestamps in the tracker and servod logs. Make an .mp4 with:

    ffmpeg -framerate 30 -i out.h264 -c copy out.mp4

Copyright 2026 Chanseok Kang
SPDX-License-Identifier: Apache-2.0
"""
import argparse
import signal
import time

import depthai as dai


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--seconds", type=float, default=60)
    ap.add_argument("--width", type=int, default=1920)
    ap.add_argument("--height", type=int, default=1080)
    ap.add_argument("--fps", type=float, default=30)
    a = ap.parse_args()

    stop = False

    def on_signal(*_):
        nonlocal stop
        stop = True

    signal.signal(signal.SIGINT, on_signal)
    signal.signal(signal.SIGTERM, on_signal)

    with dai.Pipeline() as p:
        cam = p.create(dai.node.Camera).build(dai.CameraBoardSocket.CAM_A)
        frames = cam.requestOutput((a.width, a.height), type=dai.ImgFrame.Type.NV12, fps=a.fps)
        enc = p.create(dai.node.VideoEncoder).build(
            frames, frameRate=a.fps, profile=dai.VideoEncoderProperties.Profile.H264_MAIN
        )
        q = enc.out.createOutputQueue(maxSize=60, blocking=True)
        p.start()
        t0 = time.time()
        n = 0
        with open(a.out, "wb") as f, open(a.out + ".csv", "w") as ts:
            ts.write("frame,host_time_utc_s\n")
            while p.isRunning() and not stop and time.time() - t0 < a.seconds:
                pkt = q.tryGet()
                if pkt is None:
                    time.sleep(0.002)
                    continue
                f.write(bytes(pkt.getData()))
                ts.write(f"{n},{time.time():.3f}\n")
                n += 1
        print(f"{a.out}: {n} frames in {time.time() - t0:.1f} s, started {time.strftime('%H:%M:%S', time.gmtime(t0))} UTC")


if __name__ == "__main__":
    main()
