# Results

Every number here comes from a command in this repo. Each block records the date,
the commit, and what the block does **not** show.

Host: Ubuntu 24.04 on a cloud machine, gcc 13.3.0, cmake 3.30.5, python 3.12.3.
Not the target board. Nothing here is a measurement on hardware.

## 2026-12-09, commit 35c96da, stage 1

Command:

```
cmake --preset dev && cmake --build --preset dev -j && ctest --preset dev
```

Result: 6 of 6 entries pass, on the `dev` preset and on the `asan` preset. Five
are unit tests, one is the parameter header check.

| Check | Measured | Expected | Note |
| --- | --- | --- | --- |
| Plant step | 1 us | - | forward Euler; L/R is 1000 us, so the step is 1/1000 of the pole |
| Phase a current, 200 us after a 5.2 V step, rotor held | 2.694 A | 2.693 A from (V/R)(1 - exp(-t/tau)) | 0.04 percent high |
| Phase b and c current at that instant | -1.347 A each | -ia/2 | phase currents sum to zero |
| Electrical time constant, 63.2 percent of 14.857 A | 1000 us | 1000 us from 350 uH / 0.35 ohm | 1 us resolution, so the test bounds it to 1 us |
| hal_millis after 1500 us | 1 | 1 | the tick starts at zero |
| Bus reported by the simulator | 19.500 V | 19.500 V from params/motor.json | plant and test read the same header |

### The red run, on purpose

Before the plant was written, `plant_step` was a stub and returned zero current.
The same two tests failed, which is the proof that the harness can fail:

```
2/6 Test #2: duty_vector_drives_phase_current ....***Failed
va=5.200 V tau=1000.0 us
ia=0.000 A want=2.693 A ib=0.000 A ic=0.000 A
FAIL tests/test_main.c:81: ia = 0.000000, want 2.693143 +- 0.053863
3/6 Test #3: electrical_time_constant ............***Failed
L/R=1000.0 us measured=5000.0 us ia=0.000 A ifinal=14.857 A
FAIL tests/test_main.c:115: us < 5000u

67% tests passed, 2 tests failed out of 6
```

That run is from the working copy before the push. The pushed history starts at
the build commit, so the stub has no commit of its own here.

### What this block does not show

- Simulator plant result. Board flash, spin and bench current follow at bring up. The board and the motor are
  not bought.
- The closed form and the plant read R and L from the same header, so this is a
  consistency check, not a validation of the motor model.
- No switching detail: no ripple, no dead time, no sampling instant. That is stage 2.
- The 5 A current limit is not enforced. The plant steps to 14.857 A on purpose.

## 2026-12-10, commit 88ed21f, stage 2

Command:

```
cmake --preset dev && cmake --build --preset dev -j && ctest --preset dev
```

Result: 13 of 13 entries pass, on the `dev` preset and on the `asan` preset.
Twelve are unit tests, one is the parameter header check. Stage 2 adds seven tests.

The plant step is now 0.1 us, ten steps per microsecond. Stage 1 used 1 us. A 50 us
switching period now resolves a duty to 0.2 percent, which is coarse against the
board and sets a floor on the distortion this model can show.

| Check | Measured | Expected | Note |
| --- | --- | --- | --- |
| SVM linear limit, 19.5 V bus | 11.2583 V | 19.5 / sqrt(3) = 11.2583 V | the offset lifts the limit from 9.75 V |
| Duties to volt-seconds and back, 36 points to 10.13 V peak | worst error 1.4e-06 V | 0 | the two transforms are inverses |
| 0.999 of the limit at 30 degrees | duty 0.00050 to 0.99950, not clipped | the whole 0 to 1 span | 30 degrees is the widest spread in the cycle |
| 14.35 V asked, 1.27 times the limit | 11.2583 V applied, clipped | scale to the limit, no wrap | the flag sets once |
| alpha 5 V, beta -2 V asked | plant 5.0000, -4.2321, -0.7679 V, sum -6e-07 V | alpha 5.0000, beta -2.0000 | the neutral holds at zero |
| Dead time, 500 ns at 20 kHz, 19.5 V | 0.1950 V per phase | 19.5 x 500 ns x 20 kHz | 1.0 percent of the bus |
| Dead time volts at 2, -1, -1 A | -0.2600, 0.1300, 0.1300 V, sum 0 V | signed by current, common part removed | the neutral takes 0.0650 V of it |
| Phase a to b voltage at 0.55/0.45/0.50 duty | 1.95000 V without dead time, 1.56000 V with | change -0.390 V, twice 0.195 | current a is positive, b is negative |
| Phase a ripple at the peak of the vector | 0.087 A peak to peak, mean 2.051 A | none quoted | same 1 V vector, one period, read every microsecond |
| Current error, no dead time, centre sample | 0.0063 A RMS | - | against the ripple free model at the same instant |
| Current error, no dead time, edge sample | 0.0065 A RMS | - | 3 percent worse than the centre |
| Current error, 500 ns dead time, centre sample | 0.4215 A RMS | - | 67 times the centre without dead time |
| THD, harmonics 2 to 40, centre and edge | 0.25 percent each | - | the 20 kHz ripple is harmonic 200, outside the band |
| THD with 500 ns of dead time | 2.68 percent | - | 11 times the run without |

