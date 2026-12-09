# Plan

Seven days for this repo. Each day ends in a commit that builds and a green CI
run. The one exception is the day 1 checkpoint commit that adds the test harness
before the plant exists: that run is red on purpose, and
[docs/results.md](results.md) records both runs.

| Day | Work | State |
| --- | --- | --- |
| 1 | skeleton, hal contract, parameter file, plant, first red test | done |
| 2 | space vector modulation, dead time, sampling instant | not started |
| 3 | current loop, three shunt reconstruction, hall angle | not started |
| 4 | speed and position loops, `tools/tune.py` | not started |
| 5 | protection: overcurrent, overvoltage, undervoltage, overtemperature, stall | not started |
| 6 | telemetry, recorder, replay | not started |
| 7 | bring up document, results, package, tag `v1.0.0-software` | not started |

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
