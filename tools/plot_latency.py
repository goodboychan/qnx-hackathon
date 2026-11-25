#!/usr/bin/env python3
"""Plot rt_loop latency histograms as tail-latency (CCDF) curves in a standalone SVG.

Each panel shows, for every latency x, the fraction of loop iterations that woke up
x microseconds late or later, on a log scale. That makes the rare worst cases that
matter for real-time control visible instead of hiding them under the average.

Usage:
  tools/plot_latency.py OUT.svg "Panel title" LABEL=hist.csv [LABEL=hist.csv ...] \
      [--panel "Panel title" LABEL=hist.csv ...]

No third-party packages are needed (standard library only).

Copyright 2026 Chanseok Kang
SPDX-License-Identifier: Apache-2.0
"""
import csv
import math
import sys

# Categorical slots 1-3 (blue, orange, aqua) validated light/dark; text tokens.
SERIES = [("#2a78d6", "#3987e5", ""), ("#eb6834", "#d95926", "6 4"), ("#1baf7a", "#199e70", "2 3")]
PANEL_W, PANEL_H = 420, 300
M_LEFT, M_RIGHT, M_TOP, M_BOTTOM = 64, 96, 48, 52
GAP = 24


def load_ccdf(path):
    counts = {}
    with open(path, newline="") as f:
        for row in csv.DictReader(f):
            key = row["latency_us"]
            if key.startswith(">="):
                continue  # overflow (>= 10 ms) is reported separately by rt_loop
            counts[int(key)] = int(row["count"])
    total = sum(counts.values())
    pts, remaining = [], total
    for b in sorted(counts):
        pts.append((b, remaining / total))
        remaining -= counts[b]
    last = max(counts)
    return pts, last + 1, total


def parse_args(argv):
    out = argv[0]
    panels, cur = [], None
    i = 1
    while i < len(argv):
        a = argv[i]
        if a == "--panel":
            i += 1
            cur = {"title": argv[i], "series": []}
            panels.append(cur)
        elif cur is None:
            cur = {"title": a, "series": []}
            panels.append(cur)
        else:
            label, path = a.split("=", 1)
            cur["series"].append((label, path))
        i += 1
    return out, panels