Firmware size, same date, from `bash tools/firmware_size.sh` with
arm-none-eabi-gcc 13.3.1 for cortex-m4 at -O2: `firmware/svm.c` is 748 bytes of
`.text` against a 32768 byte budget. Stage 1 reported zero for two reasons: there
was no C file, and the script read only a plain `.text` section, which
`-ffunction-sections` does not make. The script now adds the per-function
sections. The CI job also needed `libnewlib-arm-none-eabi`: without the target C
headers the compiler stops at `stdbool.h`.

### What stage 2 shows, and what it does not

- The sampling instant is not the main error term in this motor at this current.
  At a 2.419 A fundamental the ripple is 0.087 A peak to peak, 3.6 percent, and
  the centre sample wins by 3 percent. Dead time is 67 times larger.
- The model cannot show the usual reason to sample at the centre. With a centre
  aligned carrier, the middle and the edge of the period are both moments when
  all three line voltages are zero, so both sit on a ripple extreme. The model
  has no switching noise, no gate driver delay and no ADC settling, on purpose:
  none of those can be measured without the board.
- THD stops at harmonic 40 because one cycle holds 200 samples. The 20 kHz
  ripple is harmonic 200, so THD cannot see it. That is why the centre and the
  edge have the same THD and different current error.

### The red proof for stage 2

The two new plant features were removed on purpose, one line each, and the two
stage 2 measurements failed. That shows the tests depend on the feature. Output
from the working copy, not from a commit:

```
dead time volts 0.0000 0.0000 0.0000 V, sum 0.000e+00 V
v_ab without 1.95000 V, with 1.95000 V, change 0.00000 V
FAIL tests/test_svm.c:230: dt.dead_time_v_a = 0.000000, want -0.195000 +- 0.000001

current error, no dead time: centre 0.0277 A, edge 0.0065 A
current error, dead time 500 ns at the centre: 0.0277 A
thd with dead time at the centre: 0.25 %
FAIL tests/test_sampling.c:182: e_centre <= 1.05f * e_edge

The following tests FAILED:
	 11 - dead_time_moves_line_voltage (Failed)
	 12 - sampling_point_error_and_thd (Failed)
```

With the ADC latch removed, both sample points read the same value.

### What this block does not show

- Simulator plant result. Board flash, spin and bench current follow at bring up. The board and the motor are
  not bought.
- Dead time is a voltage error per phase. The model has no diode drop, no reverse
  recovery and no gate driver asymmetry. The sign comes from the phase current of
  the step before.
- The modulator is tested against its own inverse. Agreement is not a validation
  of the maths on the board.
- No current loop. The 2.419 A peak follows from the voltage and the impedance,
  not from control, and it is under the 5 A limit by luck.
- The dead time sign uses the current of 0.1 us ago, so a current that crosses
  zero inside a period flips the sign at a slightly wrong instant.

## 2026-12-11, commit 6197c94, stage 3

Command:

```
cmake --preset dev && cmake --build --preset dev -j && ctest --preset dev
```

Result: 23 of 23 entries pass, on the `dev` preset and on the `asan` preset.
Twenty-two are unit tests, one is the parameter header check. Stage 3 adds ten.

