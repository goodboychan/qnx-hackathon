#!/usr/bin/env python3
"""Draw the demo video's graphics at 4K (3840x2160) as SVG and PNG.

    python3 tools/make_video_graphics.py [out_dir]      default ~/workspace/nova-media/graphics

- arch_1.png .. arch_5.png  scene 4: the architecture, built up one part at a time
- latency.png               scene 7: worst wake-up of a 1 ms loop, QNX 8.0 vs Linux, four loads
- vision_memload.png        scene 7: where QNX lost: vision frame rate under memory load
- endcard.png               scene 8: logo, title, repository (from tools/make_logo.py)

    python3 tools/make_video_graphics.py anim intro|latency|vision|endcard out_dir seconds [cue ...]

writes the animated version as out_dir/0000.png ... at 30 fps (bars grow and count up; the end-card
logo acts out the crash and the return home; intro is the 5 s opening title). Cues are seconds into the animation: latency takes the
moment the Linux bars fade back, vision the moment the closing note appears, endcard the crash and the
return home (defaults 2.4 and 3.5).

Numbers come from results/2026-11-25-suite and results/2026-11-27-nova. Drawn in a
1920x1080 view box and rendered at twice that size. The bottom 200 px stay free for the
captions. Colours: the logo's navy and cream; QNX in the logo's orange, Linux in gray (one
entity highlighted, the rest recessive; every bar is also labelled with its name).

Copyright 2026 Chanseok Kang
SPDX-License-Identifier: Apache-2.0
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_logo  # noqa: E402

NAVY, CREAM, ORANGE = make_logo.NAVY, make_logo.CREAM, "#E8590C"
GRAY, QUIET, RULE = "#6B7787", "#5A6472", "#D9CFC0"
FONT = make_logo.FONT


def text(x, y, size, words, weight=400, fill=NAVY, anchor="start", opacity=1.0):
    op = f' fill-opacity="{opacity:.3f}"' if opacity < 1 else ""
    return (f'<text x="{x:.1f}" y="{y:.1f}" font-family="{FONT}" font-size="{size}" font-weight="{weight}" '
            f'fill="{fill}"{op} text-anchor="{anchor}">{words}</text>')


def clamp(u):
    return min(1.0, max(0.0, u))


def ease_out(u):
    return 1 - (1 - clamp(u)) ** 3


def ease_io(u):
    u = clamp(u)
    return u * u * (3 - 2 * u)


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
def bar(x, w, y_base, h, color, opacity=1.0):
    if h < 0.5:
        return ""
    r = min(8, h / 2)
    op = f' fill-opacity="{opacity:.3f}"' if opacity < 1 else ""
    return (f'<path d="M{x} {y_base}V{y_base - h + r}Q{x} {y_base - h} {x + r} {y_base - h}H{x + w - r}'
            f'Q{x + w} {y_base - h} {x + w} {y_base - h + r}V{y_base}Z" fill="{color}"{op}/>')


def panel(x0, width, title, values, unit, top, base, grow=None, dim=0.0):
    """values: [(name, value, is_qnx)], own scale from 0.

    For the animation: grow gives each bar's progress (0..1; None draws them in full) and the value
    labels count up with it; dim (0..1) fades the Linux bars back so the QNX bar stands out."""
    out = text(x0 + width / 2, top - 40, 36, title, 700, NAVY, "middle")
    vmax = max(v for _, v, _ in values) * 1.18
    bw, gap = 96, 34
    total = len(values) * bw + (len(values) - 1) * gap
    x = x0 + (width - total) / 2
    out += f'<path d="M{x0 + 10} {base}H{x0 + width - 10}" stroke="{RULE}" stroke-width="3"/>'
    for j, (name, v, qnx) in enumerate(values):
        e = 1.0 if grow is None else grow[j]
        h = (base - top) * v / vmax * e
        out += bar(x, bw, base, h, ORANGE if qnx else GRAY, 1.0 if qnx else 1.0 - 0.6 * dim)
        if e > 0:
            shown = f"{v:g}" if e >= 1 else (f"{round(v * e)}" if float(v).is_integer() else f"{v * e:.1f}")
            op = clamp(e / 0.25) * (1.0 if qnx else 1.0 - 0.45 * dim)
            out += text(x + bw / 2, base - h - 16, 38 if qnx else 32, shown + unit, 700 if qnx else 400, NAVY, "middle", op)
        out += text(x + bw / 2, base + 40, 26, name, 700 if qnx else 400, NAVY, "middle")
        x += bw + gap
    return out


def latency(t=None, emphasis=None):
    """The chart; with t (seconds into the animation) the panels grow in turn, and from `emphasis` on
    the Linux bars fade back."""
    loads = [
        ("Idle", 13, 13, 5),
        ("Memory load", 93, 102, 63),
        ("Pipe IPC", 16, 16, 11),
        ("UDP 20k pps", 15, 13, 8),
    ]
    body = heading("QNX had the shortest worst case under every load",
                   "Worst wake-up of a 1 ms real-time loop, same Raspberry Pi 5 at 1.5 GHz, worst of three 5-minute runs (µs, lower is better)")
    w = 400
    dim = 0.0 if t is None or emphasis is None else ease_io((t - emphasis) / 0.5)
    for i, (name, stock, rt, qnx) in enumerate(loads):
        grow = None if t is None else [ease_out((t - 0.3 - 0.35 * i - 0.1 * j) / 0.8) for j in range(3)]
        body += panel(100 + i * (w + 40), w, name, [("Linux", stock, False), ("Linux RT", rt, False), ("QNX 8.0", qnx, True)],
                      "", 330, 780, grow, dim)
    return page(body, "QNX had the shortest worst case under every load")


def vision(t=None, note=None):
    """The chart; with t the bars grow in turn and the closing note fades in at `note`."""
    body = heading("Where QNX lost: vision under heavy memory traffic",
                   "Face tracking frame rate on the robot with three cores copying 600 MB/s each (fps, higher is better)")
    grow = None if t is None else [ease_out((t - 0.3 - 0.3 * j) / 0.9) for j in range(3)]
    body += panel(560, 800, "Frames per second", [("Linux", 29.3, False), ("Linux RT", 29.3, False), ("QNX 8.0", 12.3, True)],
                  "", 300, 730, grow)
    op = 1.0 if t is None or note is None else ease_io((t - note) / 0.5)
    if op > 0:
        body += text(960, 850, 30, "The motion stays on servod's own smooth profile, so slower vision means a later reaction, not unsafe motion.",
                     400, QUIET, "middle", op)
    return page(body, "Where QNX lost: vision under heavy memory traffic")


def endcard(t=None, crash=2.4, home=3.5):
    """The end card at 4K. With t the logo acts out the demo: the head tracks (turned down a little),
    its camera eye goes out at `crash`, the arrow swings it home from `home`, the eye comes back and
    it nods; then the text lines rise in."""
    if t is None:
        svg = make_logo.endcard()
    else:
        head = 12 * (1 - ease_io((t - home) / 1.0)) + 7 * math.sin(math.pi * clamp((t - home - 1.5) / 0.7))
        arrow = ease_io((t - home) / 0.8)
        pupil = 1 - ease_io((t - crash) / 0.25) if t < home + 1.1 else ease_out((t - home - 1.1) / 0.3)
        reveal = [ease_out((t - home - 1.0 - 0.3 * k) / 0.6) for k in range(4)]
        svg = make_logo.endcard((head, arrow, pupil), reveal)
    return svg.replace('width="1920" height="1080" viewBox', 'width="3840" height="2160" viewBox', 1)


def intro(t=None):
    """The opening title, 5 s: the logo fades in at the centre, its camera eye lights up and the arrow
    swings the head home; then the logo moves left and the title is wiped in beside it, followed by
    the subtitle lines. t=None draws the last frame."""
    t = 5.0 if t is None else t
    mh, gap, tw = 420, 70, 960
    mw = make_logo.width_for(mh)
    x_end = (1920 - (mw + gap + tw)) / 2
    m = ease_io((t - 2.1) / 0.7)                       # move to the left, shrinking a little
    h = mh * (1.25 - 0.25 * m)
    x = (1920 - make_logo.width_for(h)) / 2 * (1 - m) + x_end * m
    y = (540 - h / 2) * (1 - m) + (540 - mh / 2) * m
    head = 12 * (1 - ease_io((t - 0.8) / 1.0))
    body = (f'<g opacity="{ease_io(t / 0.5):.3f}">'
            + make_logo.mark_posed("i", x, y, h, head, ease_io((t - 0.8) / 0.8), ease_out((t - 0.45) / 0.3)) + "</g>")
    tx = x_end + mw + gap
    for k, (yy, words) in enumerate([(482, "When the AI Crashes,"), (578, "the Robot Doesn't")]):
        u = ease_io((t - 2.3 - 0.15 * k) / 0.6)
        if u > 0:
            body += (f'<clipPath id="w{k}"><rect x="{tx - 10:.1f}" y="{yy - 90}" width="{(tw + 40) * u:.1f}" height="125"/>'
                     f'</clipPath><g clip-path="url(#w{k})">' + text(tx, yy, 84, words, 700, NAVY, "start", 0.3 + 0.7 * u) + "</g>")
    for yy, size, words, weight, fill, op, t0 in [(642, 34, "A robot head rebuilt from scratch on QNX 8.0", 400, NAVY, 0.75, 2.9),
                                                  (694, 28, "Raspberry Pi 5 · ONNX Runtime · open source", 600, ORANGE, 1.0, 3.3)]:
        r = ease_out((t - t0) / 0.6)
        if r > 0:
            body += text(tx, yy + 16 * (1 - r), size, words, weight, fill, "start", op * r)
    r = ease_out((t - 3.9) / 0.6)
    if r > 0:
        body += text(960, 1010, 22, "QNX Global Hackathon 2026 · Robotics &amp; Medical", 400, NAVY, "middle", 0.55 * r)
    return page(body, make_logo.TITLE)


ANIM = {"latency": latency, "vision": vision, "endcard": endcard, "intro": intro}


def _frame(job):
    name, out, i, cues = job
    path = os.path.join(out, f"{i:04d}.svg")
    with open(path, "w") as fh:
        fh.write(ANIM[name](i / 30, *cues))
    make_logo.to_png(path, path[:-4] + ".png")
    os.remove(path)


def animate(name, out, seconds, cues):
    """Write out/0000.png ... at 30 fps; the video holds the last frame after that."""
    import multiprocessing
    os.makedirs(out, exist_ok=True)
    jobs = [(name, out, i, cues) for i in range(round(seconds * 30) + 1)]
    with multiprocessing.Pool() as pool:
        pool.map(_frame, jobs)
    print(f"{out}: {len(jobs)} frames")


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "anim":
        animate(sys.argv[2], sys.argv[3], float(sys.argv[4]), [float(c) for c in sys.argv[5:]])
        return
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
