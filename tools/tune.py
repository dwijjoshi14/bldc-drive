#!/usr/bin/env python3
"""Print the loop gains from params/motor.json, with the predicted margins.

The three loops are cascaded: current at 20 kHz, speed at 2 kHz, position with
no rate of its own. Each loop is designed from the plant pole it sees, and this
tool prints the gains and the margin the design leaves.

The prediction is a model too. It uses the design closed current loop, a first
order lag at the wanted current band, and a zero order hold at the speed rate.
A real drive has encoder quantisation, a filter and current loop dynamics that
do not match the design exactly, so the margin here is the margin of the model.

    python3 tools/tune.py           # print the gains and the margins
    python3 tools/tune.py --check   # exit 1 if the design is not sane

Only the standard library is used.
"""

import argparse
import cmath
import json
import math
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / "params" / "motor.json"

# Where a loop has to sit relative to the loop inside it.
MIN_SEPARATION = 5.0
# Where the speed loop puts its integrator zero, as a fraction of its band.
ZERO_RATIO = 5.0
MIN_PHASE_MARGIN_DEG = 45.0
MAX_PHASE_MARGIN_DEG = 90.0


def zoh(s, ts):
    """Zero order hold at the sample period ts."""
    if abs(s * ts) < 1e-12:
        return 1.0 + 0.0j
    return (1.0 - cmath.exp(-s * ts)) / (s * ts)


def one_pole(s, corner_hz):
    """First order closed loop, used as the inner loop model."""
    return 1.0 / (1.0 + s / (2.0 * math.pi * corner_hz))


def crossover(loop, low_hz, high_hz):
    """Frequency where |loop| is 1, by bisection on log frequency."""
    lo = math.log(low_hz)
    hi = math.log(high_hz)
    f_lo = abs(loop(2j * math.pi * low_hz)) - 1.0
    for _ in range(200):
        mid = 0.5 * (lo + hi)
        f_mid = abs(loop(2j * math.pi * math.exp(mid))) - 1.0
        if (f_mid > 0.0) == (f_lo > 0.0):
            lo = mid
            f_lo = f_mid
        else:
            hi = mid
    return math.exp(0.5 * (lo + hi))


def phase_margin_deg(loop, f_hz):
    """180 degrees plus the phase of the loop transfer at f_hz."""
    value = loop(2j * math.pi * f_hz)
    return 180.0 + math.degrees(cmath.phase(value))


def design(par):
    """Return every gain and predicted number, from the parameter values."""
    r = par["PHASE_R_OHM"]
    l = par["PHASE_L_H"]
    kt = par["KT_NM_PER_A"]
    j = par["INERTIA_KG_M2"]
    b = par["VISCOUS_NM_S"]
    f_current = par["CURRENT_LOOP_HZ"]
    f_speed = par["SPEED_LOOP_BW_HZ"]
    f_position = par["POSITION_LOOP_BW_HZ"]
    f_tick = par["SPEED_LOOP_HZ"]
    ts = 1.0 / f_tick

    w_cur = 2.0 * math.pi * f_current
    kp_cur = l * w_cur
    ki_cur = r * w_cur

    w_speed = 2.0 * math.pi * f_speed
    kp_speed = j * w_speed / kt
    # The integrator zero at a fifth of the band, not at b / J: b is small and
    # assumed, and cancelling that pole would leave a tail of J / b on a load
    # step. firmware/speed_loop.c holds the same ratio.
    ki_speed = kp_speed * w_speed / ZERO_RATIO

    kp_position = 2.0 * math.pi * f_position

    def speed_loop(s):
        # PI times the mechanical plant, then the inner current loop and the
        # hold of the 2 kHz tick.
        return ((kp_speed + ki_speed / s) * kt / (j * s + b)
                * one_pole(s, f_current) * zoh(s, ts))

    def position_loop(s):
        # P times the closed speed loop, held at the speed rate.
        return (kp_position / s * one_pole(s, f_speed) * zoh(s, ts))

    f_speed_x = crossover(speed_loop, 1.0, 0.5 * f_tick)
    f_position_x = crossover(position_loop, 0.1, 0.5 * f_tick)

    return {
        "kp_current": kp_cur,
        "ki_current": ki_cur,
        "kp_speed": kp_speed,
        "ki_speed": ki_speed,
        "kp_position": kp_position,
        "f_current": f_current,
        "f_speed_design": f_speed,
        "f_position_design": f_position,
        "f_speed_crossover": f_speed_x,
        "f_position_crossover": f_position_x,
        "pm_speed": phase_margin_deg(speed_loop, f_speed_x),
        "pm_position": phase_margin_deg(position_loop, f_position_x),
        "tick_hz": f_tick,
        "pole_hz": b / (2.0 * math.pi * j),
    }