| Check | Measured | Expected | Note |
| --- | --- | --- | --- |
| Scaled loop gains at 1 kHz, R 0.35 ohm, L 350 uH | kp 2.199 V/A, ki 2199 V/(A s) | `L wc` and `R wc` | the gains the tests use are the ones the firmware computes |
| 2 A q axis step at 1500 rpm, average plant | id 0.0001 A rms, iq 0.0000 A rms, worst iq 0.0001 A | under 0.04 A | 600 periods after a 10 ms settle, no saturated period |
| 5 A asked on a 1.0 V bus | 50 of 50 periods at the clamp, applied 0.5774 V | `1.0 / sqrt(3)` = 0.5774 V | the bus cannot make 1.75 V, so 5 A is impossible |
| Current held at that clamp | 1.514 A | about 0.5774 / 0.35 = 1.650 A | the loop keeps the vector at full length |
| 5 ms after the demand falls to zero | 0.0004 A, integrator -0.0008 V | back to zero | the integrator did not wind up |
| 2 A at 1500 rpm, 500 ns dead time, no compensation | 0.0271 A rms | - | 6th harmonic of the 100 Hz electrical cycle |
| Same run with compensation | 0.0043 A rms | - | 6.3 times smaller, ratio 0.16 |
| Mean iq in both dead time runs | 2.0000 A | 2.0000 A | the integrator removes the mean error either way |
| Shunt window, 1000 ns of 50000 ns | highest duty 0.9600 | `1 - 2 t / T` | 0.97 and 1.0 are rejected |
| Two shunts, a 1.5 A and -0.5 A, third leg high at 0.99 duty | ic = -1.0000 A, sum 0 | minus the sum | the skipped phase is rebuilt, not read |
| Two legs high, 0.98 and 0.99 duty | frame incomplete, values held | hold the last good set | one good leg is not enough |
| Shunt fed loop in the switching plant, 1 A at 1500 rpm | 800 of 800 periods complete, mean iq 1.0001 A | 1.0 A | the loop runs on reconstructed current, with dead time on |
| Hall angle over 720 angles | worst 30.00 deg, mean 15.00 deg | half a 60 deg sector | the error is quantisation, and no offset removes it |
| Hall offset, 10 deg mounting error, 100 samples at 1500 rpm | mean 10.061 deg without, 0.061 deg with | 10 deg, then 0 | the worst error is 39.6 deg, half a sector plus the offset |

Firmware size, same date, from `bash tools/firmware_size.sh` with
arm-none-eabi-gcc 13.3.1 for cortex-m4 at -O2: `current_loop.c` 1020 bytes,
`shunt.c` 656, `hall.c` 232, `svm.c` 748, total 2656 bytes of a 32768 byte
budget. The CI size job passes on the same commit.

### What stage 3 shows, and what it does not

- The current loop holds 2 A to 0.0001 A in the average plant and 1.0001 A on
  averaged shunts in the switching plant. Both are the model, not a motor. The
  second number is the more useful one: it includes the switch ripple, the dead
  time and the one period delay of the shunt sample.
- Dead time was the largest error term on stage 2, 0.4215 A rms at the centre
  sample. With the loop closed and the compensation on, the same dead time costs
  0.0043 A rms. Without compensation it costs 0.0271 A rms, which is 6.3 times
  more. The loop integrator removes the mean part in both runs, so the number is
  the 6th harmonic that the 1 kHz band cannot follow.
- The halls are a coarse angle. A current loop cannot use them: 30 degrees of
  angle error puts the current 30 degrees off the q axis, which is a 13 percent
  loss of torque and a large d axis current. The loop uses the encoder, and the
  halls are the sector check. The offset calibration is still worth doing, since
  the mean error goes from 10.06 deg to 0.061 deg.
- The 0.96 duty ceiling is a real limit on the three shunt method: at that duty
  the drive cannot measure, and it has to either hold the last frame or change
  the duty pattern. This model holds the frame and says so.

### The red proof for stage 3

Two features were removed on purpose, one line each, and the stage 3 measurements
failed. Output from the working copy at the commit above:

```
current error: 0.0271 A rms without compensation, 0.0271 A rms with, ratio 1.00
FAIL tests/test_loop.c:239: e_on < 0.6f * e_off

duty 0.50 0.40 0.99, measured mask 3, ia 1.5000 ib -0.5000 ic 0.0000 A
FAIL tests/test_shunt.c:61: frame.phase[2] = 0.000000, want -1.000000 +- 0.000001
```

The two failures are the compensation line and the third phase rebuild.

### What this block does not show

- Simulator plant result. Board flash, spin and bench current follow at bring up. The board and the motor are
  not bought, and every motor number is still `ASSUMED`.
- The shunt model has no amplifier offset, no noise and no ringing. A real board
  needs an offset calibration at zero current before any of these currents are
  usable.
