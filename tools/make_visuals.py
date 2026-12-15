#!/usr/bin/env python3
"""Draw the SVG figures in docs/images from a fresh capture of the model.

    python3 tools/make_visuals.py                     # write docs/data and docs/images
    python3 tools/make_visuals.py --check             # fail if either is stale
    python3 tools/make_visuals.py --capture PATH      # use a specific bldc_capture

The capture tool runs the firmware on the simulator and writes three CSV files.
This script turns those files into three charts, and draws the architecture
diagram. Every figure is model output, not a bench measurement.

Only the standard library is used.
"""

import argparse
import csv
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DATA_DIR = ROOT / "docs" / "data"
IMAGE_DIR = ROOT / "docs" / "images"

DATA_FILES = ["speed_step.csv", "fault_trip.csv", "brake_stop.csv"]
SVG_FILES = [
    "speed-step.svg",
    "fault-trip.svg",
    "brake-stop.svg",
    "architecture.svg",
]

FONT = "system-ui, -apple-system, 'Segoe UI', Helvetica, Arial, sans-serif"
INK = "#1f2933"
MUTED = "#52606d"
GRID = "#e4e7eb"
FRAME = "#cbd2d9"
BLUE = "#1f6feb"
ORANGE = "#d97706"
RED = "#c0392b"
GREEN = "#1b7f3b"
PURPLE = "#6f42c1"
GREY = "#6b7280"


def esc(text):
    return str(text).replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def read_rows(path):
    with open(path, newline="", encoding="utf-8") as handle:
        return list(csv.DictReader(handle))


def svg_header(width, title, subtitle_lines):
    parts = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" '
        f'height="__HEIGHT__" viewBox="0 0 {width} __HEIGHT__" '
        f'role="img" aria-label="{esc(title)}">',
        f"<title>{esc(title)}</title>",
        f"<desc>{esc(' '.join(subtitle_lines))}</desc>",
        "<style>",
        f"text {{ font-family: {FONT}; fill: {INK}; }}",
        ".title { font-size: 24px; font-weight: 700; }",
        f".subtitle {{ font-size: 13.5px; fill: {MUTED}; }}",
        ".axis-label { font-size: 14px; font-weight: 600; }",
        f".tick {{ font-size: 12.5px; fill: {MUTED}; }}",
        ".legend { font-size: 13px; }",
        ".note { font-size: 13px; }",
        f".footer {{ font-size: 12px; fill: #7b8794; }}",
        "</style>",
        f'<rect width="{width}" height="__HEIGHT__" fill="#ffffff"/>',
        f'<text class="title" x="70" y="38">{esc(title)}</text>',
    ]
    last = 60
    for i, line in enumerate(subtitle_lines):
        y = 60 + 18 * i
        parts.append(f'<text class="subtitle" x="70" y="{y}">{esc(line)}</text>')
        last = y
    return parts, last


def svg_finish(parts, width, height):
    parts = [part.replace("__HEIGHT__", str(height)) for part in parts]
    parts.append(
        f'<text class="footer" x="70" y="{height - 16}">'
        "Simulator output, not a bench measurement. "
        "Reproduce with python3 tools/make_visuals.py.</text>"
    )
    parts.append("</svg>")
    return "\n".join(parts) + "\n"


