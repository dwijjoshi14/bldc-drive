# Plan

Seven days for this repo. Each day ends in a commit that builds and a green CI
run. The one exception is the stage 1 checkpoint commit that adds the test harness
before the plant exists: that run is red on purpose, and
[docs/results.md](results.md) records both runs.

| Day | Work | State |
| --- | --- | --- |
| 1 | skeleton, hal contract, parameter file, plant, first red test | done |
| 2 | space vector modulation, dead time, sampling instant | done |
| 3 | current loop, three shunt reconstruction, hall angle | done |
| 4 | speed and position loops, `tools/tune.py` | done |
| 5 | protection: overcurrent, overvoltage, undervoltage, overtemperature, stall | done |
| 6 | drive loop and fault stop, telemetry, recorder, replay | done |
| 7 | bring up document, results, package, tag `v1.0.0-software` | done |

## Stage 7, what this stage does

- `docs/bringup.md` is the procedure for the first power on. Step 0 replaces
  every `ASSUMED` value from the datasheet. The target port table names the ten
  `hal.h` calls. Ten bench steps each have a pass and a stop condition,
  followed by a log to fill in, the known gaps and model numbers to compare
  against.
- `tools/capture.c` runs three scenarios of the real firmware on the simulator:
  a 1000 rpm speed step with a 0.02 N m load at 40 ms, a locked rotor overcurrent
  trip, and an overvoltage trip at 1000 rpm that shows the brake current. It
  writes `docs/data/speed_step.csv`, `fault_trip.csv` and `brake_stop.csv`.
- `tools/make_visuals.py` turns the CSV files into `docs/images/speed-step.svg`,
  `fault-trip.svg` and `brake-stop.svg`, and draws the architecture diagram
  `docs/images/architecture.svg`. Every figure says it is simulator output.
- One new test, `visuals_match_the_model`, captures the model into a temporary
  directory and fails if a CSV file or a figure is stale. The suite has 44
  entries.
- `tools/package.sh` builds `dist/bldc-drive-v1.0.0-software.tar.gz` from a git
  ref with a fixed file order and `gzip -n`, writes `dist/SHA256SUMS`, extracts
  the archive into a temporary directory and runs the dev tests there.
- Release `v1.0.0-software` is tagged on the finished tree. The GitHub release
  holds the notes and the source package.

## Cut or assumed at stage 7

- No target port and no firmware binary. `hal.h` has one implementation, the
  simulator. The bring-up document names the mapping and the checks; writing
  the port needs the board.
- The bring up document is ready to run at board bring up, with the log ready to fill in.
- Every motor value and all ten protection thresholds are still `ASSUMED`.
- The figures are simulator output. They show the firmware on the model, not
  the motor on the bench.
- The package is source only. It contains no compiled firmware.
- The tag ends in `software` on purpose. It is not a hardware release.
- No serial link and no host tool send the telemetry. The recorder stays in RAM;
  a bench run needs a way to read it.
- `drive.c` does not call `shunt.c` or `hall.c`; it reads `hal_read_currents`
  and `hal_read_angle` directly.

## Stage 6, what this stage does

- `firmware/drive.c` is the top level, one step per PWM period. It reads the
  currents and the angle, runs the speed loop on its tick, asks protection, and
  runs the current loop only when nothing has tripped. It is the only firmware
  file that switches the outputs.
- A fault stops the drive: the vector goes to zero, `hal_pwm_enable(false)`
  disables the outputs, and the mode becomes `DRIVE_FAULT`. The current loop does
  not run in that period, so the last duty is the one from the period before.
- `firmware/hal.h` gains `hal_pwm_enable`. The simulator holds all three legs low
  when the outputs are disabled, which is the brake, and a turning shaft drives a
  current through the low sides.
- The drive never clears its own latch. `drive_clear` stops the outputs, samples
  the conditions and clears only when none is raised; it leaves the drive idle.
  `drive_start` is the only way back, and it samples first, so a bus that is
  still high refuses the start.
- `firmware/telemetry.c` is a 24 byte record of integers, a ring buffer over
  storage the caller owns, and a replay that walks the window oldest first and
  reports the first and last record with a fault bit, the bits, and the peak
  current and speed.
- One new parameter, `TELEMETRY_RECORDS` 128, through `params/motor.json`. That is
  6.4 ms of records and 3072 bytes of RAM.
- Six new tests, and three red proofs: the drive ignoring the latch, the recorder
  reading its oldest record from the wrong slot, and the replay ignoring the
  fault bits.

## Cut or assumed at stage 6

- No position mode. The drive runs a speed reference, and the position loop stays
  a module with its own tests.
- The brake is a model choice. A real port chooses between coast and brake, and
  the brake current here passes the 6.0 A trip at 1000 rpm.
- The recorder is 128 records, 6.4 ms. A slow fault overwrites the start of its
  own window, and the drop count is the only sign.