- The loop has no decoupling feedforward. The integrator carries the back emf and
  the cross coupling, so a fast speed change leans on it. The speed loop is stage 4.
- The dead time compensation uses the sampled current, so a current that crosses
  zero inside a period gets the wrong sign for part of it. The 0.0043 A residual
  is mostly that, plus the 0.2 percent duty grid.
- The 1500 rpm shaft speed is set by the test, not by a speed loop. There is no
  torque control and no load.
- The hall table is one order of the six states. The test checks the table
  against its own inverse, which cannot show a wrong wiring order.

### Two red commits in the middle of the chain

The sim commit `a29c5afe` calls `hall_state_from_angle`, and `hall.c` joined the
firmware library only in `6197c94`. So `6041964` and `f0be728` do not link, and
their CI runs are red. The head of the day is green on all three jobs. The fault
is in the order of the commits, not in the code: a file that arrives before the
build knows about it. The next day puts the build change with the file it needs.

## 2026-12-12, commit c538ad0, stage 4

Command:

```
cmake --preset dev && cmake --build --preset dev -j && ctest --preset dev
```

Result: 30 of 30 entries pass, on the `dev` preset and on the `asan` preset.
Twenty-eight are unit tests, one is the parameter header check, one is the
tuning check. Stage 4 adds six tests.

| Check | Measured | Expected | Note |
| --- | --- | --- | --- |
| Speed loop gains at 100 Hz, 120 g cm^2, 0.043 N m/A | kp 0.1753 A/(rad/s), ki 22.0345 A/rad | `J wc / Kt` and `kp wc / 5` | the firmware and `tools/tune.py` use the same formula |
| 1000 rpm step on a free shaft, 40 ms settle | mean 999.13 rpm, worst 4.56 rpm (0.46 percent) | 1000 rpm | 7 speed ticks on the 5 A limit while it climbs |
| Same step, highest speed | 1031.55 rpm | 1000 rpm | 3.2 percent overshoot, at a predicted phase margin of 64 deg |
| 0.02 N m load step at 1000 rpm | 0.465 A of q axis current needed, mean 998.88 rpm, worst 5.04 rpm (0.50 percent) | 1000 rpm | the integrator finds the current |
| 20 A demanded on the 5 A limit | output 5.0000 A, integrator 0.0000 A | at the limit | the integrator holds, so the output cannot wind up |
| The error then turns over, -20 rad/s | -3.5069 A, not limited | inside the limit | the loop leaves the clamp at once |
| Speed from two angle reads, 1000 rpm | 104.72 rad/s in one tick | 104.72 rad/s | one tick is 0.2094 rad of electrical angle |
| The same read across the 2 pi wrap | 104.72 rad/s | 104.72 rad/s | no spike at the turn |
| Position move, 0.60 rad electrical | final error 0.0001 rad mechanical, 0.02 deg electrical | 0 | the move is 8.6 deg mechanical |
| Same move, peak angle | 0.6003 rad electrical | 0.60 rad | 0.05 percent overshoot |
| Position error from -3.0 to 3.0 rad electrical | -0.0708 rad mechanical, speed demand -8.90 rad/s | the short way, not 1.5 rad | across the wrap |
| Tune tool, speed loop | crossover 101.0 Hz, phase margin 64.0 deg | 100 Hz | model: inner loop at 1 kHz and a 2 kHz hold |
| Tune tool, position loop | crossover 19.6 Hz, phase margin 77.1 deg | 20 Hz | model: the closed speed loop and a 2 kHz hold |

Firmware size, same date, from `bash tools/firmware_size.sh` with
arm-none-eabi-gcc 13.3.1 for cortex-m4 at -O2: `current_loop.c` 1020 bytes,
`svm.c` 748, `shunt.c` 656, `speed_loop.c` 400, `position_loop.c` 336, `hall.c`
232, total 3392 bytes of a 32768 byte budget.

### The design fault the load test found

The first speed loop used `ki = b * wc / Kt`, the gain that cancels the
mechanical pole `b / J`. The step passed and the load step did not: mean
983.26 rpm against 1000, worst error 18.89 rpm, and the error decayed with
`J / b`, which is 1.2 s here. `b` is 1e-5 N m s, an assumed number, and cancelling
it puts the integral time at over a second. The gains in the table above put the
integrator zero at a fifth of the band instead, and the same load step then
settles to 0.50 percent.