def add_panel(parts, x0, y0, w, h, xlo, xhi, ylo, yhi, xticks, yticks,
              xlabel, ylabel, xtickfmt=None, yticklabels=None):
    def mapx(value):
        return x0 + (value - xlo) / (xhi - xlo) * w

    def mapy(value):
        return y0 + h - (value - ylo) / (yhi - ylo) * h

    parts.append(
        f'<rect x="{x0}" y="{y0}" width="{w}" height="{h}" fill="#fbfcfe" '
        f'stroke="{FRAME}" stroke-width="1"/>'
    )
    for i, tick in enumerate(yticks):
        y = mapy(tick)
        parts.append(
            f'<line x1="{x0}" y1="{y:.1f}" x2="{x0 + w}" y2="{y:.1f}" '
            f'stroke="{GRID}" stroke-width="1"/>'
        )
        label = yticklabels[i] if yticklabels else f"{tick:g}"
        parts.append(
            f'<text class="tick" x="{x0 - 10}" y="{y + 4.2:.1f}" '
            f'text-anchor="end">{esc(label)}</text>'
        )
    for tick in xticks:
        x = mapx(tick)
        parts.append(
            f'<line x1="{x:.1f}" y1="{y0}" x2="{x:.1f}" y2="{y0 + h}" '
            f'stroke="{GRID}" stroke-width="1"/>'
        )
        label = xtickfmt.format(tick) if xtickfmt else f"{tick:g}"
        parts.append(
            f'<text class="tick" x="{x:.1f}" y="{y0 + h + 20:.1f}" '
            f'text-anchor="middle">{esc(label)}</text>'
        )
    parts.append(
        f'<text class="axis-label" x="{x0 + w / 2:.1f}" y="{y0 + h + 44:.1f}" '
        f'text-anchor="middle">{esc(xlabel)}</text>'
    )
    cx = x0 - 62
    cy = y0 + h / 2
    parts.append(
        f'<text class="axis-label" x="{cx:.1f}" y="{cy:.1f}" text-anchor="middle" '
        f'transform="rotate(-90 {cx:.1f} {cy:.1f})">{esc(ylabel)}</text>'
    )
    return mapx, mapy


def add_polyline(parts, points, color, width=2.4, dash=None):
    if not points:
        return
    data = " ".join(f"{x:.1f},{y:.1f}" for x, y in points)
    dash_attr = f' stroke-dasharray="{dash}"' if dash else ""
    parts.append(
        f'<polyline points="{data}" fill="none" stroke="{color}" '
        f'stroke-width="{width}" stroke-linejoin="round" stroke-linecap="round"'
        f"{dash_attr}/>"
    )


def add_legend(parts, x, y, items):
    for i, (label, color, dashed) in enumerate(items):
        yy = y + 19 * i
        dash_attr = ' stroke-dasharray="7 5"' if dashed else ""
        parts.append(
            f'<line x1="{x}" y1="{yy}" x2="{x + 28}" y2="{yy}" stroke="{color}" '
            f'stroke-width="2.4"{dash_attr}/>'
        )
        parts.append(
            f'<text class="legend" x="{x + 36}" y="{yy + 4.5}">{esc(label)}</text>'
        )


