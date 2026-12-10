# bldc-drive

A field oriented drive for a small 24 V BLDC motor, written in C11. The firmware
talks to the hardware through one header, `firmware/hal.h`, and a simulator
implements the same header over a plant model. The loop that the tests exercise on
the laptop is the loop that will be flashed, which is why this repo can be
complete before any part arrives.

**Status: day 2 of 7. Software only. No board, no motor, no parts bought.**

## Results, as measured

From `./build/dev/bldc_tests` and `ctest --preset dev` on 2026-12-10, with
gcc 13.3.0 on the host, not on the target. Method, date and commit: see
[docs/results.md](docs/results.md).

| What | Value | Where it comes from |
| --- | --- | --- |
| Plant step | 0.1 us, average voltage or switching legs | `sim/hal_sim.c` |
| SVM linear limit at a 19.5 V bus | 11.2583 V, which is `vbus / sqrt(3)` | `svm_linear_limit_and_clip` |
| Voltage vector to duties and back | worst error 1.4e-06 V over 36 points | `svm_round_trip_volt_seconds` |
| Dead time, 500 ns at 20 kHz, 19.5 V | 0.195 V per phase, signed by current | `dead_time_volts_signed_by_current` |
| Phase a to b voltage with dead time | 1.950 V falls to 1.560 V | `dead_time_moves_line_voltage` |
| Ripple at a 2.419 A fundamental | 0.087 A peak to peak | `sampling_point_error_and_thd` |
| Current error at 2.419 A peak, centre sample | 0.0063 A RMS, edge sample 0.0065 A RMS | `sampling_point_error_and_thd` |
| Same, with 500 ns of dead time | 0.4215 A RMS, THD 2.68 percent | `sampling_point_error_and_thd` |
| Electrical time constant | 1000 us measured, L/R is 1000 us | `electrical_time_constant` |
| Test entries | 13 pass: 12 unit tests and the header check | `ctest --preset dev` |

Day 2 shows that the sampling instant is not the main error term here: at this
current the ripple is 0.087 A peak to peak, 3.6 percent of the fundamental, and
dead time is 67 times larger than the sampling difference. `docs/results.md` says
why the model cannot show the usual reason to sample at the centre.

## Architecture

```
                        firmware/  (C11, includes hal.h and the C standard only)
                        +--------------------------------------+
                        | svm: vector to duties, dead time      |  day 2
                        | current loop 20 kHz                   |  day 3
                        | speed loop 2 kHz                      |  day 4
                        | protection                            |  day 5
                        +------------------+-------------------+
                                           | hal.h
                    +----------------------+----------------------+
                    |                                             |
        +-----------v------------+                 +--------------v---------------+
        | target port (day 7)     |                 | sim/hal_sim.c                 |
        | STM32G431B timers, ADC  |                 | 0.1 us plant, switching legs, |
        +-------------------------+                 | dead time, ADC latch          |
                                                    +--------------+----------------+
                                                                   |
                                                        +----------v----------+
                                                        | tests/test_plant.c  |
                                                        | tests/test_svm.c    |
                                                        | tests/test_sampling |
                                                        | one ctest per test  |
                                                        +---------------------+
```

## How to run it

Needs cmake 3.20 or newer, a C11 compiler and python3. No other library.

```bash
python3 tools/gen_params.py
cmake --preset dev && cmake --build --preset dev -j && ctest --preset dev
cmake --preset asan && cmake --build --preset asan -j && ctest --preset asan
./build/dev/bldc_tests                                     # all tests, with numbers
./build/dev/bldc_tests sampling_point_error_and_thd         # one test
```

`params/motor.json` is the only place a motor number lives. `firmware/params.h` is
generated from it, and the `params_header_in_sync` test fails if the header is
stale. The firmware and the plant read the same header, so they cannot disagree
about a constant.

The firmware size job needs `arm-none-eabi-gcc` and `libnewlib-arm-none-eabi`,
which carries the target C headers. It builds for cortex-m4 at -O2 and adds up
the per-function `.text` sections. `firmware/svm.c` is 748 bytes of a 32768 byte
budget.

## Limits, stated on purpose

- The plant is a model. A model that agrees with a test written from the same
  equations is a regression guard, not a validation.
- No hardware was connected. There is no bring up log, and this file does not
  claim a flash, a spin or a measurement on a bench.
- Dead time is a voltage error per phase. There is no diode drop, no reverse
  recovery and no gate driver asymmetry in the model.
- The switching model has no switching noise, no gate driver delay and no ADC
  settling. So it cannot show why a real drive samples at the centre of the
  period, and it does not try.
- The duty grid is 0.2 percent, because the plant steps every 0.1 us inside a
  50 us period. The board resolves about 0.05 percent.
- The 5 A current limit in `params/motor.json` is not enforced. Protection is
  day 5, and the 2.419 A in the sampling test is under the limit by luck.
- Every motor number is `ASSUMED`. The datasheet replaces them before day 3, and
  `params/motor.json` says which value is which.
- One motor, one board, halls plus an encoder. No sensorless, no field weakening.

## What I would add next

Day 3: the 20 kHz current loop on the measured currents, three shunt
reconstruction, dead time compensation from `svm_dead_time_volts`, and the hall
angle with its offset. The motor datasheet is needed before that day, because
every number gains from being real.
