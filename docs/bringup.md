# Bring-up on the board

Status: board bring up procedure, ready to run on the fabricated board. The board
and the motor are not bought, and release `v1.0.0-software` contains no target
port and no binary image.

This document tells you what to do when the board and the motor arrive. Do the
steps in order. Each step has a pass condition and a stop condition. Write the
result in the log at the end before you continue.

## Step 0: before the board arrives

1. Read the motor and board datasheets.
2. Replace every value marked `ASSUMED` in `params/motor.json` with a datasheet
   value. Update the `source` field at the same time.
3. Run the generator, the tests and the tuning check:

   ```bash
   python3 tools/gen_params.py
   cmake --preset dev && cmake --build --preset dev -j && ctest --preset dev
   python3 tools/tune.py
   ```

4. Read the three loop bands and the phase margins that `tools/tune.py` prints.
   Stop if a band is not at least five times below the loop inside it, or if a
   margin leaves 45 to 90 degrees.
5. Commit the parameter change. Record the commit in the log.

The ten protection thresholds in `params/motor.json` are also `ASSUMED`. Check
each one against the FET ratings, the supply, the motor insulation and the board
temperature sensor.

## What the target port must do

The firmware calls the hardware only through `firmware/hal.h`. This repository
implements that header once, in `sim/hal_sim.c`, over a plant model. A target
port must implement the same header over the board.

| Function | What the port must do |
| --- | --- |
| `hal_init` | Reset the timer, ADC, encoder interface and gate driver. Set the outputs off. |
| `hal_pwm_set` | Write three duties to the 20 kHz centre aligned timer. Clamp to 0 to 1. |
| `hal_pwm_enable` | Enable or disable the three gate outputs. The drive calls `false` on a fault. |
| `hal_read_currents` | Return the three phase currents in A. `drive.c` reads these every period. |
| `hal_read_shunts` | Return the three low side shunt currents latched at the start of the period. |
| `hal_read_halls` | Return the hall state, 1 to 6. |
| `hal_read_vbus` | Return the DC bus in V. |
| `hal_read_angle` | Return the electrical angle in rad, 0 to 2 pi. |
| `hal_read_temp` | Return the board temperature in C. |
| `hal_millis` | Return the millisecond tick since `hal_init`. |

The top level loop `drive.c` calls `hal_read_currents` and `hal_read_angle`
directly. It does not call `hal_read_shunts`, `hal_read_halls` or the modules
`firmware/shunt.c` and `firmware/hall.c`. If your board measures current through
low side shunts, run the reconstruction from `shunt.c` in the port or add it to
the drive before closed loop operation. If you use the hall angle as a check,
call `hall.c` from your code; the drive does not use it yet.

## Safety rules

- Use a current limited supply for every first run. Set the limit below the
  current that can damage the board or the motor.
- Secure the motor. Keep fingers, wires and tools away from the shaft and the
  coupling.
- Wear eye protection when the bus is live.
- Stop at once if a part gets hot, if the supply current jumps, if a gate signal
  is wrong, or if the current does not follow the demand.
- Do not run closed loop with the `ASSUMED` motor values. Step 0 comes first.

## Bring-up steps

### Step 1: power the logic, outputs off

**Do:** Connect the supply with no motor connected. Set the supply to the logic
voltage of the board and the current limit to 0.1 A. Power on. Measure the 3.3 V
rail and the gate driver supply. Check the temperature of every part.

**Pass:** Both rails are within their datasheet tolerance for five minutes. The
supply current is steady and below 0.1 A.

**Stop:** Any part gets warm, the supply current rises, or a rail is out of
tolerance.

### Step 2: flash the port, outputs still off

**Do:** Flash the target port with the drive idle. Run `drive_init` and check
that `DRIVE_IDLE` is reported and `drive_pwm_on` returns false. Compare
`hal_read_vbus` with a meter at the supply. Compare `hal_read_temp` with a room
thermometer.

