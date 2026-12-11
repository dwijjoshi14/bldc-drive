# bldc-drive

A field oriented drive for a small 24 V BLDC motor, written in C11. The firmware
talks to the hardware through one header, `firmware/hal.h`, and a simulator
implements the same header over a plant model. The loop that the tests exercise on
the laptop is the loop that will be flashed, which is why this repo can be
complete before any part arrives.

**Status: day 3 of 7. Software only. No board, no motor, no parts bought.**

## Results, as measured

From `./build/dev/bldc_tests` and `ctest --preset dev` on 2026-12-11, with
gcc 13.3.0 on the host, not on the target. Method, date and commit: see
[docs/results.md](docs/results.md).

| What | Value | Where it comes from |
| --- | --- | --- |
| Plant step | 0.1 us, average voltage or switching legs | `sim/hal_sim.c` |
| SVM linear limit at a 19.5 V bus | 11.2583 V, which is `vbus / sqrt(3)` | `svm_linear_limit_and_clip` |
| Dead time, 500 ns at 20 kHz, 19.5 V | 0.195 V per phase, signed by current | `dead_time_volts_signed_by_current` |
| Ripple at a 2.419 A fundamental | 0.087 A peak to peak | `sampling_point_error_and_thd` |
| Current loop gains at 1 kHz, 0.35 ohm, 350 uH | kp 2.199 V/A, ki 2199 V/(A s) | `current_loop_tracks_a_step` |
| 2 A q axis step at 1500 rpm | 0.0001 A rms of error, 0.0001 A worst | `current_loop_tracks_a_step` |
| 5 A asked on a 1.0 V bus | clamped at 0.5774 V, 1.514 A held, 0.0004 A after 5 ms | `current_loop_holds_the_voltage_limit` |
| Same 2 A run with 500 ns of dead time | 0.0271 A rms without compensation, 0.0043 A with | `dead_time_compensation_cuts_current_error` |
| Shunt fed loop, 1 A at 1500 rpm, switching plant | 800 of 800 periods complete, mean iq 1.0001 A | `loop_runs_on_reconstructed_shunts` |
| Three shunt duty ceiling, 1000 ns of 50000 ns | 0.9600, above that the frame is held | `shunt_window_limits_top_duty` |
| Hall angle quantisation | worst 30.00 deg, mean 15.00 deg | `hall_angle_quantised_to_a_sector` |
| Hall offset, 10 deg mounting error | mean 10.061 deg without, 0.061 deg with | `hall_offset_aligns_the_mean` |
| Test entries | 23 pass: 22 unit tests and the header check | `ctest --preset dev` |

Day 2 showed that the sampling instant is not the main error term here. Day 3
shows the closed loop: dead time costs 0.0271 A rms at 2 A when the loop cannot
see it, and the compensation takes that to 0.0043 A rms.

## Architecture

```
                        firmware/  (C11, includes hal.h and the C standard only)
                        +--------------------------------------+
                        | svm: vector to duties, dead time      |  day 2
                        | shunt: three low side shunts          |  day 3
                        | current loop, PI in the rotor frame   |  day 3
                        | hall: six states to a sector angle    |  day 3
                        | speed loop 2 kHz                      |  day 4
                        | protection                            |  day 5
                        +------------------+-------------------+
                                           | hal.h
                    +----------------------+----------------------+
                    |                                             |
        +-----------v------------+                 +--------------v---------------+
        | target port (day 7)     |                 | sim/hal_sim.c                 |
        | STM32G431B timers, ADC  |                 | 0.1 us plant, switching legs, |
        +-------------------------+                 | dead time, ADC latch, shunts, |
                                                    | halls, held shaft speed       |
                                                    +--------------+----------------+
                                                                   |
                                                        +----------v----------+
                                                        | tests/test_plant.c  |
                                                        | tests/test_svm.c    |
                                                        | tests/test_sampling |
                                                        | tests/test_loop.c   |
                                                        | tests/test_shunt.c  |
                                                        | tests/test_hall.c   |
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
./build/dev/bldc_tests current_loop_tracks_a_step           # one test
```

`params/motor.json` is the only place a motor number lives. `firmware/params.h` is
generated from it, and the `params_header_in_sync` test fails if the header is
stale. The firmware and the plant read the same header, so they cannot disagree
about a constant.

The firmware size job needs `arm-none-eabi-gcc` and `libnewlib-arm-none-eabi`,
which carries the target C headers. It builds for cortex-m4 at -O2 and adds up
the per-function `.text` sections. The four firmware files total 2656 bytes of a
32768 byte budget: `current_loop.c` 1020, `svm.c` 748, `shunt.c` 656, `hall.c`
232.

## Limits, stated on purpose

- The plant is a model. A model that agrees with a test written from the same
  equations is a regression guard, not a validation.
- No hardware was connected. There is no bring up log, and this file does not
  claim a flash, a spin or a measurement on a bench.
- Dead time is a voltage error per phase. There is no diode drop, no reverse
  recovery and no gate driver asymmetry in the model.
- The switching model has no switching noise, no gate driver delay and no ADC
  settling, and the shunts have no offset, no noise and no ringing. So it cannot
  show why a real drive samples at the centre of the period.
- The duty grid is 0.2 percent, because the plant steps every 0.1 us inside a
  50 us period. The board resolves about 0.05 percent.
- The current loop has no decoupling feedforward, and there is no speed loop yet,
  so the shaft speed in every test is held by the simulator.
- The three shunt method stops measuring above 0.96 duty at 1000 ns of settling
  time. The model holds the last frame there; a real drive has to plan the duty
  pattern around it.
- The halls give a 60 degree sector, so their angle is not good enough for the
  current loop. The loop uses the encoder; the halls are the sector check.
- The 5 A current limit in `params/motor.json` is not enforced. Protection is
  day 5.
- Every motor number is `ASSUMED`. The datasheet is still needed, and
  `params/motor.json` says which value is which.
- One motor, one board, halls plus an encoder. No sensorless, no field weakening.

## What I would add next

Day 4: a 2 kHz speed loop around the current loop, a position loop, and
`tools/tune.py` to take R, L and the inertia and print the gains with the
predicted bandwidth and phase margin.
