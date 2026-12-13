# bldc-drive

A field oriented drive for a small 24 V BLDC motor, written in C11. The firmware
talks to the hardware through one header, `firmware/hal.h`, and a simulator
implements the same header over a plant model. The loop that the tests exercise on
the laptop is the loop that will be flashed, which is why this repo can be
complete before any part arrives.

**Status: day 5 of 7. Software only. No board, no motor, no parts bought.**

## Results, as measured

From `./build/dev/bldc_tests` and `ctest --preset dev` on 2026-12-13, with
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
| Same 2 A run with 500 ns of dead time | 0.0271 A rms without compensation, 0.0049 A with | `dead_time_compensation_cuts_current_error` |
| Shunt fed loop, 1 A at 1500 rpm, switching plant | 800 of 800 periods complete, mean iq 0.9999 A | `loop_runs_on_reconstructed_shunts` |
| Three shunt duty ceiling, 1000 ns of 50000 ns | 0.9600, above that the frame is held | `shunt_window_limits_top_duty` |
| Hall angle quantisation | worst 30.00 deg, mean 15.00 deg | `hall_angle_quantised_to_a_sector` |
| Hall offset, 10 deg mounting error | mean 10.061 deg without, 0.061 deg with | `hall_offset_aligns_the_mean` |
| Speed loop gains at 100 Hz, 120 g cm^2, 0.043 N m/A | kp 0.1753 A/(rad/s), ki 22.03 A/rad | `speed_loop_tracks_a_step` |
| 1000 rpm step on a free shaft | mean 999.13 rpm, worst 4.56 rpm, peak 1031.55 rpm | `speed_loop_tracks_a_step` |
| 0.02 N m load step at 1000 rpm | 0.465 A needed, mean 998.88 rpm, worst 5.04 rpm | `speed_loop_rejects_a_load` |
| 20 A asked on a 5 A limit | 5.0000 A held, integrator 0.0000 A, then -3.5069 A | `speed_loop_holds_the_current_limit` |
| Position move, 0.60 rad electrical | final error 0.0001 rad mechanical, peak 0.6003 rad | `position_loop_holds_an_angle` |
| Position error across the wrap | -0.0708 rad mechanical, not 1.5 | `position_takes_the_short_way_round` |
| Tune tool, speed and position loops | crossover 101.0 and 19.6 Hz, margin 64.0 and 77.1 deg | `python3 tools/tune.py` |
| Overcurrent, 7 A peak on a 6.0 A limit | latched on period 20, which is 1.0 ms, not at 19 | `protect_trips_on_overcurrent` |
| Overvoltage, 24.0 V trip and 22.8 V clear | 25.0 V trips, 23.0 V holds it, 22.5 V clears | `protect_trips_on_overvoltage` |
| Undervoltage, 16.0 V trip and 17.5 V clear | 15.0 V trips, 17.0 V holds it, 18.0 V clears | `protect_trips_on_undervoltage` |
| Overtemperature, 90 C trip and 75 C clear | 95 C trips, 80 C holds it, 70 C clears | `protect_trips_on_overtemperature` |
| Stall, 10 rpm at full current demand | latched after 200 ms, not at 199 ms | `protect_trips_on_stall` |
| Latch, 1000 ms at 0 A after a trip | latched 0x01, present 0x00, clear refused at 25.0 V | `protect_latch_holds_until_clear` |
| 1000 rpm step then 0.02 N m of load, protection on each period | peak phase current 4.54 A of 6.0, no trip | `protect_holds_a_normal_run` |
| Test entries | 37 pass: 35 unit tests, the header check and the tuning check | `ctest --preset dev` |

Day 2 showed that the sampling instant is not the main error term here. Day 3
shows the closed loop: dead time costs 0.0271 A rms at 2 A when the loop cannot
see it, and the compensation takes that to 0.0049 A rms. Day 4 puts the speed
and position loops around it on a free shaft, so the torque now sets the speed.

