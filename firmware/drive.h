/*
 * The drive: the loop that runs the whole thing, one step per PWM period.
 *
 * The order in a period is fixed, and it is the reason this file exists:
 *
 *   1. read the phase currents and the angle
 *   2. at a speed tick, the speed loop makes a current demand
 *   3. protection sees the measured current, the bus, the board temperature and
 *      the speed of this period
 *   4. a raised condition that has tripped stops the drive: the voltage vector
 *      goes to zero, the outputs are disabled and the mode becomes
 *      DRIVE_FAULT. The current loop does not run in that period.
 *   5. otherwise the current loop writes the duties
 *   6. the record goes to the recorder, if there is one
 *
 * Protection sees the current of this period and the drive stops before it
 * writes a new duty, so the last duty of a faulted drive is the one from the
 * period before. That is one period of delay at 20 kHz, 50 us. A real drive has
 * the same delay, because the current of this period is the only current there
 * is.
 *
 * The latch is the only thing that stops the drive, and the drive never clears
 * it by itself. drive_clear is the operator path and it stops the outputs
 * first: a clear puts the drive in DRIVE_IDLE, never straight back to running.
 * drive_start is the only way to run again, and it samples the conditions
 * before it clears, so a bus that is still high refuses the start.
 *
 * A faulted drive keeps watching its conditions, with the outputs off. That is
 * how a caller can see when a clear is allowed. The stall test has no demand
 * while the drive is not running, so a faulted drive does not stall.
 *
 * This file is the top level. It is the only firmware file that switches the
 * outputs, and the only one that reads every sensor in a fixed order.
 */
#ifndef BLDC_DRIVE_H
#define BLDC_DRIVE_H

#include <stdbool.h>
#include <stdint.h>

#include "current_loop.h"
#include "protect.h"
#include "speed_loop.h"
#include "telemetry.h"

typedef enum {
    DRIVE_IDLE = 0,  /* outputs off, latch clear */
    DRIVE_RUNNING = 1,
    DRIVE_FAULT = 2  /* the latch stopped the drive */
} drive_mode_t;

/* Every number the drive needs. The tests fill this from params.h. */
typedef struct {
    float current_kp;    /* V / A */
    float current_ki;    /* V / (A s) */
    float speed_kp;      /* A / (rad/s) */
    float speed_ki;      /* A / rad */
    float current_limit_a;
    uint32_t pole_pairs;
    uint32_t pwm_hz;
    uint32_t speed_hz;
    uint32_t dead_time_ns;
    bool dead_time_comp;
    protect_limits_t limits;
} drive_config_t;

typedef struct {
    drive_config_t config;
    current_loop_t current;
    speed_loop_t speed;
    protect_t protect;
    recorder_t *recorder; /* optional, may be NULL */
    drive_mode_t mode;
    bool pwm_on;
    bool clipped; /* the current loop hit the linear limit this period */
    float speed_ref_rad_s;
    float speed_rad_s; /* measured, mechanical */
    float iq_ref;      /* A, the q axis demand */
    float duty[3];
    float theta_prev_elec;
    uint32_t period;        /* periods since the last start */
    uint32_t periods_per_tick;
    uint32_t limited_ticks; /* speed ticks that asked for the current limit */
    uint32_t fault_period;  /* the period of the first fault, 0xffffffff if none */
    uint32_t faults;        /* times the latch stopped this drive */
} drive_t;

/* Copy the config, build the three controllers and leave the outputs off. */
void drive_init(drive_t *drive, const drive_config_t *config,
                recorder_t *recorder);

/*
 * Clear the latch and start. Returns false, with the outputs off, when a
 * condition is still raised. Samples the conditions before it clears.
 */
bool drive_start(drive_t *drive);

/* Zero the vector, disable the outputs, go idle. Does not touch the latch. */
void drive_stop(drive_t *drive);

/*
 * Clear the latch, but only when no condition is raised. The outputs go off
 * first, so a successful clear leaves the drive in DRIVE_IDLE. Returns true
 * when the latch is empty on return.
 */
bool drive_clear(drive_t *drive);

/* The speed reference, mechanical rpm. */
void drive_set_speed_rpm(drive_t *drive, float rpm);

/* One PWM period. Returns true while the drive is running. */
bool drive_step(drive_t *drive);

drive_mode_t drive_mode(const drive_t *drive);
bool drive_pwm_on(const drive_t *drive);
uint32_t drive_fault(const drive_t *drive);
uint32_t drive_fault_period(const drive_t *drive);
float drive_speed_rpm(const drive_t *drive);
float drive_iq_a(const drive_t *drive);
void drive_duty(const drive_t *drive, float duty[3]);

#endif /* BLDC_DRIVE_H */
