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