Day 4 also changes one sign in the plant. The rotor datum was such that a
positive q axis current made a negative torque, which a held shaft hid. The back
emf of phase a is now minus the sine of the angle, and the torque carries the
same sign, so the energy balance still holds. The day 3 residuals re-measured at
this commit are 0.0049 A rms instead of 0.0043 A and 0.9999 A instead of
1.0001 A.

Day 5 puts a limit and a latch around the drive. Five conditions, ten parameter
entries, and one rule that matters more than any threshold: a condition that has
tripped stays tripped until the caller clears it, and a clear is refused while
the condition is still raised. The first version cleared no overcurrent at all,
so one trip would have kept the drive off until a power cycle. The latch test
found that before the commit. A healthy run at full current peaks at 4.54 A,
which is 0.76 of the 6.0 A trip.

## Architecture

```
                        firmware/  (C11, includes hal.h and the C standard only)
                        +--------------------------------------+
                        | svm: vector to duties, dead time      |  day 2
                        | shunt: three low side shunts          |  day 3
                        | current loop, PI in the rotor frame   |  day 3
                        | hall: six states to a sector angle    |  day 3
                        | speed loop 2 kHz, PI on the q axis    |  day 4
                        | position loop, P on the angle         |  day 4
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
                                                        | tests/test_speed.c  |
                                                        | tests/test_position |
                                                        | tests/test_protect  |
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
python3 tools/tune.py                                      # gains and margins
```

`params/motor.json` is the only place a motor number lives. `firmware/params.h` is
generated from it, and the `params_header_in_sync` test fails if the header is
stale. The firmware and the plant read the same header, so they cannot disagree
about a constant.

The firmware size job needs `arm-none-eabi-gcc` and `libnewlib-arm-none-eabi`,
which carries the target C headers. It builds for cortex-m4 at -O2 and adds up
the per-function `.text` sections. The seven firmware files total 3916 bytes of
a 32768 byte budget: `current_loop.c` 1020, `svm.c` 748, `shunt.c` 656,
`protect.c` 524, `speed_loop.c` 400, `position_loop.c` 336, `hall.c` 232.

`tools/tune.py` reads the same parameter file and prints the three sets of
gains, the predicted crossover and the phase margin. It models the inner loop as
a first order lag at its design band and adds a zero order hold at the speed
tick. The numbers are a prediction, not a measurement. `--check` fails when the
bands are not separated or a margin leaves 45 to 90 degrees.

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
- The current loop has no decoupling feedforward. The speed loop is the only
  outer loop, so a fast speed change leans on the current integrator.
- The speed comes from two angle reads, one speed tick apart, with no filter. A
  real encoder is quantised and noisy, and its speed signal will need one.
- The position is known modulo one electrical turn: there is one encoder angle
  and no index, so the position loop holds a position inside a quarter of a
  mechanical turn on this motor. A multi turn position needs a counter.
- The speed loop zero sits at a fifth of its band by design, and that ratio is a
  choice. The cancelling design, `ki = b wc / Kt`, left 17 rpm of error 100 ms
  after a 0.02 N m load step, because the tail decayed with `J / b`.
- The rotor datum of the plant changed on day 4. Positive q axis current now
  makes positive torque. A real motor's wiring decides that sign, and the board
  will need a check of it.
- The three shunt method stops measuring above 0.96 duty at 1000 ns of settling
  time. The model holds the last frame there; a real drive has to plan the duty
  pattern around it.
- The halls give a 60 degree sector, so their angle is not good enough for the
  current loop. The loop uses the encoder; the halls are the sector check.
- Protection is a latch and a flag. Nothing switches the PWM off yet, because
  there is no top level drive loop; that loop is day 6. Every protection limit
  is `ASSUMED`, and the current test is the measured phase current, so a shorted
  gate is outside it.
- Every motor number is `ASSUMED`. The datasheet is still needed, and
  `params/motor.json` says which value is which.
- One motor, one board, halls plus an encoder. No sensorless, no field weakening.

## What I would add next

Day 6: a top level drive loop that reads the fault latch and stops the PWM, plus
telemetry, a recorder and replay.
