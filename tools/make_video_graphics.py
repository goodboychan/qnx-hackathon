#!/usr/bin/env python3
"""Draw the demo video's graphics at 4K (3840x2160) as SVG and PNG.

    python3 tools/make_video_graphics.py [out_dir]      default ~/workspace/nova-media/graphics

- arch_1.png .. arch_5.png  scene 4: the architecture, built up one part at a time
- latency.png               scene 7: worst wake-up of a 1 ms loop, QNX 8.0 vs Linux, four loads
- vision_memload.png        scene 7: where QNX lost: vision frame rate under memory load
- endcard.png               scene 8: logo, title, repository (from tools/make_logo.py)

Numbers come from results/2026-11-25-suite and results/2026-11-27-nova. Drawn in a
1920x1080 view box and rendered at twice that size. The bottom 200 px stay free for the
captions. Colours: the logo's navy and cream; QNX in the logo's orange, Linux in gray (one
entity highlighted, the rest recessive; every bar is also labelled with its name).

Copyright 2026 Chanseok Kang
SPDX-License-Identifier: Apache-2.0
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_logo  # noqa: E402

NAVY, CREAM, ORANGE = make_logo.NAVY, make_logo.CREAM, "#E8590C"
GRAY, QUIET, RULE = "#6B7787", "#5A6472", "#D9CFC0"
FONT = make_logo.FONT


def text(x, y, size, words, weight=400, fill=NAVY, anchor="start"):
    return (f'<text x="{x:.1f}" y="{y:.1f}" font-family="{FONT}" font-size="{size}" font-weight="{weight}" '
            f'fill="{fill}" text-anchor="{anchor}">{words}</text>')


def page(body, title):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="3840" height="2160" viewBox="0 0 1920 1080" '
            f'role="img" aria-label="{title}"><title>{title}</title><rect width="1920" height="1080" fill="{CREAM}"/>'
            f'<defs><marker id="arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" '
            f'orient="auto-start-reverse"><path d="M0 0L10 5L0 10z" fill="{NAVY}"/></marker></defs>{body}</svg>\n')


def heading(title, subtitle):
    return text(100, 120, 58, title, 700) + text(100, 172, 30, subtitle, 400, QUIET)


# ---- scene 4: architecture ----
def box(x, y, w, h, lines, accent=False):
    stroke, fill = (ORANGE, ORANGE) if accent else (NAVY, "none")
    out = (f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="16" fill="{fill}" fill-opacity="{0.12 if accent else 0}" '
           f'stroke="{stroke}" stroke-width="{4 if accent else 3}"/>')
    out += text(x + 28, y + 58, 38, lines[0], 700)
    for i, line in enumerate(lines[1:]):
        out += text(x + 28, y + 108 + 44 * i, 29, line, 400)
    return out


def arrow(x1, x2, y, label, label2=None):
    out = f'<path d="M{x1} {y}H{x2}" stroke="{NAVY}" stroke-width="3" fill="none" marker-end="url(#arrow)"/>'
    mid = (x1 + x2) / 2
    out += text(mid, y - (52 if label2 else 18), 24, label, 400, QUIET, "middle")
    if label2:
        out += text(mid, y - 20, 24, label2, 400, QUIET, "middle")
    return out


def architecture(step):
    y0, h = 430, 250
    parts = [
        box(60, y0, 320, h, ["Eye camera", "QNX camera", "service", "640x480, 29 fps"]),
        arrow(380, 490, y0 + 125, "frames") + box(490, y0, 400, h, ["tracker (vision)", "UltraFace: finds faces", "SFace: knows who",
                                                                    "runs as qnxuser"]),
        arrow(890, 1060, y0 + 125, "write() to", "/dev/servo") + box(1060, y0, 430, h, ["servod (motion)", "QNX resource manager",
                                                                                       "safe limits, smooth moves", "300 ms watchdog: home"], True),
        arrow(1490, 1590, y0 + 125, "I2C") + box(1590, y0, 270, h, ["Servos", "CRICKIT HAT", "neck and face"]),
        (f'<rect x="490" y="215" width="1000" height="135" rx="16" fill="none" stroke="{NAVY}" stroke-width="3" stroke-dasharray="14 10"/>'
         + text(520, 268, 36, "SLM, QNX's launch monitor", 700)
         + text(520, 322, 29, "starts tracker and servod in order, restarts either on any exit", 400)
         + f'<path d="M690 350V{y0}" stroke="{NAVY}" stroke-width="3" stroke-dasharray="10 8" fill="none" marker-end="url(#arrow)"/>'
         + f'<path d="M1275 350V{y0}" stroke="{NAVY}" stroke-width="3" stroke-dasharray="10 8" fill="none" marker-end="url(#arrow)"/>'),
    ]
    body = heading("Vision never drives the motors", "QNX 8.0 on a Raspberry Pi 5: each box is its own process")
    return page(body + "".join(parts[:step]), "Vision never drives the motors")


# ---- scene 7: charts ----
def bar(x, w, y_base, h, color):
    r = min(8, h / 2)
    return (f'<path d="M{x} {y_base}V{y_base - h + r}Q{x} {y_base - h} {x + r} {y_base - h}H{x + w - r}'
            f'Q{x + w} {y_base - h} {x + w} {y_base - h + r}V{y_base}Z" fill="{color}"/>')


def panel(x0, width, title, values, unit, top, base):
    """values: [(name, value, is_qnx)], own scale from 0."""
    out = text(x0 + width / 2, top - 40, 36, title, 700, NAVY, "middle")
    vmax = max(v for _, v, _ in values) * 1.18
    bw, gap = 96, 34
    total = len(values) * bw + (len(values) - 1) * gap
    x = x0 + (width - total) / 2
    out += f'<path d="M{x0 + 10} {base}H{x0 + width - 10}" stroke="{RULE}" stroke-width="3"/>'
    for name, v, qnx in values:
        h = (base - top) * v / vmax
        out += bar(x, bw, base, h, ORANGE if qnx else GRAY)
        label = f"{v:g}{unit}"
        out += text(x + bw / 2, base - h - 16, 38 if qnx else 32, label, 700 if qnx else 400, NAVY, "middle")
        out += text(x + bw / 2, base + 40, 26, name, 700 if qnx else 400, NAVY, "middle")
        x += bw + gap
    return out


def latency():
    loads = [
        ("Idle", 13, 13, 5),
        ("Memory load", 93, 102, 63),
        ("Pipe IPC", 16, 16, 11),
        ("UDP 20k pps", 15, 13, 8),
    ]
    body = heading("QNX had the shortest worst case under every load",
                   "Worst wake-up of a 1 ms real-time loop, same Raspberry Pi 5 at 1.5 GHz, worst of three 5-minute runs (µs, lower is better)")
    w = 400
    for i, (name, stock, rt, qnx) in enumerate(loads):
        body += panel(100 + i * (w + 40), w, name, [("Linux", stock, False), ("Linux RT", rt, False), ("QNX 8.0", qnx, True)],
                      "", 330, 780)
    return page(body, "QNX had the shortest worst case under every load")


def vision():
    body = heading("Where QNX lost: vision under heavy memory traffic",
                   "Face tracking frame rate on the robot with three cores copying 600 MB/s each (fps, higher is better)")
    body += panel(560, 800, "Frames per second", [("Linux", 29.3, False), ("Linux RT", 29.3, False), ("QNX 8.0", 12.3, True)],
                  "", 300, 730)
    body += text(960, 850, 30, "The motion stays on servod's own smooth profile, so slower vision means a later reaction, not unsafe motion.",
                 400, QUIET, "middle")
    return page(body, "Where QNX lost: vision under heavy memory traffic")


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.expanduser("~/workspace/nova-media/graphics")
    os.makedirs(out, exist_ok=True)
    files = {f"arch_{i}.svg": architecture(i) for i in range(1, 6)}
    files["latency.svg"] = latency()
    files["vision_memload.svg"] = vision()
    end = make_logo.build()["endcard-16x9.svg"]
    files["endcard.svg"] = end.replace('width="1920" height="1080" viewBox', 'width="3840" height="2160" viewBox', 1)
    for name, svg in files.items():
        path = os.path.join(out, name)
        with open(path, "w") as fh:
            fh.write(svg)
        make_logo.to_png(path, path[:-4] + ".png")
        print(path[:-4] + ".png")


if __name__ == "__main__":
    main()
