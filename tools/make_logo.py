#!/usr/bin/env python3
"""Draw the project logo as SVG (and PNG, where librsvg is available) into assets/logo/.

    python3 tools/make_logo.py

A robot head in profile with a camera eye, on a neck joint, and an arrow that swings
around the back of the head: the head returning home when the vision process dies.

Outputs (SVG always; PNG when PyGObject with librsvg is installed):
- mark.svg            the mark alone on a transparent background
- mark-light.svg      the same in cream, for dark backgrounds
- icon.svg / .png     head and eye only, square, readable down to favicon size
- thumbnail-3x2.svg / .png    1536 x 1024, the Devpost thumbnail
- social-2x1.svg / .png       1280 x 640, the GitHub social preview, with the title
- endcard-16x9.svg / .png     1920 x 1080, the last frame of the video

The geometry is written out below so it can be edited by hand; there is no randomness.

Copyright 2026 Chanseok Kang
SPDX-License-Identifier: Apache-2.0
"""
import math
import os
import sys

NAVY = "#0F1724"
ORANGE = "#FF5A0A"
CREAM = "#FBF3E6"
FONT = "'Ubuntu Sans', 'Inter', 'Helvetica Neue', Arial, sans-serif"
TITLE = "When the AI Crashes, the Robot Doesn't"
REPO = "github.com/goodboychan/qnx-hackathon"

# Mark coordinates (y down). The head is the union of a cranium circle and the face profile.
C = (330.0, 320.0)       # cranium centre
R_HEAD = 290.0
EYE = (415.0, 300.0)     # camera eye: a ring cut out of the head, with a pupil looking forward
EYE_R, PUPIL_R, PUPIL = 128.0, 52.0, (448.0, 298.0)
PIVOT = (330.0, 660.0)   # neck joint: a disc in a ring cut out of the head and the stand
PIVOT_R, GAP_R = 50.0, 80.0

FACE = ("M 552 134 L 628 134 Q 642 134 642 148 L 642 186 Q 642 200 628 200 "
        "L 606 200 Q 598 201 599 210 L 600 226 L 646 356 Q 652 372 652 388 L 652 416 "
        "Q 652 428 640 428 L 622 428 Q 616 428 616 436 L 616 566 Q 616 606 576 606 "
        "L 330 606 L 330 300 Z")
STAND = ("M 230 704 L 430 704 L 440 770 L 490 770 Q 502 770 510 780 L 534 818 Q 540 828 540 840 "
         "L 540 856 Q 540 872 524 872 L 136 872 Q 120 872 120 856 L 120 840 Q 120 828 126 818 "
         "L 150 780 Q 158 770 170 770 L 220 770 Z")

# Arrow: a tapered arc around the cranium centre, ending in a head that points along the arc.
ARC_R = 360.0
ARC_FROM, ARC_TO = 208.0, 132.0   # degrees, y down: from upper back to lower back
TAIL_W, SHAFT_W = 2.0, 56.0
HEAD_HALF, HEAD_LEN = 46.0, 78.0


def f(v):
    return f"{v:.1f}".rstrip("0").rstrip(".")


def arrow_path(p=1.0):
    """The arrow; p < 1 draws only its first part (for the video), with the head at the leading end."""
    n = 120
    outer, inner = [], []
    for i in range(n + 1):
        u = i / n * p
        th = math.radians(ARC_FROM + (ARC_TO - ARC_FROM) * u)
        w = TAIL_W + (SHAFT_W - TAIL_W) * (u ** 0.7)
        for lst, r in ((outer, ARC_R + w / 2), (inner, ARC_R - w / 2)):
            lst.append((C[0] + r * math.cos(th), C[1] + r * math.sin(th)))
    th = math.radians(ARC_FROM + (ARC_TO - ARC_FROM) * p)
    k = min(1.0, p / 0.25)                    # the head grows in over the first quarter
    nx, ny = math.cos(th), math.sin(th)       # outward normal at the end
    tx, ty = math.sin(th), -math.cos(th)      # direction of travel (angle decreasing)
    ex, ey = C[0] + ARC_R * nx, C[1] + ARC_R * ny
    b_out = (ex + k * HEAD_HALF * nx, ey + k * HEAD_HALF * ny)
    b_in = (ex - k * HEAD_HALF * nx, ey - k * HEAD_HALF * ny)
    tip = (ex + k * HEAD_LEN * tx, ey + k * HEAD_LEN * ty)
    pts = outer + [b_out, tip, b_in] + inner[::-1]
    d = "M " + " L ".join(f"{f(x)} {f(y)}" for x, y in pts)
    d += " Z"
    xs = [p[0] for p in pts]
    ys = [p[1] for p in pts]
    return d, (min(xs) - TAIL_W, min(ys) - TAIL_W, max(xs), max(ys))