- The records are integers, so 1 mA, 0.01 V, 0.1 C and 0.001 of a duty. Nothing
  sends them: there is no serial link, no host tool and no stop on a debugger.
- The fault reaction is one period late, and there is no gate driver fault input,
  no desaturation and no watchdog.
- Protection sees the measured current with no filter. A real board needs one,
  and the 1 ms overcurrent hold is what stands in for it here.

## Stage 5, what this stage does

- `firmware/protect.c` checks five conditions once per PWM period: the largest
  phase current, the DC bus high, the DC bus low, the board temperature and a
  stall. Each one is a comparison against a limit from `params/motor.json`.
- Overvoltage, undervoltage and overtemperature have a trip value and a clear
  value. A condition that has been raised stays raised until the measurement
  passes the clear value, so a bus that sits on the edge of a trip does not
  start and stop the drive.
- Overcurrent holds for `PROTECT_OVERCURRENT_MS`, 1 ms, which is 20 periods at
  20 kHz. One noisy sample does not stop the drive, and a real overcurrent does
  within a millisecond.
- Stall needs both parts: the speed loop asks for the current limit, and the
  speed stays under `PROTECT_STALL_RPM` for `PROTECT_STALL_MS`. Full current
  while the shaft turns is an acceleration, and standstill with no demand is
  idle. Neither trips.
- The latch is a mask of five bits. A condition that has tripped stays in the
  mask after the measurement returns to normal, until `protect_clear` or
  `protect_reset`. `protect_clear` refuses while a condition is still raised:
  clearing a latch does not make the drive safe. `protect_reset` is the power on
  path.
- Ten new parameters in `params/motor.json`: the five limits, the four clear
  values that go with them, and two times.
- Seven new tests, including one that runs the stage 4 cascade with protection on
  every period and checks that a healthy run stays quiet.
- Three red proofs: no latch, a stall trip on the first period, and no
  undervoltage hysteresis.

## Cut or assumed at stage 5

- `protect_tripped` was a flag on stage 5. No code stopped the PWM, because the
  top level drive loop arrived on stage 6.
- Every threshold is `ASSUMED`. The 6 A trip is one amp above the 5 A current
  limit, the bus values sit under the 40 V of the FETs, the 90 C is under the
  125 C rating, and the 50 rpm is a twentieth of the top speed. A datasheet
  changes all of them.
- Overcurrent is the measured phase current, so a shorted gate, a desaturation
  event and an open phase are outside this test. No gate driver fault input is
  modelled.
- The model holds the NTC at 25 C. The trip and clear values are tested by hand,
  and the thermal time constant of a real board is not modelled at all.
- The stall test trusts the caller's full current flag. There is no separate
  check that the current really reached the limit.
- The overcurrent time of 1 ms is a compromise: long enough to reject a noise
  spike, short enough to act. A hard short can pass the 6 A trip many times over
  inside that millisecond, and this model cannot say whether the switches live.

## Stage 4, what this stage does

- `firmware/speed_loop.c` is a PI controller around the current loop, one step
  per 2 kHz tick, so one step per ten 20 kHz periods. The gain comes from the
  mechanical plant: `kp = J * wc / Kt`, with `wc` at 100 Hz, a tenth of the
  current loop band. The integrator zero sits at a fifth of that band, so
  `ki = kp * wc / 5`.
- The zero does not cancel the viscous pole `b / J`. That pole is 0.133 Hz here,
  and `b` is an assumed number. Cancelling it puts the integral time at
  `J / b`, over a second, and a 0.02 N m load step then leaves 17 rpm of error
  100 ms later. The measurement is in `docs/results.md`.
- The q axis demand is clamped to `CURRENT_LIMIT_A`, and the integrator holds
  while the clamp is active, so a long acceleration does not wind it up.
- `speed_from_angle` makes the speed from two angle reads, one tick apart, with
  the difference wrapped to plus or minus pi, so the pass through 2 pi does not
  show up as a speed spike.
- `firmware/position_loop.c` is proportional: a mechanical speed demand of `kp`
  times the angle error, with `kp = 2 pi f` at 20 Hz and the speed demand clamped
  to `SPEED_MAX_RPM`. The drive has one encoder angle and no index, so the known
  position is modulo one electrical turn and the loop takes the short way round
  inside that window.
- `tools/tune.py` reads `params/motor.json` and prints the three sets of gains,
  the crossover and the phase margin of the speed and position loops. It models
  the inner loop as a first order lag at its design band and adds a zero order
  hold at the speed tick. `--check` makes the design rules a test.
- Four new parameters, `SPEED_LOOP_HZ`, `SPEED_LOOP_BW_HZ`, `SPEED_MAX_RPM` and
  `POSITION_LOOP_BW_HZ`, all through `params/motor.json`.
