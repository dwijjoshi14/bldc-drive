# Results

Every number here comes from a command in this repo. Each block records the date,
the commit, and what the block does **not** show.

Host: Ubuntu 24.04 on a cloud machine, gcc 13.3.0, cmake 3.30.5, python 3.12.3.
Not the target board. Nothing here is a measurement on hardware.

## 2026-12-09, commit 35c96da, day 1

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

- No hardware. No flash, no spin, no bench current. The board and the motor are
  not bought.
- The closed form and the plant read R and L from the same header, so this is a
  consistency check, not a validation of the motor model.
- No switching detail: no ripple, no dead time, no sampling instant. That is day 2.
- The 5 A current limit is not enforced. The plant steps to 14.857 A on purpose.

## 2026-12-10, commit 88ed21f, day 2

Command:

```
cmake --preset dev && cmake --build --preset dev -j && ctest --preset dev
```

Result: 13 of 13 entries pass, on the `dev` preset and on the `asan` preset.
Twelve are unit tests, one is the parameter header check. Day 2 adds seven tests.

The plant step is now 0.1 us, ten steps per microsecond. Day 1 used 1 us. A 50 us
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
`.text` against a 32768 byte budget. Day 1 reported zero for two reasons: there
was no C file, and the script read only a plain `.text` section, which
`-ffunction-sections` does not make. The script now adds the per-function
sections. The CI job also needed `libnewlib-arm-none-eabi`: without the target C
headers the compiler stops at `stdbool.h`.

### What day 2 shows, and what it does not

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

### The red proof for day 2

The two new plant features were removed on purpose, one line each, and the two
day 2 measurements failed. That shows the tests depend on the feature. Output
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

- No hardware. No flash, no spin, no bench current. The board and the motor are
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

## 2026-12-11, commit 6197c94, day 3

Command:

```
cmake --preset dev && cmake --build --preset dev -j && ctest --preset dev
```

Result: 23 of 23 entries pass, on the `dev` preset and on the `asan` preset.
Twenty-two are unit tests, one is the parameter header check. Day 3 adds ten.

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

### What day 3 shows, and what it does not

- The current loop holds 2 A to 0.0001 A in the average plant and 1.0001 A on
  averaged shunts in the switching plant. Both are the model, not a motor. The
  second number is the more useful one: it includes the switch ripple, the dead
  time and the one period delay of the shunt sample.
- Dead time was the largest error term on day 2, 0.4215 A rms at the centre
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

### The red proof for day 3

Two features were removed on purpose, one line each, and the day 3 measurements
failed. Output from the working copy at the commit above:

```
current error: 0.0271 A rms without compensation, 0.0271 A rms with, ratio 1.00
FAIL tests/test_loop.c:239: e_on < 0.6f * e_off

duty 0.50 0.40 0.99, measured mask 3, ia 1.5000 ib -0.5000 ic 0.0000 A
FAIL tests/test_shunt.c:61: frame.phase[2] = 0.000000, want -1.000000 +- 0.000001
```

The two failures are the compensation line and the third phase rebuild.

### What this block does not show

- No hardware. No flash, no spin, no bench current. The board and the motor are
  not bought, and every motor number is still `ASSUMED`.
- The shunt model has no amplifier offset, no noise and no ringing. A real board
  needs an offset calibration at zero current before any of these currents are
  usable.
- The loop has no decoupling feedforward. The integrator carries the back emf and
  the cross coupling, so a fast speed change leans on it. The speed loop is day 4.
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
