# bldc-drive

A field oriented drive for a small 24 V BLDC motor, written in C11. The firmware
will talk to the hardware through one header, `firmware/hal.h`, and a simulator
implements the same header over a plant model. The loop that the tests exercise on
the laptop is the loop that will be flashed, which is why this repo can be
complete before any part arrives.

**Status: day 1 of 7. Software only. No board, no motor, no parts bought.**

## Results, as measured

From `./build/dev/bldc_tests` and `ctest --preset dev` on 2026-12-09, with
gcc 13.3.0 on the host, not on the target. Method, date and commit: see
[docs/results.md](docs/results.md).

| What | Value | Where it comes from |
| --- | --- | --- |
| Plant step | 1 us, average voltage stage | `sim/hal_sim.c` |
| Phase current 200 us after a 5.2 V step | 2.694 A, R-L closed form 2.693 A | `duty_vector_drives_phase_current` |
| Electrical time constant | 1000 us measured at 1 us resolution, L/R is 1000 us | `electrical_time_constant` |
| Test entries | 6 pass: 5 unit tests and the parameter header check | `ctest --preset dev` |
| Bus the simulator reports | 19.5 V, from `params/motor.json` | `bus_voltage_from_params` |

The 5.2 V step comes from a 0.6 duty on phase a and 0.2 on b and c at a 19.5 V bus.

## Architecture

```
                        firmware/  (C11, includes hal.h and the C standard only)
                        +--------------------------------------+
                        | current loop 20 kHz   (day 3)         |
                        | speed loop 2 kHz      (day 4)         |
                        | protection            (day 5)         |
                        +------------------+-------------------+
                                           | hal.h
                    +----------------------+----------------------+
                    |                                             |
        +-----------v------------+                 +--------------v---------------+
        | target port (day 7)     |                 | sim/hal_sim.c                 |
        | STM32G431B timers, ADC  |                 | 1 us plant, average voltage   |
        +-------------------------+                 +--------------+----------------+
                                                                  |
                                                       +----------v----------+
                                                       | tests/test_main.c   |
                                                       | one ctest per test  |
                                                       +---------------------+
```

## How to run it

Needs cmake 3.20 or newer, a C11 compiler and python3. No other library.

```bash
python3 tools/gen_params.py
cmake --preset dev && cmake --build --preset dev -j && ctest --preset dev
cmake --preset asan && cmake --build --preset asan -j && ctest --preset asan
./build/dev/bldc_tests                          # all tests, with their numbers
./build/dev/bldc_tests electrical_time_constant # one test
```

`params/motor.json` is the only place a motor number lives. `firmware/params.h` is
generated from it, and the `params_header_in_sync` test fails if the header is
stale. The firmware and the plant read the same header, so they cannot disagree
about a constant.

The firmware size job in CI needs `arm-none-eabi-gcc`. It runs there, not here.

## Limits, stated on purpose

- The plant is a model. A model that agrees with a test written from the same
  equations is a regression guard, not a validation.
- No hardware was connected. There is no bring up log, and the README does not
  claim a flash, a spin or a measurement on a bench.
- The switching stage is an average voltage source. There is no dead time, no PWM
  ripple and no shunt sampling window yet. Day 2 and day 3 add them.
- The 5 A current limit in `params/motor.json` is not enforced. The plant runs to
  14.9 A because nothing reads the limit yet. Protection is day 5.
- Every motor number is `ASSUMED`. The datasheet replaces them before day 3, and
  `params/motor.json` says which value is which.
- The firmware size job finds no firmware C file on day 1 and reports 0 bytes of a
  32768 byte budget. It is in place for day 3 onward.
- One motor, one board, halls plus an encoder. No sensorless, no field weakening.

## What I would add next

Day 2: space vector modulation, dead time signed by phase current, and the ADC
trigger moved to the centre of the control window, with the current error measured
at the centre and at the edge.