ARROW, ARROW_BOX = arrow_path()
BOX = (min(ARROW_BOX[0], C[0] - R_HEAD), C[1] - R_HEAD, 652.0, 872.0)   # mark bounds
ICON_BOX = (C[0] - R_HEAD, C[1] - R_HEAD, 652.0, C[1] + R_HEAD + 2)


def mark(uid, x, y, h, ink=NAVY, accent=ORANGE, full=True):
    """The mark scaled to height h with its top-left corner at (x, y)."""
    bx0, by0, bx1, by1 = BOX if full else ICON_BOX
    s = h / (by1 - by0)
    holes = f'<circle cx="{f(EYE[0])}" cy="{f(EYE[1])}" r="{f(EYE_R)}" fill="#000"/>'
    if full:
        holes += f'<circle cx="{f(PIVOT[0])}" cy="{f(PIVOT[1])}" r="{f(GAP_R)}" fill="#000"/>'
    body = (f'<circle cx="{f(C[0])}" cy="{f(C[1])}" r="{f(R_HEAD)}"/><path d="{FACE}"/>'
            + (f'<path d="{STAND}"/>' if full else ""))
    out = (f'<g transform="translate({f(x)} {f(y)}) scale({s:.5f}) translate({f(-bx0)} {f(-by0)})">'
           f'<mask id="{uid}" maskUnits="userSpaceOnUse" x="-200" y="-200" width="1200" height="1300">'
           f'<rect x="-200" y="-200" width="1200" height="1300" fill="#fff"/>{holes}</mask>'
           f'<g fill="{ink}" mask="url(#{uid})">{body}</g>'
           f'<circle cx="{f(PUPIL[0])}" cy="{f(PUPIL[1])}" r="{f(PUPIL_R)}" fill="{ink}"/>')
    if full:
        out += (f'<circle cx="{f(PIVOT[0])}" cy="{f(PIVOT[1])}" r="{f(PIVOT_R)}" fill="{ink}"/>'
                f'<path d="{ARROW}" fill="{accent}"/>')
    return out + "</g>"


def mark_posed(uid, x, y, h, head_deg=0.0, arrow=1.0, pupil=1.0, ink=NAVY, accent=ORANGE):
    """The full mark in a pose, for the video's animated end card.

    head_deg turns the head about the neck joint (positive: clockwise, face down); arrow (0..1) is how
    much of the arrow is drawn; pupil (0..1) scales the pupil (0: the camera eye is off).
    The gap ring is centred on the neck joint, so it stays put while the head turns.
    """
    bx0, by0, bx1, by1 = BOX
    s = h / (by1 - by0)
    gap = f'<circle cx="{f(PIVOT[0])}" cy="{f(PIVOT[1])}" r="{f(GAP_R)}" fill="#000"/>'
    eye = f'<circle cx="{f(EYE[0])}" cy="{f(EYE[1])}" r="{f(EYE_R)}" fill="#000"/>'
    box = 'maskUnits="userSpaceOnUse" x="-200" y="-200" width="1200" height="1300"'
    out = (f'<g transform="translate({f(x)} {f(y)}) scale({s:.5f}) translate({f(-bx0)} {f(-by0)})">'
           f'<mask id="{uid}h" {box}><rect x="-200" y="-200" width="1200" height="1300" fill="#fff"/>{eye}{gap}</mask>'
           f'<mask id="{uid}s" {box}><rect x="-200" y="-200" width="1200" height="1300" fill="#fff"/>{gap}</mask>'
           f'<path d="{STAND}" fill="{ink}" mask="url(#{uid}s)"/>'
           f'<circle cx="{f(PIVOT[0])}" cy="{f(PIVOT[1])}" r="{f(PIVOT_R)}" fill="{ink}"/>'
           f'<g transform="rotate({head_deg:.3f} {f(PIVOT[0])} {f(PIVOT[1])})">'
           f'<g fill="{ink}" mask="url(#{uid}h)"><circle cx="{f(C[0])}" cy="{f(C[1])}" r="{f(R_HEAD)}"/><path d="{FACE}"/></g>')
    if pupil > 0:
        out += f'<circle cx="{f(PUPIL[0])}" cy="{f(PUPIL[1])}" r="{PUPIL_R * pupil:.2f}" fill="{ink}"/>'
    out += "</g>"
    if arrow > 0:
        out += f'<path d="{arrow_path(arrow)[0]}" fill="{accent}"/>'
    return out + "</g>"


