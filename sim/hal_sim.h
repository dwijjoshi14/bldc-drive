/*
 * Simulator control and state. Tests include this file.
 * The firmware never does: firmware includes hal.h only.
 */
#ifndef BLDC_HAL_SIM_H
#define BLDC_HAL_SIM_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    float ia, ib, ic;   /* A, phase currents */
    float omega_mech;   /* rad/s, mechanical */
    float theta_elec;   /* rad, electrical, 0 to 2 pi */
    float vbus;         /* V */
    float duty_a, duty_b, duty_c;
    uint32_t time_us;
} sim_state_t;

/* Clear the plant, set the bus to BUS_NOMINAL_V and the duties to zero. */
void sim_reset(void);

/* Run the plant forward in 1 us steps. */
void sim_advance_us(uint32_t us);

/* Hold the rotor still, so only the electrical dynamics run. */
void sim_lock_rotor(bool locked);

/* Set a constant load torque in N m. */
void sim_set_load_nm(float torque);

/* Copy the plant state. */
sim_state_t sim_get_state(void);

#endif /* BLDC_HAL_SIM_H */