- Six new tests, and three red proofs: the cancelling gains, no anti-windup, and
  no wrap in the position error.
- The plant changes one sign. The Park transform puts a positive q axis current
  90 degrees ahead of the phase a sine, so the back emf of phase a is minus the
  sine of the angle, and the torque carries the same sign. With the old datum a
  positive q axis current made a negative torque, which the held shaft hid. The
  electrical power into the back emf still equals the mechanical power out.

## Cut or assumed at stage 4

- The speed is a raw difference of two angle reads, with no filter. On a real
  encoder the quantisation is the limit, and a filter costs phase.
- The position loop holds a position modulo one electrical turn. There is no
  multi turn counter, no index pulse and no homing.
- The position loop is proportional only. The speed loop inside removes the
  steady error, and an integrator here would fight the wrap.
- `SPEED_MAX_RPM`, the 100 Hz speed band and the 20 Hz position band are
  `ASSUMED`. The predicted margins come from the same design equations that
  produce the gains, so they are a consistency check against the model.
- No torque feedforward. A load step is rejected by the speed integrator, which
  is fast enough in the model and untested on a real shaft.

## Stage 3, what this stage does

- `firmware/current_loop.c` is a PI controller in the rotor frame, one step per
  PWM period, so 20 kHz. The gains come from the electrical pole: `kp = L * wc`
  and `ki = R * wc`, with `wc` at 1 kHz. The closed loop is first order at that
  band, so the current settles in about a millisecond.
- The modulator can make at most `vbus / sqrt(3)`. The loop clamps the vector
  there and stops the integrator while the clamp is active, and it holds the
  integrator inside the limit. A demand the bus cannot meet gives a clamped
  voltage and a fast recovery, not a wound up integrator.
- Dead time compensation uses the stage 2 function with the opposite sign: the
  inverter loses `svm_dead_time_volts`, so the loop asks for that much more of
  the measured current.
- `firmware/shunt.c` rebuilds the phase currents from the three low side shunts.
  A leg whose duty is above `1 - 2 * min_on * pwm_hz` has too short a window at
  the edge of the period, so it is skipped and the third current comes from the
  sum. With fewer than two good legs the frame holds the last good values and
  reports `complete` false.
- `firmware/hall.c` turns the six hall states into a sector angle. The angle is
  the middle of a 60 degree sector, so the error is up to 30 degrees and 15
  degrees on average. One offset takes out the mean mounting error, not that
  quantisation, which is why the current loop uses the encoder angle.
- `firmware/hal.h` gains two reads: the three shunt currents, latched at the
  start of the period, and the hall state. The simulator holds the shaft at a
  fixed speed, as a dynamometer would, so the back emf is present without a
  speed loop.
- Ten new tests, plus two red proofs: remove the compensation, or remove the
  third phase rebuild, and the stage 3 measurements fail.

## Cut or assumed at stage 3

- The shunt model has no amplifier offset, no noise and no ringing. A real board
  needs an offset calibration at zero current, which this repo does not have.
- The loop has no decoupling feedforward. The integrator supplies the cross
  coupling and the back emf, so a fast speed change leans on it.
- The hall table is one order of the six states, marked `ASSUMED`. Another motor
  or another wiring changes it.
- The dead time compensation uses the current of the sample, so a current that
  crosses zero inside the period gets the wrong sign for part of it. The
  residual in the measurement is mostly that.
- The duty grid is still 0.2 percent, and the 1500 rpm shaft speed is set by the
  test, not by a speed loop.

## Stage 2, what this stage does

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
  the stage 2 measurements fail.
- The size job compiles firmware source for the first time, and that showed two
  faults from stage 1. The workflow installed the ARM compiler without the target
  C headers, and the script read a `.text` section that `-ffunction-sections`
  never makes. Both are fixed, and `firmware/svm.c` measures 748 bytes.

## Cut or assumed at stage 2

- The plant step went from 1 us to 0.1 us, so a period can hold switching
  detail. A 50 us period then has a 0.2 percent duty grid. The board does better.
- Dead time is a voltage error, not a diode model. No forward drop, no reverse
  recovery, no asymmetry between the high and the low side.
- THD stops at harmonic 40, because one cycle holds 200 samples. The 20 kHz
  ripple is outside the band, so THD cannot see it.
- No current loop yet, so no number for dead time compensation. That is stage 3.

## Stage 1, what this stage does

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

## Cut or assumed at stage 1

- Every motor value is `ASSUMED` until a datasheet arrives. Stage 2 uses these
  numbers, so the datasheet is needed before stage 3.
- The plant has no switching detail. Average voltage only, by design.
- No protection, no telemetry, no modulation. Days 2 to 6.
- The firmware size job measures object code only and finds no firmware C file
  yet, so it reports 0 bytes. It becomes meaningful when firmware source lands.
