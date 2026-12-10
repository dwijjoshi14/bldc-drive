# Plan

Seven days for this repo. Each day ends in a commit that builds and a green CI
run. The one exception is the day 1 checkpoint commit that adds the test harness
before the plant exists: that run is red on purpose, and
[docs/results.md](results.md) records both runs.

| Day | Work | State |
| --- | --- | --- |
| 1 | skeleton, hal contract, parameter file, plant, first red test | done |
| 2 | space vector modulation, dead time, sampling instant | done |
| 3 | current loop, three shunt reconstruction, hall angle | not started |
| 4 | speed and position loops, `tools/tune.py` | not started |
| 5 | protection: overcurrent, overvoltage, undervoltage, overtemperature, stall | not started |
| 6 | telemetry, recorder, replay | not started |
| 7 | bring up document, results, package, tag `v1.0.0-software` | not started |

## Day 2, what this day does

- `firmware/svm.c` turns a voltage vector into three duties, with the min-max
  offset that lifts the linear limit to `vbus / sqrt(3)`, and turns the duties
  back into volt-seconds. Past the limit the vector is scaled down and a flag is
  set, so a caller cannot ask for more than the bus can make.
- The plant can switch its legs. Each leg is on for `duty * T`, centred on the
  middle of the period, and the phase voltage is the leg state minus the mean of
  the three. Without that there is no ripple to sample.
- Dead time is one function, `svm_dead_time_volts`. The plant uses it today and
  the compensation in the current loop uses it next. It is signed by the phase
  current and its common part is removed, because the floating neutral takes
  that part and only the line to line error reaches the phases.
- The ADC latch sits at the centre or at the edge of the period.
  `hal_read_currents` returns the latched value when a latch is set, so the
  firmware cannot tell the difference between the board and the model.
- Seven new tests, plus a red proof: remove dead time, or remove the latch, and
  the day 2 measurements fail.
- The size job compiles firmware source for the first time, and that showed two
  faults from day 1. The workflow installed the ARM compiler without the target
  C headers, and the script read a `.text` section that `-ffunction-sections`
  never makes. Both are fixed, and `firmware/svm.c` measures 748 bytes.

## Cut or assumed on day 2

- The plant step went from 1 us to 0.1 us, so a period can hold switching
  detail. A 50 us period then has a 0.2 percent duty grid. The board does better.
- Dead time is a voltage error, not a diode model. No forward drop, no reverse
  recovery, no asymmetry between the high and the low side.
- THD stops at harmonic 40, because one cycle holds 200 samples. The 20 kHz
  ripple is outside the band, so THD cannot see it.
- No current loop yet, so no number for dead time compensation. That is day 3.

## Day 1, what this day does

- `firmware/hal.h` is the whole hardware boundary: PWM duty, phase currents, bus
  voltage, electrical angle, board temperature, millisecond tick.
- `params/motor.json` holds every number with its unit and its source.
  `tools/gen_params.py` writes `firmware/params.h` from it, and a test fails if
  the header is stale.
- `sim/hal_sim.c` implements `hal.h` over a plant: average voltage on each phase,
  R and L per phase, back emf from speed, torque from power balance, 1 us steps.
  `sim/hal_sim.h` adds the test-only controls: reset, advance, lock the rotor, set
  a load.
- CMake presets `dev` and `asan`, ctest with one entry per test, and two CI jobs:
  build and test on both presets, and a firmware size budget.
- One test fails on purpose before the plant is written. The stub plant returns
  zero current, so `duty_vector_drives_phase_current` and
  `electrical_time_constant` fail. The plant makes them pass.

## Cut or assumed on day 1

- Every motor value is `ASSUMED` until a datasheet arrives. Day 2 uses these
  numbers, so the datasheet is needed before day 3.
- The plant has no switching detail. Average voltage only, by design.
- No protection, no telemetry, no modulation. Days 2 to 6.
- The firmware size job measures object code only and finds no firmware C file
  yet, so it reports 0 bytes. It becomes meaningful when firmware source lands.
