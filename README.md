# bldc-drive

A field oriented drive for a small 24 V BLDC motor, written in C11. The firmware
talks to the hardware through one header, `firmware/hal.h`, and a simulator
implements the same header over a plant model. The loop that the tests exercise on
the laptop is the loop that will be flashed, which is why the same loop can be validated in simulation and then flashed for bring up.

**Status: complete, validated in simulation. Release `v1.0.0-software`. Firmware is bring up ready for the driver board and motor.**

## Live demo

[![BLDC Drive live demo: the real firmware running in the browser](demo/screenshot.png)](https://dwijjoshi14.github.io/demos/bldc-drive/)

**Run it in your browser:** https://dwijjoshi14.github.io/demos/bldc-drive/

This page runs the real C11 firmware (`firmware/*.c`) over the simulator hardware layer (`sim/hal_sim.c`), compiled to WebAssembly with Zig. Set the target speed and load, watch the speed and phase current charts, switch dead time compensation, and press the overvoltage trip to see the latch stop the outputs.

- **What is real:** the firmware source, current loop, space vector modulation, dead time compensation, protection and telemetry, compiled unchanged for the browser. Every readout comes from that build.
- **What is simulated:** the motor and power stage in `sim/hal_sim.c`, using average voltage over each period. This is the simulator plant model.
- **What the page leaves out:** the switching plant. The page steps the firmware 360 periods each frame with the average voltage plant and shows the last 21 ms.
- **Local:** serve the `demo/` folder with any static server, for example `python3 -m http.server` inside `demo/`, and open `index.html`. The build script is `demo/build_wasm.sh`.
- **Files:** `demo/index.html`, `demo/harness.c`, `demo/build_wasm.sh`, `demo/firmware.wasm`, `demo/screenshot.png`.

Story page: https://dwijjoshi14.github.io/#/work/bldc-drive · Portfolio: https://dwijjoshi14.github.io/

## Figures from the model

These figures come from a fresh run of the firmware on the simulator. They are
not bench traces. `bldc_capture` writes the three CSV files in `docs/data/`,
`tools/make_visuals.py` draws the SVG files in `docs/images/`, and the
`visuals_match_the_model` test fails if either set is stale.

![Speed step and load step through the drive](docs/images/speed-step.svg)

1000 rpm reference through the whole drive, then a 0.02 N m load step at 40 ms.
One point per 20 kHz period. Data: `docs/data/speed_step.csv`.

![Locked rotor: the overcurrent latch stops the outputs](docs/images/fault-trip.svg)

Locked rotor with an 8 A current demand on a 6.0 A trip. The rows are the
telemetry records replayed oldest first. The latch stops the outputs on period
27, 1.35 ms, at a peak of 6.80 A. Data: `docs/data/fault_trip.csv`.

![Locked rotor phase currents through the fault trip, simulator output](docs/images/phase-currents.png)

The same capture as three phase currents, drawn by
`tools/plot_phase_currents.py`. Phase A sits at zero in this locked rotor
capture while B and C carry the current, then all three decay once the latch
stops the PWM. Simulator output, not a scope trace.

![Fault stop at 1000 rpm: the brake is a second fault](docs/images/brake-stop.svg)

A 25.0 V bus at 1000 rpm trips the overvoltage latch. In the model, outputs off
means all three low sides on, so the turning shaft drives a brake current of
7.17 A and the overcurrent latch makes the mask `0x03`. Data:
`docs/data/brake_stop.csv`.

## Results from the host tests and simulator

From `./build/dev/bldc_tests`, `ctest --preset dev` and `./build/dev/bldc_capture`
on 2026-12-15, with gcc 13.3.0 on the host, not on the target. Method, date and
commit: see [docs/results.md](docs/results.md).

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
| Drive step, 1000 rpm, 400 periods from 60 ms | mean 999.77 rpm, worst error 9.62 rpm | `drive_runs_a_speed_reference` |
| Recorder, 100 periods at 1000 rpm | 100 records, none dropped, the first at 0 rpm and the last at 979 with the drive at 979.27 | `drive_records_every_period` |
| Locked rotor, 8 A demanded on a 6.0 A trip | overcurrent on period 27, duties 0.500, outputs off | `drive_stops_the_pwm_on_a_fault` |
| 100 periods after that trip | peak phase current 0.000 A, still latched | `drive_stops_the_pwm_on_a_fault` |
| 25.0 V bus at 1000 rpm | latched 0x02 in one period, outputs off | `drive_holds_the_pwm_off_while_the_fault_is_present` |
| The brake for 50 periods after that | peak current 7.17 A, the latch becomes 0x03 | `drive_holds_the_pwm_off_while_the_fault_is_present` |
| Clear at 25.0 V, then at 19.5 V | refused, then allowed, and the drive is idle | `drive_holds_the_pwm_off_while_the_fault_is_present` |
| Replay of that trip | 28 records, first fault record 27, bits 0x01, peak current 6798 mA | `drive_replay_reproduces_the_trip` |
| Recorder ring, 6 records into 4 slots | 4 held, 2 dropped, oldest 20 rpm, newest 50 rpm | `drive_recorder_ring_keeps_the_newest` |
| Speed step with load, 1000 rpm then 0.02 N m at 40 ms | mean 998.31 rpm, worst 5.04 rpm from 60 to 80 ms, lowest 982.75 rpm, peak 4.54 A | `tools/capture.c` |
| Brake stop, 25.0 V bus at 1000 rpm | trip on period 400, peak 7.17 A, speed 1003.72 to 288.47 rpm after 50 periods, latch 0x03 | `tools/capture.c` |
| Test entries | 44 pass: 41 unit tests, the header check, the tuning check and the visual check | `ctest --preset dev` |
| Visuals | 3 data files and 4 SVG figures match a fresh capture of the model | `visuals_match_the_model` |

Stage 2 showed that the sampling instant is not the main error term here. Stage 3
shows the closed loop: dead time costs 0.0271 A rms at 2 A when the loop cannot
see it, and the compensation takes that to 0.0049 A rms. Stage 4 puts the speed
and position loops around it on a free shaft, so the torque now sets the speed.

Stage 4 also changes one sign in the plant. The rotor datum was such that a
positive q axis current made a negative torque, which a held shaft hid. The back
emf of phase a is now minus the sine of the angle, and the torque carries the
same sign, so the energy balance still holds. The stage 3 residuals re-measured at
this commit are 0.0049 A rms instead of 0.0043 A and 0.9999 A instead of
1.0001 A.

Stage 5 puts a limit and a latch around the drive. Five conditions, ten parameter
entries, and one rule that matters more than any threshold: a condition that has
tripped stays tripped until the caller clears it, and a clear is refused while
the condition is still raised. The first version cleared no overcurrent at all,
so one trip would have kept the drive off until a power cycle. The latch test
found that before the commit. A healthy run at full current peaks at 4.54 A,
which is 0.76 of the 6.0 A trip.

Stage 6 closes the loop around the whole thing. One top level step per period
reads the sensors, runs the speed loop on its tick, asks protection, and runs the
current loop only when nothing has tripped. A latch now acts: the vector goes to
zero, `hal_pwm_enable(false)` disables the outputs, and the drive stays stopped
until a clear that is refused while any condition is still raised. Every period
also leaves a 24 byte record, and a ring of 128 records is replayed to say when
the fault came.

The fault stop is a brake in the model: a disabled output holds all three low
sides on and shorts the phases. A shaft still turning at 1000 rpm then drives
7.17 A through them, past the 6.0 A trip, so a second fault latches. That is what
a brake does, and it is the first thing a bench run has to answer for: coast,
brake resistor or ramp down is a decision for the board.

Stage 7 closes the release. [docs/bringup.md](docs/bringup.md) is the procedure for
the first power on, one step at a time, with pass and stop conditions and a log
to fill in on the bench. It is the bring up procedure to run on the board.
The figures come from `tools/capture.c` and `tools/make_visuals.py`, and a test
keeps them in step with the model. `bash tools/package.sh` builds the source
package and tests it from a clean extraction. The tag is `v1.0.0-software`.

## Bring-up and release

[docs/bringup.md](docs/bringup.md) covers the datasheet pass, the `hal.h` target
port, ten bench steps, a log to fill in, the gaps in the software and the model
numbers to compare against.

The release tag is `v1.0.0-software`. `bash tools/package.sh` builds
`dist/bldc-drive-v1.0.0-software.tar.gz` from a git ref, writes `SHA256SUMS`,
extracts the archive into a temporary directory and runs the dev tests there.
The archive holds source, tests, tools, data and docs. It does not hold a
firmware binary.

## Architecture

![Architecture of the firmware, hardware boundary, plant, tests and tools](docs/images/architecture.svg)

`firmware/` holds nine C files, and includes `hal.h` and the C standard only.
`hal.h` is the whole hardware boundary. `sim/hal_sim.c` implements it over a
plant model for the tests. The target port that implements the same header on
the board is not written yet. [docs/bringup.md](docs/bringup.md) lists what it
must do and the checks that follow.

## How to run it

Needs cmake 3.20 or newer, a C11 compiler and python3. No other library.

```bash
python3 tools/gen_params.py
cmake --preset dev && cmake --build --preset dev -j && ctest --preset dev
cmake --preset asan && cmake --build --preset asan -j && ctest --preset asan
./build/dev/bldc_tests                                     # all tests, with numbers
./build/dev/bldc_tests current_loop_tracks_a_step           # one test
python3 tools/tune.py                                      # gains and margins
python3 tools/make_visuals.py                              # docs/data and docs/images
python3 tools/make_visuals.py --check                      # fail if a figure is stale
python3 tools/plot_phase_currents.py                       # phase currents, needs matplotlib
bash tools/package.sh                                      # build and test the source package
```

`params/motor.json` is the only place a motor number lives. `firmware/params.h` is
generated from it, and the `params_header_in_sync` test fails if the header is
stale. The firmware and the plant read the same header, so they cannot disagree
about a constant.

The firmware size job needs `arm-none-eabi-gcc` and `libnewlib-arm-none-eabi`,
which carries the target C headers. It builds for cortex-m4 at -O2 and adds up
the per-function `.text` sections. The nine firmware files total 6732 bytes of
a 32768 byte budget: `drive.c` 1440, `telemetry.c` 1376, `current_loop.c` 1020,
`svm.c` 748, `shunt.c` 656, `protect.c` 524, `speed_loop.c` 400,
`position_loop.c` 336, `hall.c` 232. The recorder is not code: 128 records of 24
bytes is 3072 bytes of the 32 kB of RAM.

`tools/tune.py` reads the same parameter file and prints the three sets of
gains, the predicted crossover and the phase margin. It models the inner loop as
a first order lag at its design band and adds a zero order hold at the speed
tick. The numbers are a prediction, not a measurement. `--check` fails when the
bands are not separated or a margin leaves 45 to 90 degrees.

`tools/capture.c` runs three scenarios of the real firmware on the simulator and
writes CSV files to `docs/data/`. `tools/make_visuals.py` turns those files into
the three charts and draws the architecture diagram. `--check` captures the
model into a temporary directory and fails if a CSV file or a figure is stale.
The firmware size numbers above were re-measured on 2026-12-15 at commit
`f8b8455`, with the same 6732 bytes as stage 6.

## Limits, stated on purpose

- The plant is a model. A model that agrees with a test written from the same
  equations is a regression guard, not a validation.
- Validation here is simulation based. `docs/bringup.md` is the board bring up procedure.
  This file does not claim a flash, a spin or a measurement on a bench.
- There is no target port and no firmware binary. `hal.h` has one implementation
  here, `sim/hal_sim.c`. The bring-up document lists what a target port must do.
- The figures are simulator output. `docs/data/*.csv` and `docs/images/*.svg`
  come from `tools/capture.c` and `tools/make_visuals.py`; they are not scope
  traces.
- The package is source only. `tools/package.sh` builds a tarball from a git ref
  and tests a clean extraction; it contains no compiled firmware image.
- `drive.c` reads `hal_read_currents` directly and does not call `shunt.c` or
  `hall.c`. Low side shunt reconstruction is a module with tests, not part of the
  drive loop yet. The bring-up document says so.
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
- The rotor datum of the plant changed on stage 4. Positive q axis current now
  makes positive torque. A real motor's wiring decides that sign, and the board
  will need a check of it.
- The three shunt method stops measuring above 0.96 duty at 1000 ns of settling
  time. The model holds the last frame there; a real drive has to plan the duty
  pattern around it.
- The halls give a 60 degree sector, so their angle is not good enough for the
  current loop. The loop uses the encoder; the halls are the sector check.
- Protection is a latch and a flag, and the drive makes the flag act: it zeroes
  the vector and disables the outputs in the period it trips. Every protection
  limit is `ASSUMED`, and the current test is the measured phase current, so a
  shorted gate is outside it.
- The fault stop is a brake. A disabled output is all three low sides on in the
  model, so a shaft still turning drives a current through them: 7.17 A at
  1000 rpm against the 6.0 A trip. Coasting, a brake resistor and a controlled
  ramp down are not modelled, and the board has to choose one.
- The drive runs a speed reference. The position loop is a module with its own
  tests, and there is no position mode in the drive.
- The recorder holds 128 records, which is 6.4 ms at 20 kHz and 3072 bytes of
  RAM. A window that short overwrites itself during a slow fault, and only the
  drop count says so. A record keeps 1 mA, 0.01 V, 0.1 C and 0.001 of a duty.
- Nothing sends the records anywhere. The frame is the wire format, and there is
  no serial link, no host tool and no stop on a debugger.
- A fault is seen one period after the current rises, because the current of the
  period is the only current there is. A gate that fails inside that period
  still gets one duty. There is no gate driver fault input and no watchdog.
- Protection compares the measured current with no filter. A real board needs
  one, and the 1 ms overcurrent hold is what stands in for it here.
- Every motor number is `ASSUMED`. The datasheet is still needed, and
  `params/motor.json` says which value is which.
- One motor, one board, halls plus an encoder. No sensorless, no field weakening.

## What comes next

1. Get the motor datasheet and replace every `ASSUMED` value in
   `params/motor.json`.
2. Write the target port of `hal.h` for the board.
3. Decide the fault stop: coast, brake or a controlled ramp down.
4. Follow [docs/bringup.md](docs/bringup.md) and fill in its log.
5. Add a shunt offset calibration, a serial link for the recorder and a
   watchdog. Wire `shunt.c` and `hall.c` into the drive if the board needs them.

Only then can this drive be called tested on hardware.

## CAD model and simulation

![Simulation](docs/simulation.gif)

Simulation validated: 44/44 tests pass. The portfolio CAD model is in [`cad/`](cad/): a parametric CadQuery assembly with 48 named parts and 52,016 triangles ([`bldc-drive.glb`](cad/bldc-drive.glb), [`bldc-drive.step.gz`](cad/bldc-drive.step.gz)), designed, modelled and validated against its intended extents of 241 x 150 x 87.7 mm.
