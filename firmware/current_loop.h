/*
 * The current loop: one PI controller in the rotor frame, one step per PWM
 * period, so 20 kHz.
 *
 * The plant per axis is 1 / (L s + R) with the back emf and the cross coupling
 * as disturbances. The gains come from the electrical pole: kp = L * wc and
 * ki = R * wc, where wc is the wanted closed loop bandwidth in rad/s. With that
 * pair the closed loop is first order at wc, so the phase margin is about 70
 * degrees and the loop settles in a few tenths of a millisecond.
 *
 * The controller asks the modulator for a voltage. The modulator can make at
 * most vbus / sqrt(3), so the vector is clamped there and the integrator stops
 * while the clamp is active. Without that the integrator keeps adding during a
 * long saturation and the current overshoots when the demand falls.
 *
 * Dead time compensation is the stage 2 function, applied with the opposite sign:
 * the inverter loses south of a volt when the current is positive, so the loop
 * asks for that much more. The compensation is only right while the current
 * stays on one side of zero through the period.
 */
#ifndef BLDC_CURRENT_LOOP_H
#define BLDC_CURRENT_LOOP_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    float kp;          /* V / A */
    float ki;          /* V / (A s) */
    float ts_s;        /* s, one step, 1 / pwm_hz */
    float integral_d;  /* V, the d axis integrator state */
    float integral_q;  /* V, the q axis integrator state */
    uint32_t dead_time_ns;
    uint32_t pwm_hz;
    bool dead_time_comp;
} current_loop_t;

/* Gains for a wanted closed loop bandwidth, in Hz, from R and L. */
void current_loop_gains(float r_ohm, float l_h, float loop_hz, float *kp,
                        float *ki);

/* Zero the integrators and the dead time compensation. */
void current_loop_init(current_loop_t *loop, float kp, float ki, float ts_s);

/* Clear the state, keep the gains. */
void current_loop_reset(current_loop_t *loop);

/* Turn dead time compensation on or off. */
void current_loop_set_dead_time(current_loop_t *loop, uint32_t dead_time_ns,
                                uint32_t pwm_hz, bool compensate);

/* Phase currents to the rotor frame, amplitude invariant. */
void current_loop_dq(const float current[3], float theta_elec, float *id,
                     float *iq);

/* Rotor frame voltages to phase voltages, the inverse of current_loop_dq. */
void current_loop_abc(float vd, float vq, float theta_elec, float v[3]);

/*
 * One step. current[] is the measured phase current in A, theta_elec the
 * electrical angle of those currents, vbus the measured bus. duty[] receives
 * the three duties for the next period. Returns true when the voltage vector
 * hit the linear limit, so the caller can count the saturated periods.
 */
bool current_loop_step(current_loop_t *loop, float id_ref, float iq_ref,
                       const float current[3], float theta_elec, float vbus,
                       float duty[3]);

#endif /* BLDC_CURRENT_LOOP_H */
