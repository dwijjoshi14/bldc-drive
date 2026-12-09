/*
 * The simulator implements hal.h over a plant model.
 *
 * Day 1: the switching stage is an average voltage source. The three duties
 * give three phase voltages relative to the floating neutral. There is no
 * dead time and no PWM ripple yet.
 *
 * Plant step: 1 us, forward Euler. L/R is 1 ms, so the step is 1000 times
 * smaller than the fastest electrical pole.
 *
 * The model is a model. Agreement between this plant and a test that uses the
 * same equations is a regression guard, not a validation.
 */
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hal.h"
#include "hal_sim.h"
#include "params.h"

#define TWO_PI_F 6.28318530717958647692f
#define TWO_PI_OVER_3_F 2.09439510239319549231f

static const float STEP_S = 1e-6f;
static const float AMBIENT_C = 25.0f;

static sim_state_t g;
static bool g_rotor_locked = false;
static float g_load_nm = 0.0f;

/* ---------------------------------------------------------------- plant -- */

static void plant_step(void)
{
    /*
     * Average voltage per phase, against a floating neutral.
     * The neutral sits at the mean duty, so phase c follows from a and b and
     * is not computed here.
     */
    const float d_mean = (g.duty_a + g.duty_b + g.duty_c) / 3.0f;
    const float va = g.vbus * (g.duty_a - d_mean);
    const float vb = g.vbus * (g.duty_b - d_mean);

    const float sa = sinf(g.theta_elec);
    const float sb = sinf(g.theta_elec - TWO_PI_OVER_3_F);
    const float sc = sinf(g.theta_elec + TWO_PI_OVER_3_F);

    const float emf_peak = KE_V_S_PER_RAD * g.omega_mech;
    const float ea = emf_peak * sa;
    const float eb = emf_peak * sb;
    /* The third back emf is not needed: ic is not independent. */

    /* Forward Euler on di/dt = (v - e - R i) / L, one microsecond. */
    const float ia = g.ia + STEP_S * (va - ea - PHASE_R_OHM * g.ia) / PHASE_L_H;
    const float ib = g.ib + STEP_S * (vb - eb - PHASE_R_OHM * g.ib) / PHASE_L_H;
    /* The neutral is isolated, so the third current is not independent. */
    const float ic = -(ia + ib);
    g.ia = ia;
    g.ib = ib;
    g.ic = ic;

    /* Torque from power balance: e a i a + e b i b + e c i c over speed. */
    const float torque = KT_NM_PER_A * (ia * sa + ib * sb + ic * sc);

    float omega = g.omega_mech;
    if (g_rotor_locked) {
        omega = 0.0f;
    } else {
        const float alpha = (torque - VISCOUS_NM_S * omega - g_load_nm) / INERTIA_KG_M2;
        omega += STEP_S * alpha;
    }
    g.omega_mech = omega;

    float theta = g.theta_elec + STEP_S * (float)POLE_PAIRS * omega;
    theta = fmodf(theta, TWO_PI_F);
    if (theta < 0.0f) {
        theta += TWO_PI_F;
    }
    g.theta_elec = theta;
}

/* ------------------------------------------------------------------- hal -- */

void hal_init(void)
{
    sim_reset();
}

void hal_pwm_set(float duty_a, float duty_b, float duty_c)
{
    g.duty_a = fminf(fmaxf(duty_a, 0.0f), 1.0f);
    g.duty_b = fminf(fmaxf(duty_b, 0.0f), 1.0f);
    g.duty_c = fminf(fmaxf(duty_c, 0.0f), 1.0f);
}

void hal_read_currents(float *ia, float *ib, float *ic)
{
    if (ia != NULL) {
        *ia = g.ia;
    }
    if (ib != NULL) {
        *ib = g.ib;
    }
    if (ic != NULL) {
        *ic = g.ic;
    }
}

float hal_read_vbus(void)
{
    return g.vbus;
}

float hal_read_angle(void)
{
    return g.theta_elec;
}

float hal_read_temp(void)
{
    /* The NTC sits on the board and is fixed at ambient on day 1. */
    return AMBIENT_C;
}

uint32_t hal_millis(void)
{
    return g.time_us / 1000u;
}

/* ------------------------------------------------------------------- sim -- */

void sim_reset(void)
{
    g.ia = 0.0f;
    g.ib = 0.0f;
    g.ic = 0.0f;
    g.omega_mech = 0.0f;
    g.theta_elec = 0.0f;
    g.vbus = BUS_NOMINAL_V;
    g.duty_a = 0.0f;
    g.duty_b = 0.0f;
    g.duty_c = 0.0f;
    g.time_us = 0u;
    g_rotor_locked = false;
    g_load_nm = 0.0f;
}

void sim_advance_us(uint32_t us)
{
    for (uint32_t i = 0u; i < us; i++) {
        plant_step();
        g.time_us += 1u;
    }
}

void sim_lock_rotor(bool locked)
{
    g_rotor_locked = locked;
}

void sim_set_load_nm(float torque)
{
    g_load_nm = torque;
}

sim_state_t sim_get_state(void)
{
    return g;
}