def esc(s):
    return s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def main(argv):
    if len(argv) < 3:
        print(__doc__, file=sys.stderr)
        return 2
    out, panels = parse_args(argv)
    data = [[(lbl, *load_ccdf(p)) for lbl, p in pn["series"]] for pn in panels]

    xmax = max(end for panel in data for _, _, end, _ in panel)
    xmax = int(math.ceil(xmax / 10.0) * 10)
    ymin_exp = math.floor(math.log10(min(1.0 / n for panel in data for *_, n in panel)))

    width = len(panels) * (M_LEFT + PANEL_W + M_RIGHT) + (len(panels) - 1) * GAP
    height = M_TOP + PANEL_H + M_BOTTOM + 28

    o = []
    o.append(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {width} {height}" width="{width}" height="{height}" '
             'font-family="-apple-system, Segoe UI, Helvetica, Arial, sans-serif">')
    css = [":root{--surface:#fcfcfb;--ink:#0b0b0b;--ink2:#52514e;--grid:#e6e5e0;"]
    css += [f"--s{i}:{light};" for i, (light, _, _) in enumerate(SERIES)]
    css += ["}@media (prefers-color-scheme: dark){:root{--surface:#1a1a19;--ink:#f0efec;--ink2:#c3c2b7;--grid:#353532;"]
    css += [f"--s{i}:{dark};" for i, (_, dark, _) in enumerate(SERIES)]
    css += ["}}", ".bg{fill:var(--surface)}.t{fill:var(--ink)}.t2{fill:var(--ink2)}.t,.t2{paint-order:stroke;stroke:var(--surface);stroke-width:4px;stroke-linejoin:round}.g{stroke:var(--grid)}"]
    o.append("<style>" + "".join(css) + "</style>")
    o.append(f'<rect class="bg" width="{width}" height="{height}"/>')

    for pi, (panel, series) in enumerate(zip(panels, data)):
        x0 = pi * (M_LEFT + PANEL_W + M_RIGHT + GAP) + M_LEFT
        y0 = M_TOP

        def sx(v):
            return x0 + v / xmax * PANEL_W

        def sy(p):
            return y0 + (0 - math.log10(p)) / (0 - ymin_exp) * PANEL_H

        o.append(f'<text class="t" x="{x0}" y="{y0 - 24}" font-size="15" font-weight="600">{esc(panel["title"])}</text>')
        # grid + y axis (log)
        for e in range(0, ymin_exp - 1, -1):
            y = sy(10 ** e)
            o.append(f'<line class="g" x1="{x0}" x2="{x0 + PANEL_W}" y1="{y:.1f}" y2="{y:.1f}" stroke-width="1"/>')
            label = f"{100 * 10 ** e:.{max(0, -e - 2)}f}%"
            o.append(f'<text class="t2" x="{x0 - 8}" y="{y + 4:.1f}" font-size="11" text-anchor="end">{label}</text>')
        for v in range(0, xmax + 1, 10):
            x = sx(v)
            o.append(f'<line class="g" x1="{x:.1f}" x2="{x:.1f}" y1="{y0}" y2="{y0 + PANEL_H}" stroke-width="1"/>')
            o.append(f'<text class="t2" x="{x:.1f}" y="{y0 + PANEL_H + 18}" font-size="11" text-anchor="middle">{v}</text>')
        o.append(f'<text class="t2" x="{x0 + PANEL_W / 2}" y="{y0 + PANEL_H + 40}" font-size="12" text-anchor="middle">wake-up latency (µs)</text>')
        if pi == 0:
            o.append(f'<text class="t2" transform="translate({x0 - 50},{y0 + PANEL_H / 2}) rotate(-90)" font-size="12" '
                     'text-anchor="middle">iterations at least this late</text>')

        labels = []  # (y, x, text, max_text)
        for si, (label, pts, end, n) in enumerate(series):
            path = []
            for k, (b, p) in enumerate(pts):
                nxt = pts[k + 1][0] if k + 1 < len(pts) else end
                path.append(f"{'M' if k == 0 else 'L'}{sx(b):.1f},{sy(p):.1f} L{sx(nxt):.1f},{sy(p):.1f}")
            path.append(f"L{sx(end):.1f},{y0 + PANEL_H:.1f}")
            dash = SERIES[si][2]
            dash_attr = f' stroke-dasharray="{dash}"' if dash else ""
            o.append(f'<path d="{" ".join(path)}" fill="none" stroke="var(--s{si})" stroke-width="2" '
                     f'stroke-linejoin="round"{dash_attr}><title>{esc(label)}: max {end - 1}–{end} µs, {n} samples</title></path>')
            labels.append([sy(pts[-1][1]), sx(end) + 6, label, f"max {end - 1}+ µs"])
        # Direct labels at each tail: keep them inside the plot (clear of the x ticks)
        # and push overlapping two-line labels upward.
        bottom = y0 + PANEL_H - 26
        labels.sort(key=lambda l: -l[0])
        prev = None
        for lab in labels:
            lab[0] = min(lab[0], bottom)
            if prev is not None and prev - lab[0] < 30:
                lab[0] = prev - 30
            prev = lab[0]
        for ly, lx, text, maxtext in labels:
            o.append(f'<text class="t" x="{lx:.1f}" y="{ly + 4:.1f}" font-size="11">{esc(text)}</text>')
            o.append(f'<text class="t2" x="{lx:.1f}" y="{ly + 17:.1f}" font-size="10">{esc(maxtext)}</text>')

    # legend (always present for >= 2 series)
    lx, ly = M_LEFT, height - 12
    labels = [lbl for lbl, _ in panels[0]["series"]]
    for si, lbl in enumerate(labels):
        dash = SERIES[si][2]
        dash_attr = f' stroke-dasharray="{dash}"' if dash else ""
        o.append(f'<line x1="{lx}" x2="{lx + 24}" y1="{ly - 4}" y2="{ly - 4}" stroke="var(--s{si})" stroke-width="2"{dash_attr}/>')
        o.append(f'<text class="t" x="{lx + 30}" y="{ly}" font-size="12">{esc(lbl)}</text>')
        lx += 40 + 8 * len(lbl)
    o.append("</svg>")
    with open(out, "w") as f:
        f.write("\n".join(o) + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
