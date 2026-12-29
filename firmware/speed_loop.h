/*
 * The speed loop: one PI controller around the current loop, one step per
 * speed tick, 2 kHz by default.
 *
 * The mechanical plant from the q axis current to the speed is
 * Kt / (J s + b), with the load torque as a disturbance. kp = J * wc / Kt sets
 * the gain, where wc is the wanted closed loop bandwidth in rad/s. The
 * integrator zero sits at wc / 5: ki = kp * wc / 5. The open loop is then a
 * double integrator with a zero, so a load step is removed with the speed of
 * the band instead of with the mechanical time constant J / b.
 *
 * The viscous term b is not cancelled on purpose. It is small, it is an
 * assumed number, and cancelling it would put the integral time at J / b, which
 * is over a second here. Measured on stage 4: a 0.02 N m load step left 17 rpm of
 * error 100 ms later with the cancelling design, and the tail decayed with
 * J / b.
 *
 * The current loop is inside this one, so wc has to stay well below the current
 * loop band. The parameter file sets it to a tenth of that band, which leaves
 * room for the half period delay of the 2 kHz tick.
 *
 * The output is a q axis current demand in A. It is clamped to the motor
 * current limit, and the integrator stops while the clamp is active, so a long
 * acceleration does not build a demand the drive cannot make.
 *
 * The speed comes from two angle reads, one tick apart. That difference is
 * exact in the model and noisy on a real encoder; a first order filter on the
 * speed is a stage 7 item, not here.
 */
#ifndef BLDC_SPEED_LOOP_H
#define BLDC_SPEED_LOOP_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    float kp;       /* A / (rad/s) */
    float ki;       /* A / rad */
    float ts_s;     /* s, one speed tick */
    float integral; /* A, the q axis part from the integrator */
    float limit_a;  /* A, the current limit on the output */
} speed_loop_t;

/* Gains for a wanted closed loop bandwidth, in Hz, from J and Kt. */
void speed_loop_gains(float inertia_kg_m2, float kt, float loop_hz,
                      float *kp, float *ki);

/* Set the gains, the step and the output limit, and clear the integrator. */
void speed_loop_init(speed_loop_t *loop, float kp, float ki, float ts_s,
                     float limit_a);

/* Clear the integrator, keep the gains. */
void speed_loop_reset(speed_loop_t *loop);

/*
 * One step. speed_ref and speed are mechanical, in rad/s. iq_ref receives the
 * q axis current demand in A. Returns true when the demand hit the current
 * limit.
 */
bool speed_loop_step(speed_loop_t *loop, float speed_ref, float speed,
                     float *iq_ref);

/*
 * Mechanical speed in rad/s from two electrical angles, one tick apart. The
 * difference is wrapped to plus or minus pi, so the one sample per electrical
 * turn that the wrap makes does not show up as a speed spike.
 */
float speed_from_angle(float theta_prev_elec, float theta_now_elec, float ts_s,
                       uint32_t pole_pairs);

#endif /* BLDC_SPEED_LOOP_H */
