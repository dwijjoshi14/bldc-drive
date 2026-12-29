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
    /* V, phase voltage that the last step applied, neutral removed. */
    float v_a, v_b, v_c;
    /* V, the dead time part of v_a, v_b, v_c. Zero when dead time is off. */
    float dead_time_v_a, dead_time_v_b, dead_time_v_c;
    /* A, the last shunt latch, at the start of the period. Zero on a leg whose
     * low side was off at that instant. */
    float shunt_a, shunt_b, shunt_c;
    uint8_t halls;      /* 1 to 6, the last hall state */
    bool pwm_enabled;   /* false: all three low sides on, the brake */
    uint32_t time_us;
} sim_state_t;

/* How the three legs are modelled. */
typedef enum {
    /* Average voltage per phase. No ripple. The stage 1 model. */
    SIM_AVERAGE = 0,
    /* Each leg switches once per period, centre aligned, so the phase
     * voltages carry ripple. */
    SIM_SWITCHING = 1
} sim_modulation_t;

/* When the ADC latches the phase currents. */
typedef enum {
    /* No latch: hal_read_currents returns the current right now. Default. */
    SIM_SAMPLE_NONE = 0,
    /* Latch at the middle of the PWM period, where the ripple is smallest. */
    SIM_SAMPLE_CENTRE = 1,
    /* Latch at the start of the period, on the switching edge. */
    SIM_SAMPLE_EDGE = 2
} sim_sample_point_t;

/*
 * Clear the plant, set the bus to BUS_NOMINAL_V, the duties to zero, average
 * modulation, no dead time and no sample latch.
 */
void sim_reset(void);

/* Run the plant forward in 1 us steps. */
void sim_advance_us(uint32_t us);

/* Hold the rotor still, so only the electrical dynamics run. */
void sim_lock_rotor(bool locked);

/*
 * Turn the shaft at a fixed mechanical speed, as a dynamometer would. The angle
 * then advances, the back emf is present, and the torque does not change the
 * speed. speed 0 is the same as sim_lock_rotor(true).
 */
void sim_hold_speed_mech(float rad_s);

/* Set a constant load torque in N m. */
void sim_set_load_nm(float torque);

/* Set the DC bus in V. */
void sim_set_vbus(float volts);

/* Mechanical mounting error of the halls, in rad. The halls report the plant
 * angle plus this offset. */
void sim_set_hall_offset_rad(float offset_rad);

/* Average voltage, or switching legs. Call after sim_reset. */
void sim_set_modulation(sim_modulation_t mode);

/* Dead time on the high side, in ns. Zero turns the model off. */
void sim_set_dead_time_ns(uint32_t ns);

/* Latch the phase currents at the centre or at the edge of the period. */
void sim_set_sample_point(sim_sample_point_t point);

/* The output state that hal_pwm_enable set. */
bool sim_pwm_enabled(void);

/* Copy the plant state, including the applied and dead time phase voltages. */
sim_state_t sim_get_state(void);

#endif /* BLDC_HAL_SIM_H */