### A fault in the tool, found before the numbers above

The first version of `tools/tune.py` reported a 81.6 Hz speed crossover where the
design asks for 100 Hz. The bisection evaluated the loop transfer at a real
frequency, `2 pi f`, instead of at `j 2 pi f`. The gain of the wrong argument is
close to the right one, so the loop still found a crossing, but not the one it
claims to report. The `j` is in the file now, and every row above comes from
the fixed tool.

### The plant datum changed, and stage 3 moved with it

The Park transform in the current loop puts a positive q axis current a quarter
turn ahead of the phase a sine. With the stage 3 plant that current made a negative
torque. A held shaft hid it, and the first speed loop drove the shaft backwards
at 2514 rpm. The plant now uses minus the sine for the back emf of phase a, and
the torque carries the same sign, so the electrical power into the back emf still
equals the mechanical power out.

The stage 3 tests run again at this commit, on the new datum:

| Stage 3 number | At 6197c94 | At this commit |
| --- | --- | --- |
| Dead time error with compensation, 2 A | 0.0043 A rms | 0.0049 A rms |
| Ratio to the run without compensation | 0.16 | 0.18 |
| Mean iq, shunt fed loop for a 1 A demand | 1.0001 A | 0.9999 A |

The other stage 3 numbers are unchanged. The sign flip is a reflection of the same
waveforms, so the residuals move by the amount the dead time compensation and the
0.2 percent duty grid allow, and no more.

### The red proofs for stage 4

Three lines were changed on purpose and each one made a stage 4 test fail. Output
from the working copy at the commit above:

```
load needs 0.465 A of q axis current, mean 983.26 rpm, worst error 18.89 rpm (1.89 percent)
FAIL tests/test_speed.c:157: r.mean = 102.966957, want 104.719757 +- 1.047198

20 A of demand on a 5.0 A limit: output 5.0000 A, integrator 5.0000 A
error -20 rad/s: output 1.4931 A, limited 0
FAIL tests/test_speed.c:187: iq < 0.0f

error from -3.0 to 3.0 rad electrical: 1.5000 rad mechanical, speed demand 188.50 rad/s
FAIL tests/test_position.c:136: error = 1.500000, want 0.000000 +- 0.785398
```

The three changes were `ki = b wc / Kt` instead of `kp wc / 5`, integrating while
the current limit is active, and dropping the wrap of the position error.

### What this block does not show

- Simulator plant result. Board flash, spin and bench speed follow at bring up. The board and the motor are
  bought, and every motor number is still `ASSUMED`.
- The speed comes from two encoder reads with no filter. The simulator's angle is
  exact, so the 0.46 percent step error says nothing about what a quantised,
  noisy encoder will do. That number waits for the board.
- The load is a constant torque in the model. There is no cogging, no friction
  that changes with position, and no load that changes with speed.
- The position loop holds a position modulo one electrical turn. Nothing here
  shows a multi turn move, a homing sequence or a move across the wrap with a
  real encoder.
- The predicted crossovers and margins are the model in `tools/tune.py`, built
  from the same equations as the gains. The measured step overshoot of 3.2
  percent is consistent with the 64 degree margin, and neither is a bench result.
- The torque constant, the inertia and the viscous term are the same numbers in
  the loop and in the plant. A wrong inertia scales kp and leaves the loop
  stable, and this model cannot show how far wrong it can be.

## 2026-12-13, commit 1ece3cc, stage 5

Command:

```
cmake --preset dev && cmake --build --preset dev -j && ctest --preset dev
```

Result: 37 of 37 entries pass, on the `dev` preset and on the `asan` preset.
Thirty-five are unit tests, one is the parameter header check, one is the
tuning check. Stage 5 adds seven tests.

