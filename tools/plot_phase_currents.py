#!/usr/bin/env python3
"""Plot the three phase currents from the fault trip capture.

    python3 tools/make_visuals.py        # refresh docs/data first if needed
    python3 tools/plot_phase_currents.py

Reads docs/data/fault_trip.csv, which tools/capture.c writes by running
the firmware on the simulator, and writes docs/images/phase-currents.png.
This is simulator output. No board, motor or scope was involved, and the
motor numbers are the assumed ones in params/motor.json.
"""

import csv
import pathlib
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

ROOT = pathlib.Path(__file__).resolve().parent.parent
DATA = ROOT / "docs" / "data" / "fault_trip.csv"
OUT = ROOT / "docs" / "images" / "phase-currents.png"


def main() -> int:
    if not DATA.exists():
        print(f"missing {DATA}, run tools/make_visuals.py first",
              file=sys.stderr)
        return 1
    with DATA.open(newline="") as handle:
        rows = list(csv.DictReader(handle))

    time_ms = [float(r["time_ms"]) for r in rows]
    fig, ax = plt.subplots(figsize=(9, 4.2))
    for key, label, colour in (
        ("ia_ma", "phase A", "#1f6feb"),
        ("ib_ma", "phase B", "#d97706"),
        ("ic_ma", "phase C", "#1b7f3b"),
    ):
        ax.plot(time_ms, [float(r[key]) / 1000.0 for r in rows],
                label=label, color=colour, linewidth=1.4)

    # The trip is where pwm_on first drops; mark it if it is in the capture.
    for row in rows:
        if row["pwm_on"] == "0":
            ax.axvline(float(row["time_ms"]), color="#c0392b",
                       linestyle="--", linewidth=1.0)
            ax.annotate("PWM off (fault trip)",
                        xy=(float(row["time_ms"]), 0),
                        xytext=(4, 8), textcoords="offset points",
                        fontsize=8, color="#c0392b")
            break

    ax.set_xlabel("time (ms), one point per 20 kHz period")
    ax.set_ylabel("phase current (A)")
    ax.set_title("Locked rotor phase currents through the fault trip, "
                 "simulator output "
                 "(not a scope trace)", loc="left", fontsize=11)
    ax.grid(True, color="#e4e7eb", linewidth=0.6)
    ax.legend(frameon=False, fontsize=9)
    for side in ("top", "right"):
        ax.spines[side].set_visible(False)
    fig.tight_layout()
    fig.savefig(OUT, dpi=160)
    print(f"wrote {OUT.relative_to(ROOT)} from {len(rows)} capture rows")
    return 0


if __name__ == "__main__":
    sys.exit(main())