def check(numbers, par):
    """Return a list of (text, ok) for the design rules."""
    rows = []

    speed_sep = par["CURRENT_LOOP_HZ"] / par["SPEED_LOOP_BW_HZ"]
    position_sep = par["SPEED_LOOP_BW_HZ"] / par["POSITION_LOOP_BW_HZ"]

    rows.append((f"current band {par['CURRENT_LOOP_HZ']:.0f} Hz is "
                 f"{speed_sep:.0f} times the speed band, wants "
                 f"{MIN_SEPARATION:.0f}", speed_sep >= MIN_SEPARATION))
    rows.append((f"speed band {par['SPEED_LOOP_BW_HZ']:.0f} Hz is "
                 f"{position_sep:.0f} times the position band, wants "
                 f"{MIN_SEPARATION:.0f}", position_sep >= MIN_SEPARATION))

    offset = abs(numbers["f_speed_crossover"] / par["SPEED_LOOP_BW_HZ"] - 1.0)
    rows.append((f"speed crossover {numbers['f_speed_crossover']:.1f} Hz is "
                 f"within 20 percent of {par['SPEED_LOOP_BW_HZ']:.0f} Hz",
                 offset <= 0.20))

    offset = abs(numbers["f_position_crossover"] / par["POSITION_LOOP_BW_HZ"]
                 - 1.0)
    rows.append((f"position crossover {numbers['f_position_crossover']:.1f} Hz"
                 f" is within 20 percent of "
                 f"{par['POSITION_LOOP_BW_HZ']:.0f} Hz", offset <= 0.20))

    for name, key in (("speed", "pm_speed"), ("position", "pm_position")):
        pm = numbers[key]
        rows.append((f"{name} phase margin {pm:.1f} deg is between "
                     f"{MIN_PHASE_MARGIN_DEG:.0f} and "
                     f"{MAX_PHASE_MARGIN_DEG:.0f}",
                     MIN_PHASE_MARGIN_DEG <= pm <= MAX_PHASE_MARGIN_DEG))

    return rows


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true",
                        help="exit 1 unless the design rules hold")
    args = parser.parse_args(argv)

    data = json.loads(SOURCE.read_text(encoding="utf-8"))
    par = {name: item["value"] for name, item in data["parameters"].items()}

    numbers = design(par)

    print(f"motor: {data['motor']}")
    print(f"from {SOURCE.relative_to(ROOT)}")
    print(f"R {par['PHASE_R_OHM']:.3f} ohm, L {par['PHASE_L_H'] * 1e6:.1f} uH, "
          f"Kt {par['KT_NM_PER_A']:.4f} N m/A, "
          f"J {par['INERTIA_KG_M2'] * 1e7:.1f} g cm^2, "
          f"b {par['VISCOUS_NM_S']:.2e} N m s")
    print(f"mechanical pole b/(2 pi J) {numbers['pole_hz']:.3f} Hz, "
          f"speed integrator zero at {par['SPEED_LOOP_BW_HZ'] / ZERO_RATIO:.1f} Hz")
    print()

    print(f"{'loop':<9}{'rate':>9}{'band':>9}{'kp':>12}{'ki':>16}")
    print(f"{'current':<9}{par['PWM_HZ']:>7.0f} Hz{par['CURRENT_LOOP_HZ']:>7.0f} Hz"
          f"{numbers['kp_current']:>10.3f} V/A"
          f"{numbers['ki_current']:>14.0f} V/(A s)")
    print(f"{'speed':<9}{numbers['tick_hz']:>7.0f} Hz"
          f"{par['SPEED_LOOP_BW_HZ']:>7.0f} Hz"
          f"{numbers['kp_speed']:>10.4f} A/(rad/s)"
          f"{numbers['ki_speed']:>14.4f} A/rad")
    print(f"{'position':<9}{'-':>9}{par['POSITION_LOOP_BW_HZ']:>7.0f} Hz"
          f"{numbers['kp_position']:>10.1f} (rad/s)/rad{'':>16}")
    print()

    print("predicted from the gains, an inner loop at its design band and a "
          "zero order hold:")
    print(f"  speed:    crossover {numbers['f_speed_crossover']:6.1f} Hz, "
          f"phase margin {numbers['pm_speed']:5.1f} deg")
    print(f"  position: crossover {numbers['f_position_crossover']:6.1f} Hz, "
          f"phase margin {numbers['pm_position']:5.1f} deg")
    print()

    rows = check(numbers, par)
    for text, ok in rows:
        print(f"  {'ok  ' if ok else 'FAIL'} {text}")

    if args.check and not all(ok for _, ok in rows):
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