| Check | Measured | Expected | Note |
| --- | --- | --- | --- |
| 7 A peak on a 6.0 A overcurrent limit | not tripped at 19 periods, latched 0x01 on period 20 | 1 ms at 20 kHz is 20 periods | one period over the limit is not enough |
| 5 A peak for 200 ms | no trip | the 5 A current limit is 1 A under the trip | the two numbers are separate on purpose |
| 25.0 V bus | latched 0x02 at once | 24.0 V trip | overvoltage is a comparison, not a time |
| 23.0 V after that trip | present 0x02, clear refused | clear value 22.8 V | the 1.2 V gap holds the fault |
| 15.0 V bus | latched 0x04 at once | 16.0 V trip | - |
| 17.0 V after that trip | present 0x04, clear refused | clear value 17.5 V | 1.5 V of hysteresis |
| 95 C board | latched 0x08 | 90 C trip | the model holds the NTC at 25 C otherwise |
| 80 C after that trip | present 0x08, clear refused | clear value 75 C | 15 C of hysteresis |
| 10 rpm at full current demand | latched 0x10 after 4000 periods, not at 3999 | 200 ms at 20 kHz | the stall time is 200 ms |
| 1000 rpm at full demand for 400 ms | no trip | - | an acceleration is not a stall |
| Standstill with no demand for 400 ms | no trip | - | idle is not a stall |
| Latch after a trip and 1000 ms at 0 A | latched 0x01, present 0x00 | the latch holds | the condition went away, the latch did not |
| `protect_clear` with a 25.0 V bus | returned 0, latched 0x02 | refuse while a condition is raised | clearing a latch does not make the drive safe |
| 1000 rpm step then 0.02 N m of load, protection on each period | peak phase current 4.54 A of 6.0, peak demand 5.00 A, peak 1031.6 rpm, 7 limited ticks, latched 0x00 | no trip | a healthy run stays quiet |

Firmware size, same date, from `bash tools/firmware_size.sh` with
arm-none-eabi-gcc 13.3.1 for cortex-m4 at -O2: `current_loop.c` 1020 bytes,
`svm.c` 748, `shunt.c` 656, `protect.c` 524, `speed_loop.c` 400,
`position_loop.c` 336, `hall.c` 232, total 3916 bytes of a 32768 byte budget.

### The fault the latch test found

The first `firmware/protect.c` raised the overcurrent bit and never took it down.
The condition cleared when the current fell back, but `present` kept the bit, so
`protect_clear` refused for ever and an overcurrent would have kept the drive
off until a power cycle. Stall had the same fault. `protect_latch_holds_until_clear`
failed on the first run:

```
after a trip and 1000 ms of 0 A: latched 0x01, present 0x01
FAIL tests/test_protect.c:241: protect_present(&p) == (uint32_t)PROTECT_NONE
```

Now both time based conditions drop the bit when the measurement returns, and
the latch still holds. The next run passed, and the stall test checks the same
reset path.

### The red proofs for stage 5

Three lines were changed on purpose and each one made a stage 5 test fail. Output
from the working copy at the commit above:

```
after a trip and 1000 ms of 0 A: latched 0x00, present 0x00
FAIL tests/test_protect.c:246: protect_latched(&p) == (uint32_t)PROTECT_OVERCURRENT

FAIL tests/test_protect.c:192: !protect_tripped(&p)

undervoltage: tripped at 15.0 V, 17.0 V is inside the 17.5 V clear band, present 0x00
FAIL tests/test_protect.c:143: protect_present(&p) == (uint32_t)PROTECT_UNDERVOLTAGE
```

The three changes were `latched = present` instead of `latched |= present`, a
stall trip on the first period instead of after `PROTECT_STALL_MS`, and an
undervoltage clear at the trip value instead of at `PROTECT_UNDERVOLTAGE_CLEAR_V`.

### What this block does not show

- Simulator plant result, with board bring up next. `protect_tripped`
  is a flag. There is no top level drive loop yet, so nothing in this repo reads
  the flag and stops the PWM. That loop is stage 6.
- Every threshold is `ASSUMED`. The 6 A trip, the 24 V and 16 V bus values, the
  90 C and the 50 rpm are limits for a board that is not bought, against a
  motor whose datasheet has not arrived.
- The overcurrent is the measured phase current. A gate that is shorted, a
  bridge that is desaturated or a phase that is open gives its own signature,
  and none of them is tested here.
- The temperature in the plant is a constant 25 C. The protection code is tested
  with 95 C and 80 C passed by hand, so the NTC path on a real board and its
  thermal time constant are untested.
- The stall test trusts the caller's `demand_at_limit`. A wrong flag gives a
  wrong result, and no test can see that.
- The 1 ms overcurrent time is 20 periods at 20 kHz. A hard short can push the
  current far past the trip inside that time, and this model cannot show
  whether the switches survive it. Desaturation is the usual answer, and it is
  not here.

## 2026-12-14, commit 2e78635, stage 6

Command:

```
cmake --preset dev && cmake --build --preset dev -j && ctest --preset dev
```

