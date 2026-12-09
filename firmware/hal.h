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

#include <stdint.h>

/* Reset the hardware and the driver state. Call once at start. */
void hal_init(void);

/*
 * Set the three high side duties, 0.0 to 1.0, one per phase.
 * Values outside the range are clamped. 20 kHz, centre aligned.
 */
void hal_pwm_set(float duty_a, float duty_b, float duty_c);

/* Phase currents in A. Positive is into the motor. */
void hal_read_currents(float *ia, float *ib, float *ic);

/* DC bus voltage in V. */
float hal_read_vbus(void);

/* Electrical angle in rad, range 0 to 2 pi. */
float hal_read_angle(void);

/* Board temperature in C, from the NTC on the board. */
float hal_read_temp(void);

/* Milliseconds since hal_init returned. */
uint32_t hal_millis(void);

#endif /* BLDC_HAL_H */
