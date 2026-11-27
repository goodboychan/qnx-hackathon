#!/usr/bin/env python3
"""Compare tracker per-frame CSVs (from tools/tracker_suite.sh) across OSes as a Markdown table.

    tools/tracker_compare.py "QNX idle=results/.../qnx_idle_r*.csv" "Linux RT idle=..." ...

Each argument is LABEL=GLOB; all files matching the glob are pooled (the 3 repeats of one
condition). The columns compare what both OSes measure the same way:

- detect: callback -> detected, the face detector (UltraFace on ONNX Runtime) per frame;
- callback -> servo: the whole loop the OS schedules, frame delivered to servo command sent;
- frame interval: time between frames reaching the tracker.

capture -> callback is left out: QNX camapi stamps the buffer when it is filled, Linux
uvcvideo at the start of the frame, so that stage is not comparable across OSes.
Standard library only.

Copyright 2026 Chanseok Kang
SPDX-License-Identifier: Apache-2.0
"""
import csv
import glob
import sys


def pct(sorted_vals, p):
    if not sorted_vals:
        return float("nan")
    i = min(len(sorted_vals) - 1, max(0, round(p / 100 * (len(sorted_vals) - 1))))
    return sorted_vals[i]


def load(pattern):
    files = sorted(glob.glob(pattern))
    detect, loop, interval, secs, found = [], [], [], 0.0, 0
    for path in files:
        with open(path, newline="") as f:
            rows = list(csv.DictReader(f))
        prev = None
        for r in rows:
            cb, det, srv = int(r["callback_ns"]), int(r["detected_ns"]), int(r["servo_ns"])
            detect.append((det - cb) / 1e6)
            loop.append((srv - cb) / 1e6)
            if prev is not None:
                interval.append((cb - prev) / 1e6)
            prev = cb
            found += r["cx"] != "nan"
        if len(rows) > 1:
            secs += (int(rows[-1]["callback_ns"]) - int(rows[0]["callback_ns"])) / 1e9
    return files, sorted(detect), sorted(loop), sorted(interval), secs, found


def main(args):
    print("| run | files | frames | fps | detect avg / p99 / max (ms) "
          "| callback→servo avg / p50 / p99 / p99.9 / max (ms) | frame interval p50 / max (ms) |")
    print("|---|---:|---:|---:|---|---|---|")
    for a in args:
        label, pattern = a.split("=", 1)
        files, detect, loop, interval, secs, _ = load(pattern)
        if not files:
            print(f"| {label} | 0 | | | | | |")
            continue
        avg = lambda v: sum(v) / len(v)
        fps = len(interval) / secs if secs else float("nan")
        print(f"| {label} | {len(files)} | {len(loop)} | {fps:.1f} "
              f"| {avg(detect):.1f} / {pct(detect, 99):.1f} / {detect[-1]:.1f} "
              f"| {avg(loop):.1f} / {pct(loop, 50):.1f} / {pct(loop, 99):.1f} / {pct(loop, 99.9):.1f} / {loop[-1]:.1f} "
              f"| {pct(interval, 50):.1f} / {interval[-1]:.1f} |")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    main(sys.argv[1:])
