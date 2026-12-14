/*
 * hal.h is the only place where the drive touches the hardware.
 *
 * The target build implements these functions over the STM32G431 peripherals
 * on the B-G431B-ESC1. The simulator (sim/hal_sim.c) implements the same
 * functions over a plant model. The firmware source is the same in both cases.
 *
 * Nothing outside this header and the C standard headers may be included by
 * firmware source.
 */
#ifndef BLDC_HAL_H
#define BLDC_HAL_H

#include <stdbool.h>
#include <stdint.h>

/* Reset the hardware and the driver state. Call once at start. */
void hal_init(void);

/*
 * Set the three high side duties, 0.0 to 1.0, one per phase.
 * Values outside the range are clamped. 20 kHz, centre aligned.
 * The duties are held while the outputs are disabled.
 */
void hal_pwm_set(float duty_a, float duty_b, float duty_c);

/*
 * Enable or disable the three outputs.
 *
 * Disabled stops the PWM: the target turns the timer off and holds the gate
 * driver inputs low. The simulator treats a disabled output as all three low
 * sides on, which is the brake: no applied voltage, and the phase currents
 * decay through R and L. A real port chooses between coast and brake, and this
 * model does the brake.
 *
 * The drive disables the outputs on any fault and enables them in drive_start.
 */
void hal_pwm_enable(bool on);

/* Phase currents in A. Positive is into the motor. */
void hal_read_currents(float *ia, float *ib, float *ic);

/*
 * The three low side shunt currents in A, latched at the start of the period.
 *
 * A leg whose low side is off at that instant carries no shunt current, so its
 * reading is zero and the caller must decide from the duty whether to use it.
 * firmware/shunt.h does that and rebuilds the third phase.
 */
void hal_read_shunts(float *ia, float *ib, float *ic);

/* The three hall inputs as a state 1 to 6, one bit per phase. */
uint8_t hal_read_halls(void);

/* DC bus voltage in V. */
float hal_read_vbus(void);

/* Electrical angle in rad, range 0 to 2 pi. */
float hal_read_angle(void);

/* Board temperature in C, from the NTC on the board. */
float hal_read_temp(void);

/* Milliseconds since hal_init returned. */
uint32_t hal_millis(void);

#endif /* BLDC_HAL_H */