**Pass:** The outputs stay off at reset. The bus and temperature readings match
your meter within the ADC tolerance you set. `hal_millis` advances at one
millisecond per count against a stopwatch.

**Stop:** Any gate output is enabled at reset, or a reading is out of range.

### Step 3: shunt offset at zero current

**Do:** Keep the motor disconnected and the outputs off. Read the three shunt
channels at zero current for one minute after warm-up. Add an offset
calibration to the port: average each channel with the outputs off, subtract
that average from every reading, and check the result at zero current.

**Pass:** The calibrated current stays within your target at zero current, for
example under 20 mA, and does not drift after warm-up.

**Stop:** A channel sits at a supply rail or jumps without current.

### Step 4: angle sensors and direction

**Do:** Connect the motor. Turn the shaft by hand. Watch the encoder angle and
the hall state. Confirm that the encoder angle rises from 0 to 2 pi in the
direction that gives positive torque for a positive q axis current. Check the
hall state sequence against the table in `firmware/hall.c`. Set
`HALL_OFFSET_RAD` so that the mean error between the hall angle and the encoder
angle is zero.

**Pass:** All six hall states appear in order. The encoder direction is the one
that gives positive torque. The hall error is within half a sector, 30 degrees,
around zero.

**Stop:** A hall state is missing or repeats out of order, or the encoder
direction is wrong.

### Step 5: PWM and dead time, no current loop

**Do:** Lock the rotor or disconnect the motor. Generate a small fixed voltage
vector with `svm_vector_to_duty` and enable the outputs for a short time. Use a
low supply current limit. Measure all three phase voltages with a scope against
the neutral, and measure one high side and its low side together.

**Pass:** The switching frequency is 20 kHz and centre aligned. The dead time
between the high and low gate signals is close to `DEAD_TIME_NS`, 500 ns in the
current parameter file. The three duties match the requested vector. The phase
order is correct.

**Stop:** A gate does not switch, two gates on one leg overlap, or the phase
order is wrong.

### Step 6: closed current loop on a held shaft

**Do:** Lock the rotor. Keep the current demand at `id = 0` and a small `iq`, for
example 0.5 A. Set the supply current limit just above the expected DC current.
Check the phase current with a clamp meter against the current read through
`hal_read_currents`, and against the demand.

**Pass:** The current follows the demand and stays below the 6.0 A overcurrent
trip. The three currents sum to zero within your sensor tolerance. The board
stays cool.

**Stop:** The current rises without control, one phase differs from the other
two, or the drive trips without a cause.

### Step 7: speed loop at a low reference

**Do:** Remove the lock and make the shaft safe. Set the speed reference to 100
rpm. Check the direction, the measured speed and the current. If the run is
stable, try 500 rpm, then 1000 rpm.

**Pass:** The shaft turns in the commanded direction. The speed follows the
reference with a small steady error. The latch stays clear and the peak phase
current stays under 6.0 A.

**Stop:** The shaft runs away, turns the wrong way, or a protection bit latches.

### Step 8: protection, one condition at a time

Raise one condition at a time with a safe setup. For each one, check that the
outputs go off, `drive_mode` becomes `DRIVE_FAULT`, the latch holds after the
condition goes away, `drive_clear` is refused while the condition is raised, and
`drive_start` is refused.

| Condition | How to raise it | Expected latch bit |
| --- | --- | --- |
| Overcurrent | Current above 6.0 A for 1 ms. Use a lower trip value for this test: the 5.0 A current limit never reaches 6.0 A. | `0x01` |
| Overvoltage | Bus above 24.0 V. Clear value 22.8 V. | `0x02` |
| Undervoltage | Bus below 16.0 V. Clear value 17.5 V. | `0x04` |
| Overtemperature | Board NTC above 90 C. Clear value 75 C. | `0x08` |
| Stall | Speed under 50 rpm at full current demand for 200 ms. | `0x10` |

**Pass:** Every bit matches the table. The outputs stay off until a clear. A
clear leaves the drive idle; it never restarts the drive.