Result: 43 of 43 entries pass, on the `dev` preset and on the `asan` preset.
Forty-one are unit tests, one is the parameter header check, one is the tuning
check. Stage 6 adds six tests.

| Check | Measured | Expected | Note |
| --- | --- | --- | --- |
| 1000 rpm through the drive, 400 periods from 60 ms | mean 999.77 rpm, worst error 9.62 rpm | 1000 rpm | the stage 4 number holds with protection in the path |
| Recorder, 100 periods at 1000 rpm | 100 records, 0 dropped, the first at 0 rpm | one record per period | the first record is the period before the plant moves |
| Newest record against the drive | speed 979 rpm against 979.27, iq within 2 mA, duty within 1 per mille, bus 19.50 V, 25.0 C | the same numbers | the record is integers: mA, 0.01 V, 0.1 C, per mille |
| Locked rotor, 8 A demanded on a 6.0 A trip | overcurrent latched on period 27, duties 0.500, outputs off | the latch stops the drive | 20 periods over the trip, plus the rise into it |
| 100 periods after that trip | peak phase current 0.000 A, still latched 0x01, still stopped | no drive | L/R is 1 ms, and the wait is 5 ms |
| 25.0 V bus at 1000 rpm | latched 0x02 on the next period, outputs off | 24.0 V trip | one period, not a time |
| The brake for 50 periods after that | peak current 7.17 A, the latch becomes 0x03 | - | the model brakes, so the back emf drives a fault current |
| `drive_clear` at 25.0 V | returned 0, mode fault, outputs off | a clear needs the condition gone | - |
| `drive_clear` at 19.5 V | returned 1, mode idle, outputs off | a clear never restarts | `drive_start` is the way back |
| Replay of that trip | 28 records, first fault record 27, bits 0x01, peak current 6798 mA | the period the drive stopped on | the record before it is clean |
| Ring, 6 records into 4 slots | 4 held, 2 dropped, oldest 20 rpm, newest 50 rpm | the newest is kept | index 0 is the oldest |

Firmware size, same date, from `bash tools/firmware_size.sh` with
arm-none-eabi-gcc 13.3.1 for cortex-m4 at -O2: `drive.c` 1440 bytes,
`telemetry.c` 1376, `current_loop.c` 1020, `svm.c` 748, `shunt.c` 656,
`protect.c` 524, `speed_loop.c` 400, `position_loop.c` 336, `hall.c` 232, total
6732 bytes of a 32768 byte budget. The recorder is not code: 128 records of 24
bytes is 3072 bytes of RAM, of the 32 kB the part has.

### The fault stop is a brake, and that is a second fault

The drive stops by zeroing the vector and disabling the outputs. In the model a
disabled output means all three low sides on, so the phases are shorted through
the low side switches. A shaft still turning at 1000 rpm then drives its back emf
into that short: the current peaks at 7.17 A, past the 6.0 A trip, and protection
latches the overcurrent on top of the overvoltage. Both bits stay until a clear.

That number is not a bug in the fault path. It is what the brake does, and it is
the reason a real drive usually coasts on a fault or uses a brake resistor and a
controlled ramp down. The model has one stop, and the test states it.

### The red proofs for stage 6

Three lines were changed on purpose and each one made a stage 6 test fail. Output
from the working copy at the commit above:

```
locked rotor, 8.0 A demand: tripped on period 4294967295 with 0x00, mode 1, PWM 1, duties 0.500 0.634 0.366
FAIL tests/test_drive.c:234: k < 2000u

100 periods: 100 records, first speed 0 rpm, last speed 810 rpm (drive 979.27 rpm), last iq 3.695 A
FAIL tests/test_drive.c:177: first->mode == (uint8_t)DRIVE_RUNNING

trip on period 27: 28 records, first fault record 65535, bits 0x00, peak current 6798 mA, peak speed 0 rpm
FAIL tests/test_drive.c:377: summary.first_fault_index == (uint16_t)trip_period
```

The three changes were the drive ignoring the return of `protect_step`, the
recorder reading its oldest record from the next free slot, and the replay
ignoring the fault bits.

### One red commit in the middle of the day

`abb0b7e` changes `firmware/params.h` and `firmware/hal.h` without
`params/motor.json` and `sim/hal_sim.c`, which arrive in `923133c`. That commit
is red on the two build and test jobs and green on the size job. The build
passes and the failure is in the test step: `params_header_in_sync` fails,
because the header has `TELEMETRY_RECORDS` and the parameter file does not. The
simulator also has no `hal_pwm_enable` at that commit, but nothing calls it yet,
so nothing links against it. The next commit is green, and the head of the day
is green on all three jobs. The hole comes from sending the day to the remote in
steps, not from the code: the local history was made in one pass and never had
it.

