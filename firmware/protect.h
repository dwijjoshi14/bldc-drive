/*
 * Protection: five conditions that must stop the drive, and one latch.
 *
 * Every condition is a comparison against a limit from the parameter file:
 *
 *   overcurrent      the largest of the three phase currents, in A
 *   overvoltage      the DC bus, in V
 *   undervoltage     the DC bus, in V
 *   overtemperature  the board NTC, in C
 *   stall            at full current demand, and the speed near zero
 *
 * Overvoltage, undervoltage and overtemperature use two limits each: a trip
 * value and a clear value. Once the condition is raised it stays raised until
 * the measurement passes the clear value, so a bus that sits on the edge of a
 * trip does not start and stop the drive. Overcurrent and stall use a time
 * instead: the condition has to hold for a number of periods before it trips,
 * so one noisy sample or one bad estimate does not stop the drive.
 *
 * The stall test needs the current demand as well as the speed. A drive that
 * holds a standstill position with no torque is not stalled. A drive that asks
 * for full current and gets no rotation is, and it is heating one set of
 * switches.
 *
 * The latch is the point of this file. A condition that has tripped stays in
 * the latched mask after the measurement returns to normal, until the caller
 * calls protect_clear or protect_reset. A drive that restarts by itself when a
 * bus dip passes is a drive that restarts into a fault. protect_clear refuses
 * while a condition is still raised: clearing a latch does not make the drive
 * safe. protect_reset is the power on path and clears everything.
 *
 * This file only decides and records. It does not switch the gates off. There
 * is no top level drive loop yet, so the caller has to read protect_tripped
 * and stop the PWM. That loop is stage 6.
 *
 * The measured current is the phase current, so an overcurrent that the
 * current loop never reaches, an open phase and a shorted gate are all
 * outside this test. A desaturation input on the gate driver and a phase loss
 * check are not part of this repo.
 */
#ifndef BLDC_PROTECT_H
#define BLDC_PROTECT_H

#include <stdbool.h>
#include <stdint.h>

/* One bit per condition, so a caller can report all of them at once. */
typedef enum {
    PROTECT_NONE = 0u,
    PROTECT_OVERCURRENT = 1u << 0,
    PROTECT_OVERVOLTAGE = 1u << 1,
    PROTECT_UNDERVOLTAGE = 1u << 2,
    PROTECT_OVERTEMP = 1u << 3,
    PROTECT_STALL = 1u << 4
} protect_fault_t;

/* The limits, with units. A value of zero or less turns that condition off. */
typedef struct {
    float overcurrent_a;
    float overvoltage_v;
    float overvoltage_clear_v;
    float undervoltage_v;
    float undervoltage_clear_v;
    float overtemperature_c;
    float overtemperature_clear_c;
    float stall_rpm;
    uint32_t overcurrent_ms;
    uint32_t stall_ms;
} protect_limits_t;

typedef struct {
    protect_limits_t limits;
    uint32_t period_us; /* s of calling protect_step, so 50 at 20 kHz */
    uint32_t latched;   /* faults that have tripped, sticky */
    uint32_t present;   /* faults whose condition is raised now, with hysteresis */
    uint32_t overcurrent_periods;
    uint32_t stall_periods;
    uint32_t overcurrent_trip_periods;
    uint32_t stall_trip_periods;
} protect_t;

/* Copy the limits, work out the period counts, and clear the latch. */
void protect_init(protect_t *protect, const protect_limits_t *limits,
                  uint32_t period_us);

/* Clear the latch, the conditions and the counters. The power on path. */
void protect_reset(protect_t *protect);

/*
 * One step, one PWM period. current[] is the measured phase current in A,
 * vbus the bus in V, temp_c the board temperature in C, speed_rpm the
 * mechanical speed in rpm, and demand_at_limit true when the speed loop asked
 * for the current limit. Returns true when the latch is not empty.
 */
bool protect_step(protect_t *protect, const float current[3], float vbus,
                  float temp_c, float speed_rpm, bool demand_at_limit);

/* The faults that have tripped, sticky. */
uint32_t protect_latched(const protect_t *protect);

/* The faults whose condition is raised now. */
uint32_t protect_present(const protect_t *protect);

/* True when the latch is not empty. */
bool protect_tripped(const protect_t *protect);

/*
 * Clear the latch, but only when no condition is raised. Returns true when the
 * latch is empty on return, so a caller that sees false has to keep the drive
 * off and try again later.
 */
bool protect_clear(protect_t *protect);

#endif /* BLDC_PROTECT_H */