**Stop:** The outputs stay on, or the latch clears without a command.

### Step 9: telemetry on a real trip

**Do:** Add a way to read the recorder, on a debugger or a serial link. Cause a
safe trip, for example an overvoltage with the supply. Walk the window oldest
first and run `replay_summary`. Compare the first fault record, the bits and the
peak current with the scope and the cause of the trip.

**Pass:** The record count, the first fault period, the bits and the peak current
match the bench. If the window wrapped, `recorder_dropped` is above zero and the
oldest record is newer than the start of the event.

**Stop:** The records do not match the inputs, or the current value is clamped
at the record limit.

The recorder holds 128 records of 24 bytes. At 20 kHz that is 6.4 ms. A slow
fault overwrites the start of its own window.

### Step 10: fault stop with the shaft turning

**Do:** Run at 1000 rpm. Trip the drive in a safe way, for example with a
controlled overvoltage. Measure the phase current and the speed after the stop.
In the model, outputs off means all three low sides on: the brake. The model
saw a peak of 7.17 A at 1000 rpm and a second latch, overcurrent `0x03`.

**Pass:** The stop method you chose keeps the current, the bus and the motor
inside their ratings. Retest the chosen method on the board. If you choose
coast, remove the brake from the port. If you choose a ramp down, test it as a
separate mode.

**Stop:** The brake current passes the rating of the FETs, the motor or the
supply.

## Bring-up log

Fill this in on the bench. Do not write a pass until you saw it.

| Step | Date | Commit | Result | Notes |
| --- | --- | --- | --- | --- |
| 0. Datasheet and parameters |  |  |  |  |
| 1. Logic power, outputs off |  |  |  |  |
| 2. Flash, outputs off |  |  |  |  |
| 3. Shunt offset |  |  |  |  |
| 4. Angle sensors |  |  |  |  |
| 5. PWM and dead time |  |  |  |  |
| 6. Current loop, held shaft |  |  |  |  |
| 7. Speed loop, low reference |  |  |  |  |
| 8. Protection conditions |  |  |  |  |
| 9. Telemetry replay |  |  |  |  |
| 10. Fault stop while turning |  |  |  |  |

## Known gaps in the software

- There is no target port. Only `sim/hal_sim.c` implements `hal.h`.
- `drive.c` reads `hal_read_currents` and does not call `shunt.c` or `hall.c`.
  Low side shunt reconstruction is a module with tests, not part of the drive
  loop yet.
- There is no shunt offset calibration, no current filter and no speed filter.
- The drive runs a speed reference only. The position loop has no top level
  caller.
- The model stops by braking. Coasting and a controlled ramp down are not
  modelled.
- There is no gate driver fault input, no desaturation detector and no watchdog.
- There is no serial link and no host tool. The recorder stays in RAM.
- Every motor value and every protection threshold is `ASSUMED`.

## Model numbers to compare against

These numbers come from the simulator at release `v1.0.0-software`. They are not
bench results. Use them to spot a wrong sign or a wrong scale, not as limits.

| Check | Model value |
| --- | --- |
| Bus at rest | 19.5 V |
| Speed loop, 1000 rpm reference, 0.02 N m load at 40 ms | mean 998.31 rpm, worst 5.04 rpm from 60 to 80 ms, lowest 982.75 rpm after the load |
| Peak phase current in that run | 4.54 A against the 6.0 A trip |
| Locked rotor with an 8 A demand | overcurrent `0x01` on period 27, 1.35 ms, peak 6798 mA |
| 25.0 V bus at 1000 rpm | overvoltage `0x02` in one period, then brake peak 7.17 A, latch `0x03` |
| Speed after 50 brake periods, 2.5 ms | 288.47 rpm, from 1003.72 rpm at the trip |
| Recorder | 128 records of 24 bytes, 3072 bytes, 6.4 ms |
| Firmware code size | 6732 bytes of `.text` of a 32768 byte budget |
| Test entries | 44 pass |