def thin(points, limit=900):
    if len(points) <= limit:
        return points
    step = max(1, len(points) // limit)
    out = points[::step]
    if out[-1] != points[-1]:
        out.append(points[-1])
    return out


def step_trace(rows, key_fn, mapx, mapy, x_end):
    points = []
    previous = None
    for row in rows:
        t = float(row["time_ms"])
        value = key_fn(row)
        if previous is None:
            points.append((mapx(t), mapy(value)))
        else:
            points.append((mapx(t), mapy(previous)))
            points.append((mapx(t), mapy(value)))
        previous = value
    if previous is not None:
        points.append((mapx(x_end), mapy(previous)))
    return points


def build_speed_step_svg(csv_path):
    rows = read_rows(csv_path)
    width = 1040
    title = "Speed step and load step through the drive"
    subtitle = [
        "1000 rpm reference through the whole drive. A 0.02 N m load step "
        "arrives at 40 ms. One point per 20 kHz period."
    ]
    parts, header_bottom = svg_header(width, title, subtitle)
    x0, w, h = 92, 900, 230
    y1 = header_bottom + 26
    y2 = y1 + h + 84
    height = y2 + h + 78

    mapx, mapy = add_panel(
        parts, x0, y1, w, h, 0, 80, 0, 1100,
        list(range(0, 81, 10)), list(range(0, 1001, 200)),
        "time (ms)", "speed (rpm)",
    )
    add_polyline(
        parts, [(mapx(0), mapy(1000)), (mapx(80), mapy(1000))], GREY, 2.0, "7 5"
    )
    speed_points = [
        (mapx(float(r["time_ms"])), mapy(float(r["speed_rpm"]))) for r in rows
    ]
    add_polyline(parts, thin(speed_points), BLUE, 2.6)
    load_x = mapx(40)
    parts.append(
        f'<line x1="{load_x:.1f}" y1="{y1}" x2="{load_x:.1f}" y2="{y1 + h}" '
        f'stroke="{ORANGE}" stroke-width="1.6" stroke-dasharray="6 5"/>'
    )
    parts.append(
        f'<text class="note" x="{load_x + 8:.1f}" y="{y1 + 16}" '
        f'fill="{ORANGE}">load step, 0.02 N m</text>'
    )
    add_legend(parts, x0 + w - 180, y1 + h - 46, [
        ("reference", GREY, True),
        ("model speed", BLUE, False),
    ])

    mapx2, mapy2 = add_panel(
        parts, x0, y2, w, h, 0, 80, 0, 5.6,
        list(range(0, 81, 10)), [0, 1, 2, 3, 4, 5],
        "time (ms)", "q axis demand (A)",
    )
    limit_y = mapy2(5.0)
    parts.append(
        f'<line x1="{x0}" y1="{limit_y:.1f}" x2="{x0 + w}" y2="{limit_y:.1f}" '
        f'stroke="{RED}" stroke-width="1.8" stroke-dasharray="6 5"/>'
    )
    parts.append(
        f'<text class="note" x="{x0 + w - 8}" y="{limit_y - 7:.1f}" '
        f'text-anchor="end" fill="{RED}">5.0 A current limit</text>'
    )
    iq_points = [
        (mapx2(float(r["time_ms"])), mapy2(float(r["iq_a"]))) for r in rows
    ]
    add_polyline(parts, thin(iq_points), ORANGE, 2.4)
    parts.append(
        f'<line x1="{mapx2(40):.1f}" y1="{y2}" x2="{mapx2(40):.1f}" '
        f'y2="{y2 + h}" stroke="{ORANGE}" stroke-width="1.6" '
        f'stroke-dasharray="6 5"/>'
    )
    add_legend(parts, x0 + w - 180, y2 + 42, [
        ("q axis demand", ORANGE, False),
        ("current limit", RED, True),
    ])
    return svg_finish(parts, width, height)


def build_fault_trip_svg(csv_path):
    rows = read_rows(csv_path)
    width = 1040
    title = "Locked rotor: the overcurrent latch stops the outputs"
    subtitle = [
        "8 A current demand on a 6.0 A trip, with the rotor held. Rows are the "
        "24-byte telemetry records replayed oldest first at 20 kHz."
    ]
    parts, header_bottom = svg_header(width, title, subtitle)
    x0, w, h = 92, 900, 225
    x_end = (int(rows[-1]["period"]) + 1) * 0.05
    y1 = header_bottom + 26
    y2 = y1 + h + 84
    height = y2 + h + 78

    trip_row = next(r for r in rows if int(r["faults"]) != 0)
    trip_t = float(trip_row["time_ms"])
    ticks = [0.0, 0.5, 1.0, 1.5, 2.0, 2.5, 3.0]

    mapx, mapy = add_panel(
        parts, x0, y1, w, h, 0, 3.0, 0, 8,
        ticks, list(range(0, 9)), "time (ms)", "peak phase current (A)",
        xtickfmt="{:.1f}",
    )
    trip_x = mapx(trip_t)
    parts.append(
        f'<rect x="{trip_x:.1f}" y="{y1}" width="{x0 + w - trip_x:.1f}" '
        f'height="{h}" fill="#fdecea" opacity="0.75"/>'
    )
    trip_y = mapy(6.0)
    parts.append(
        f'<line x1="{x0}" y1="{trip_y:.1f}" x2="{x0 + w}" y2="{trip_y:.1f}" '
        f'stroke="{RED}" stroke-width="1.8" stroke-dasharray="6 5"/>'
    )
    parts.append(
        f'<text class="note" x="{x0 + w - 8}" y="{trip_y - 7:.1f}" '
        f'text-anchor="end" fill="{RED}">6.0 A trip</text>'
    )
    current_points = [
        (mapx(float(r["time_ms"])), mapy(int(r["peak_current_ma"]) / 1000.0))
        for r in rows
    ]
    add_polyline(parts, current_points, BLUE, 2.6)
    parts.append(
        f'<line x1="{trip_x:.1f}" y1="{y1}" x2="{trip_x:.1f}" y2="{y1 + h}" '
        f'stroke="{RED}" stroke-width="1.6" stroke-dasharray="6 5"/>'
    )
    peak_ma = max(int(r["peak_current_ma"]) for r in rows)
    parts.append(
        f'<text class="note" x="{trip_x + 8:.1f}" y="{y1 + 22}" '
        f'fill="#9b1c1c">latch 0x01 at {trip_t:.2f} ms, peak {peak_ma / 1000:.2f} A</text>'
    )

    mapx2, mapy2 = add_panel(
        parts, x0, y2, w, h, 0, 3.0, -0.35, 1.45,
        ticks, [0, 1], "time (ms)", "output state",
        xtickfmt="{:.1f}", yticklabels=["0", "1"],
    )
    trip_x2 = mapx2(trip_t)
    parts.append(
        f'<rect x="{trip_x2:.1f}" y="{y2}" width="{x0 + w - trip_x2:.1f}" '
        f'height="{h}" fill="#fdecea" opacity="0.75"/>'
    )
    pwm_points = step_trace(
        rows, lambda r: int(r["pwm_on"]), mapx2, mapy2, 3.0
    )
    add_polyline(parts, pwm_points, BLUE, 2.4)
    fault_points = step_trace(
        rows, lambda r: 1 if int(r["faults"]) != 0 else 0, mapx2, mapy2, 3.0
    )
    add_polyline(parts, fault_points, RED, 2.4)
    parts.append(
        f'<line x1="{trip_x2:.1f}" y1="{y2}" x2="{trip_x2:.1f}" y2="{y2 + h}" '
        f'stroke="{RED}" stroke-width="1.6" stroke-dasharray="6 5"/>'
    )
    parts.append(
        f'<text class="note" x="{mapx2(0.25):.1f}" y="{mapy2(1.0) - 9:.1f}" '
        f'fill="{BLUE}">outputs on</text>'
    )
    parts.append(
        f'<text class="note" x="{mapx2(1.55):.1f}" y="{mapy2(1.0) - 9:.1f}" '
        f'fill="{RED}">fault latch</text>'
    )
    return svg_finish(parts, width, height)


def build_brake_stop_svg(csv_path):
    rows = read_rows(csv_path)
    width = 1040
    title = "Fault stop at 1000 rpm: the brake is a second fault"
    subtitle = [
        "25.0 V on a 24.0 V bus trips at 20 ms. In the model, outputs off means "
        "all three low sides on, so the turning shaft drives a brake current."
    ]
    parts, header_bottom = svg_header(width, title, subtitle)
    x0, w, h = 92, 900, 225
    x_end = 22.5
    y1 = header_bottom + 26
    y2 = y1 + h + 84
    height = y2 + h + 78

    trip_row = next(r for r in rows if int(r["pwm_on"]) == 0)
    trip_t = float(trip_row["time_ms"])
    xticks = [0, 5, 10, 15, 20]

    mapx, mapy = add_panel(
        parts, x0, y1, w, h, 0, x_end, 0, 1100,
        xticks, list(range(0, 1001, 200)), "time (ms)", "speed (rpm)",
    )
    trip_x = mapx(trip_t)
    parts.append(
        f'<rect x="{trip_x:.1f}" y="{y1}" width="{x0 + w - trip_x:.1f}" '
        f'height="{h}" fill="#fdecea" opacity="0.75"/>'
    )
    parts.append(
        f'<line x1="{x0}" y1="{mapy(1000):.1f}" x2="{x0 + w}" '
        f'y2="{mapy(1000):.1f}" stroke="{GREY}" stroke-width="1.6" '
        f'stroke-dasharray="7 5"/>'
    )
    speed_points = [
        (mapx(float(r["time_ms"])), mapy(float(r["speed_rpm"]))) for r in rows
    ]
    add_polyline(parts, speed_points, BLUE, 2.6)
    parts.append(
        f'<line x1="{trip_x:.1f}" y1="{y1}" x2="{trip_x:.1f}" y2="{y1 + h}" '
        f'stroke="{RED}" stroke-width="1.6" stroke-dasharray="6 5"/>'
    )
    parts.append(
        f'<text class="note" x="{x0 + w - 8}" y="{y1 + 16}" '
        f'text-anchor="end" fill="#9b1c1c">outputs off: brake</text>'
    )
    add_legend(parts, x0 + w - 180, y1 + h - 46, [
        ("model speed", BLUE, False),
        ("1000 rpm", GREY, True),
    ])

    mapx2, mapy2 = add_panel(
        parts, x0, y2, w, h, 0, x_end, 0, 9,
        xticks, list(range(0, 9)), "time (ms)", "peak phase current (A)",
    )
    trip_x2 = mapx2(trip_t)
    parts.append(
        f'<rect x="{trip_x2:.1f}" y="{y2}" width="{x0 + w - trip_x2:.1f}" '
        f'height="{h}" fill="#fdecea" opacity="0.75"/>'
    )
    trip_y = mapy2(6.0)
    parts.append(
        f'<line x1="{x0}" y1="{trip_y:.1f}" x2="{x0 + w}" y2="{trip_y:.1f}" '
        f'stroke="{RED}" stroke-width="1.8" stroke-dasharray="6 5"/>'
    )
    parts.append(
        f'<text class="note" x="{x0 + 8}" y="{trip_y - 7:.1f}" '
        f'text-anchor="start" fill="{RED}">6.0 A trip</text>'
    )
    current_points = [
        (mapx2(float(r["time_ms"])), mapy2(float(r["peak_current_a"])))
        for r in rows
    ]
    add_polyline(parts, current_points, ORANGE, 2.6)
    parts.append(
        f'<line x1="{trip_x2:.1f}" y1="{y2}" x2="{trip_x2:.1f}" y2="{y2 + h}" '
        f'stroke="{RED}" stroke-width="1.6" stroke-dasharray="6 5"/>'
    )
    brake_rows = [r for r in rows if float(r["time_ms"]) > trip_t]
    peak_row = max(brake_rows, key=lambda r: float(r["peak_current_a"]))
    peak = float(peak_row["peak_current_a"])
    parts.append(
        f'<text class="note" x="{x0 + w - 8}" y="{mapy2(peak) - 12:.1f}" '
        f'text-anchor="end" fill="#9b1c1c">peak {peak:.2f} A</text>'
    )
    return svg_finish(parts, width, height)


def build_architecture_svg():
    width, height = 1100, 752
    title = "bldc-drive v1.0.0-software: firmware, boundary, plant and tests"
    subtitle = [
        "Software only. The target port is not written yet; docs/bringup.md "
        "lists what it must implement and how to check it."
    ]
    parts, _ = svg_header(width, title, subtitle)
    parts.append("<defs>")
    parts.append(
        '<marker id="arrow" viewBox="0 0 10 10" refX="9" refY="5" '
        'markerWidth="7" markerHeight="7" orient="auto-start-reverse">'
        f'<path d="M 0 0 L 10 5 L 0 10 z" fill="{MUTED}"/></marker>'
    )
    parts.append("</defs>")

    def box(x, y, w, h, fill, stroke, dash=None, radius=9):
        dash_attr = f' stroke-dasharray="{dash}"' if dash else ""
        parts.append(
            f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{radius}" '
            f'fill="{fill}" stroke="{stroke}" stroke-width="1.6"{dash_attr}/>'
        )

    # Firmware container.
    box(60, 78, 980, 240, "#f0f6ff", BLUE)
    parts.append(
        f'<text x="80" y="106" font-size="16" font-weight="700" fill="#0b3d91">'
        "firmware/: C11, includes hal.h and the C standard only</text>"
    )
    modules = [
        ("svm: vector to duties, dead time", "day 2"),
        ("shunt: three low side shunts", "day 3"),
        ("current loop: PI in rotor frame", "day 3"),
        ("hall: six states to a sector angle", "day 3"),
        ("speed loop: PI at 2 kHz", "day 4"),
        ("position loop: P on the angle", "day 4"),
        ("protection: five trips, one latch", "day 5"),
        ("telemetry: record, ring, replay", "day 6"),
        ("drive: one step, fault stop", "day 6"),
    ]
    col_x = [80, 402, 724]
    row_y = [122, 182, 242]
    for i, (name, day) in enumerate(modules):
        x = col_x[i % 3]
        y = row_y[i // 3]
        highlight = (i == 8)
        box(
            x, y, 296, 48,
            "#ffffff", BLUE if highlight else "#9fb3c8",
            radius=8,
        )
        parts.append(
            f'<text x="{x + 12}" y="{y + 20}" font-size="12.5" '
            f'font-weight="{"700" if highlight else "400"}">{esc(name)}</text>'
        )
        parts.append(
            f'<text x="{x + 282}" y="{y + 20}" font-size="11.5" '
            f'text-anchor="end" fill="#627d98">{esc(day)}</text>'
        )

    # HAL band.
    parts.append(
        f'<line x1="550" y1="318" x2="550" y2="352" stroke="{MUTED}" '
        'stroke-width="2" marker-end="url(#arrow)"/>'
    )
    box(60, 354, 980, 42, "#fff7e6", ORANGE)
    parts.append(
        f'<text x="80" y="380" font-size="14">'
        '<tspan font-weight="700">hal.h</tspan>: the only hardware boundary. '
        "PWM, currents, shunts, halls, bus, angle, temperature, millis, output enable"
        "</text>"
    )

    # Simulator and target port.
    parts.append(
        f'<line x1="300" y1="396" x2="300" y2="430" stroke="{MUTED}" '
        'stroke-width="2" marker-end="url(#arrow)"/>'
    )
    parts.append(
        f'<line x1="800" y1="396" x2="800" y2="430" stroke="{MUTED}" '
        'stroke-width="2" marker-end="url(#arrow)"/>'
    )
    box(60, 432, 480, 140, "#ecfdf5", GREEN)
    parts.append(
        f'<text x="80" y="459" font-size="15" font-weight="700" fill="#115e2f">'
        "sim/hal_sim.c: the plant model</text>"
    )
    sim_lines = [
        "0.1 us steps, switching legs, dead time, ADC latch",
        "shunts, halls, NTC fixed at 25 C, free or held shaft",
        "disabled output = all three low sides on (the brake)",
        "implements hal.h; tests include hal_sim.h for controls",
    ]
    for i, line in enumerate(sim_lines):
        parts.append(
            f'<text x="80" y="{484 + 20 * i}" font-size="13">{esc(line)}</text>'
        )
    box(560, 432, 480, 140, "#f8fafc", "#9aa5b1", dash="7 5")
    parts.append(
        f'<text x="580" y="459" font-size="15" font-weight="700" fill="{MUTED}">'
        "target port: not written yet</text>"
    )
    target_lines = [
        "STM32G431B timers, ADC, encoder, NTC, gate driver",
        "must implement hal.h; no binary or board code in this repo",
        "mapping, order and pass checks: docs/bringup.md",
        "needs the board and the motor datasheet first",
    ]
    for i, line in enumerate(target_lines):
        parts.append(
            f'<text x="580" y="{484 + 20 * i}" font-size="13">{esc(line)}</text>'
        )

    # Tests and tools.
    parts.append(
        f'<line x1="300" y1="572" x2="300" y2="600" stroke="{MUTED}" '
        'stroke-width="2" marker-end="url(#arrow)"/>'
    )
    box(60, 602, 480, 110, "#f5f0ff", PURPLE)
    parts.append(
        f'<text x="80" y="629" font-size="15" font-weight="700" fill="#4c2a91">'
        "tests/: 44 ctest entries</text>"
    )
    test_lines = [
        "41 unit tests on the simulator",
        "header in sync, tune --check, visuals match the model",
    ]
    for i, line in enumerate(test_lines):
        parts.append(
            f'<text x="80" y="{654 + 20 * i}" font-size="13">{esc(line)}</text>'
        )
    box(560, 602, 480, 110, "#f5f7fa", "#627d98")
    parts.append(
        f'<text x="580" y="629" font-size="15" font-weight="700" fill="#334e68">'
        "tools/: data, figures, package</text>"
    )
    tool_lines = [
        "capture.c -> docs/data -> make_visuals.py -> docs/images",
        "package.sh -> dist/bldc-drive-v1.0.0-software.tar.gz",
    ]
    for i, line in enumerate(tool_lines):
        parts.append(
            f'<text x="580" y="{654 + 20 * i}" font-size="13">{esc(line)}</text>'
        )
    parts = [part.replace("__HEIGHT__", str(height)) for part in parts]
    parts.append(
        f'<text class="footer" x="70" y="{height - 16}">'
        "Software only, no hardware measured. Reproduce with "
        "python3 tools/make_visuals.py.</text>"
    )
    parts.append("</svg>")
    return "\n".join(parts) + "\n"


def generate_all(tmp_dir):
    """Return map of output path names to content from captured CSV files."""
    data = {name: (tmp_dir / name).read_bytes() for name in DATA_FILES}
    svgs = {
        "speed-step.svg": build_speed_step_svg(tmp_dir / "speed_step.csv"),
        "fault-trip.svg": build_fault_trip_svg(tmp_dir / "fault_trip.csv"),
        "brake-stop.svg": build_brake_stop_svg(tmp_dir / "brake_stop.csv"),
        "architecture.svg": build_architecture_svg(),
    }
    return data, svgs


def find_capture(explicit):
    if explicit:
        return Path(explicit)
    for candidate in [ROOT / "build" / "dev" / "bldc_capture",
                      ROOT / "build" / "asan" / "bldc_capture"]:
        if candidate.is_file():
            return candidate
    return None


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true",
                        help="fail if docs/data or docs/images is stale")
    parser.add_argument("--capture", help="path to the bldc_capture binary")
    args = parser.parse_args(argv)

    capture = find_capture(args.capture)
    if capture is None or not capture.is_file():
        print("bldc_capture not found. Build it first: "
              "cmake --build --preset dev", file=sys.stderr)
        return 2

    with tempfile.TemporaryDirectory() as temp:
        tmp = Path(temp)
        result = subprocess.run(
            [str(capture), str(tmp)],
            check=False, text=True, capture_output=True,
        )
        if result.returncode != 0:
            sys.stderr.write(result.stderr)
            print("bldc_capture failed", file=sys.stderr)
            return 1
        data, svgs = generate_all(tmp)

    if args.check:
        problems = []
        for name, content in data.items():
            target = DATA_DIR / name
            if not target.exists() or target.read_bytes() != content:
                problems.append(str(target.relative_to(ROOT)))
        for name, content in svgs.items():
            target = IMAGE_DIR / name
            if not target.exists() or target.read_text(encoding="utf-8") != content:
                problems.append(str(target.relative_to(ROOT)))
        if problems:
            print("stale files: " + ", ".join(problems))
            print("run: python3 tools/make_visuals.py")
            return 1
        print(f"visuals match the model ({len(data)} data files, {len(svgs)} figures)")
        return 0

    DATA_DIR.mkdir(parents=True, exist_ok=True)
    IMAGE_DIR.mkdir(parents=True, exist_ok=True)
    for name, content in data.items():
        (DATA_DIR / name).write_bytes(content)
    for name, content in svgs.items():
        (IMAGE_DIR / name).write_text(content, encoding="utf-8")
    print(result.stdout.strip())
    print(f"wrote {len(data)} data files and {len(svgs)} figures")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