### What this block does not show

- Simulator plant result, with gate driver bring up next. The recorder
  has never seen a real sampling instant.
- The drive runs a speed reference. There is no position mode, so the stage 4
  position loop has no top level caller.
- The fault stop is a brake in the model. Coasting, a brake resistor and a ramp
  down are not modelled, and the 7.17 A brake current is the model's answer, not
  a bench number.
- The recorder holds 128 records, 6.4 ms. A slow fault overwrites the start of
  its own window, and only the drop count says so.
- The record keeps 1 mA, 0.01 V, 0.1 C and 0.001 of a duty, and nothing sends it
  out. There is no serial link, no host tool and no stop on a debugger.
- The drive sees a fault one period after the current rises, because the current
  of the period is the only one there is. A gate that fails inside that period
  still gets one duty.
- Protection compares the measured current with no filter. A real board needs
  one, and the 1 ms overcurrent hold is what stands in for it here.

## 2026-12-15, commit f8b8455, stage 7

Commands:

```
cmake --preset dev && cmake --build --preset dev -j && ctest --preset dev
cmake --preset asan && cmake --build --preset asan -j && ctest --preset asan
python3 tools/make_visuals.py
bash tools/package.sh
bash tools/firmware_size.sh
```

Result: 44 of 44 entries pass, on the `dev` preset and on the `asan` preset.
Forty-one are unit tests, one is the parameter header check, one is the tuning
check, one is the visual check. Stage 7 adds one test.

| Check | Model output | Note |
| --- | --- | --- |
| Speed step with load, 1000 rpm then 0.02 N m at 40 ms | mean 998.31 rpm, worst 5.04 rpm over 400 periods from 60 ms, lowest 982.75 rpm after the load, peak 1019.18 rpm, peak phase current 4.54 A | capture run; the load arrives at period 800 |
| Locked rotor, 8 A demand on a 6.0 A trip, replayed records | 60 records, first fault record 27 at 1.35 ms, bits 0x01, peak 6798 mA | 32 periods recorded after the trip |
| Overvoltage trip at 1000 rpm | 0x02 on period 400 at 20.00 ms, speed 1003.72 rpm, peak brake current 7.17 A, latch 0x03, speed 288.47 rpm after 50 periods | capture run; the brake is the model choice |
| Figures and data | 3 CSV files and 4 SVG figures match a fresh capture | `visuals_match_the_model` |
| Package | extracts to `bldc-drive-v1.0.0-software/`, configures, builds and passes 44 of 44 dev tests | `tools/package.sh` check |
| Package SHA-256 | in the GitHub release notes and in `dist/SHA256SUMS` | it cannot sit in the archive it hashes |
| Firmware size | 9 files, 6732 bytes of `.text` of 32768, arm-none-eabi-gcc 13.3.1, cortex-m4, -O2 | same as stage 6, re-run at this commit |
| Test entries | 44 pass: 41 unit tests, header check, tuning check, visual check | `ctest --preset dev` |

### The release package

`bash tools/package.sh` builds `dist/bldc-drive-v1.0.0-software.tar.gz` from a
git ref with `git archive` and `gzip -n`, so the files keep the commit date and
the gzip stream has no timestamp. Two builds of the same ref give the same
bytes. The script writes `dist/SHA256SUMS`, extracts the archive into a
temporary directory, configures the `dev` preset, builds and runs the 44 tests.
The archive has no firmware binary because there is no target port.

The tag `v1.0.0-software` points to the last commit of this day. The GitHub
release notes hold the SHA-256 of the package. The hash is not written in this
file because this file is inside the archive it describes.

### What stage 7 shows, and what it does not

- The four figures are model output. They show what the code does to the
  simulator, not what a board would do. The CSV files can be generated again
  with `tools/capture.c` and checked with `visuals_match_the_model`.
- Simulator plant result. `docs/bringup.md` is the procedure for recording the bench result at bring up.
- No target port and no binary. The package is a source release. The tag ends
  in `software` on purpose.
- Every motor value and protection threshold is still `ASSUMED`.
- The package check runs the dev preset only. The CI jobs on the release commit
  cover dev, asan and the firmware size check.
