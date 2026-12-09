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