def width_for(h, full=True):
    bx0, by0, bx1, by1 = BOX if full else ICON_BOX
    return h * (bx1 - bx0) / (by1 - by0)


def svg(w, h, body, bg=None, title="QNX robot head logo"):
    back = f'<rect width="{w}" height="{h}" fill="{bg}"/>' if bg else ""
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}" '
            f'role="img" aria-label="{title}"><title>{title}</title>{back}{body}</svg>\n')


def text(x, y, size, words, weight=400, fill=NAVY, anchor="start", opacity=1.0):
    return (f'<text x="{f(x)}" y="{f(y)}" font-family="{FONT}" font-size="{size}" font-weight="{weight}" '
            f'fill="{fill}" fill-opacity="{opacity}" text-anchor="{anchor}">{words}</text>')


def build():
    files = {}
    pad = 24
    mh = 600
    mw = width_for(mh)
    files["mark.svg"] = svg(round(mw + 2 * pad), mh + 2 * pad, mark("m", pad, pad, mh))
    files["mark-light.svg"] = svg(round(mw + 2 * pad), mh + 2 * pad, mark("m", pad, pad, mh, ink=CREAM))
    ih = 400
    iw = width_for(ih, full=False)
    files["icon.svg"] = svg(512, 512, mark("i", (512 - iw) / 2, (512 - ih) / 2, ih, full=False), bg=CREAM)

    th = 800
    files["thumbnail-3x2.svg"] = svg(1536, 1024, mark("t", (1536 - width_for(th)) / 2, 112, th), bg=CREAM)

    sh = 500
    files["social-2x1.svg"] = svg(1280, 640, mark("s", 80, 70, sh)
                                  + text(560, 262, 58, "When the AI Crashes,", 700)
                                  + text(560, 332, 58, "the Robot Doesn't", 700)
                                  + text(560, 404, 28, "A robot head rebuilt from scratch on QNX 8.0", 400, opacity=0.75)
                                  + text(560, 450, 24, "Raspberry Pi 5 · ONNX Runtime · Apache-2.0", 500, fill=ORANGE),
                                  bg=CREAM, title=TITLE)

    files["endcard-16x9.svg"] = endcard()
    return files


def endcard(pose=None, reveal=(1.0, 1.0, 1.0, 1.0)):
    """The 1920 x 1080 end card. For the video's animation, pose = (head_deg, arrow, pupil) poses the
    mark and reveal (0..1 per text line) fades each line in as it rises into place."""
    eh = 560
    mx = (1920 - width_for(eh)) / 2
    m = mark("e", mx, 110, eh) if pose is None else mark_posed("e", mx, 110, eh, *pose)
    lines = [(790, 72, TITLE, 700, NAVY, 1.0), (870, 36, "Open source, with a step-by-step tutorial", 400, NAVY, 0.75),
             (940, 34, REPO, 500, ORANGE, 1.0), (1010, 26, "QNX 8.0 · Raspberry Pi 5 · ONNX Runtime", 400, NAVY, 0.6)]
    body = m
    for (y, size, words, weight, fill, op), r in zip(lines, reveal):
        if r > 0:
            body += text(960, y + 24 * (1 - r), size, words, weight, fill=fill, anchor="middle", opacity=op * r)
    return svg(1920, 1080, body, bg=CREAM, title=TITLE)


def to_png(svg_path, png_path):
    try:
        import gi
        gi.require_version("Rsvg", "2.0")
        from gi.repository import Rsvg
    except (ImportError, ValueError):
        return False
    Rsvg.Handle.new_from_file(svg_path).get_pixbuf().savev(png_path, "png", [], [])
    return True


def main():
    top = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out = os.path.join(top, "assets", "logo")
    os.makedirs(out, exist_ok=True)
    for name, data in build().items():
        path = os.path.join(out, name)
        with open(path, "w") as fh:
            fh.write(data)
        made = [name]
        if name not in ("mark.svg", "mark-light.svg"):
            if to_png(path, path[:-4] + ".png"):
                made.append(name[:-4] + ".png")
        print(" ".join(made))


if __name__ == "__main__":
    sys.exit(main())
