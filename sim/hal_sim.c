/*
 * The simulator implements hal.h over a plant model.
 *
 * Stage 1: the switching stage was an average voltage source.
 * Stage 2: each leg can switch inside the period, the gate driver has dead time,
 * and the ADC latches the phase currents at a chosen instant.
 * Stage 3: the low side shunts are latched at the start of the period, the halls
 * follow the plant angle, and the shaft can be held at a fixed speed.
 * Stage 4: with no hold the shaft is free, so the torque from the q axis current
 * sets the speed and the speed and position loops can close on it. The rotor
 * datum also changed: the back emf of phase a is minus the sine of the angle,
 * so a positive q axis current makes a positive torque.
 * Stage 6: a disabled output holds all three legs low, so the phases are shorted
 * through the low side and the back emf drives a brake current. That is one of
 * the two ways a real port can stop, and this model does the brake.
 *
 * Plant step: 0.1 us, forward Euler, ten steps per microsecond. L/R is 1 ms, so
 * the step is 10000 times smaller than the fastest electrical pole. A 0.1 us
 * step over a 50 us period puts each duty on a 0.2 percent grid. The board
 * resolves a duty to about 0.05 percent, so the model is coarser than the
 * target, and that grid sets a floor on the distortion this model can show.
 *
 * In switching mode the leg states are centre aligned: each leg is on for
 * duty * T centred on the middle of the period. The phase voltage is the leg
 * state minus the mean of the three, which is the floating neutral.
 *
 * The shunt carries the phase current only while its low side is on. The model
 * reads zero on a leg that is high at the latch, which is what the amplifier
 * sees.
 *
 * The model is a model. Agreement between this plant and a test that uses the
 * same equations is a regression guard, not a validation.
 */
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hal.h"
#include "hall.h"
#include "hal_sim.h"
#include "params.h"
#include "svm.h"

#define TWO_PI_F 6.28318530717958647692f
#define TWO_PI_OVER_3_F 2.09439510239319549231f

/* Ten plant steps per microsecond. */
#define SUBSTEPS 10u

static const float STEP_S = 1e-6f / (float)SUBSTEPS;
static const float AMBIENT_C = 25.0f;
static const uint32_t PERIOD_US = 1000000u / (uint32_t)PWM_HZ;
#define SUB_PER_PERIOD (SUBSTEPS * PERIOD_US)

static sim_state_t g;
static bool g_rotor_locked = false;
static bool g_speed_held = false;
static float g_held_speed = 0.0f;
static float g_load_nm = 0.0f;
static float g_hall_offset_rad = 0.0f;
static sim_modulation_t g_modulation = SIM_AVERAGE;
static sim_sample_point_t g_sample_point = SIM_SAMPLE_NONE;
static uint32_t g_dead_time_ns = 0u;
static uint32_t g_substep = 0u;
static float g_sampled[3] = {0.0f, 0.0f, 0.0f};

/* ---------------------------------------------------------------- plant -- */

static uint32_t substep_in_period(void)
{
    return g_substep % SUB_PER_PERIOD;
}

/* One leg, centre aligned: on for duty * T, centred on the middle of the
 * period. duty 1 is on for the whole period, duty 0 for none of it. */
static float leg_state(float duty, uint32_t in_period)
{
    const float half = 0.5f * (float)PERIOD_US;
    const float t_us = ((float)in_period + 0.5f) / (float)SUBSTEPS;
    const float width = 0.5f * duty * (float)PERIOD_US;
    return (fabsf(t_us - half) < width) ? 1.0f : 0.0f;
}

static void plant_step(void)
{
    const uint32_t in_period = substep_in_period();

    /*
     * Applied phase voltage against the floating neutral. With average
     * modulation this is the duty minus the mean duty. With switching it is
     * the leg state minus the mean leg state.
     */
    float va;
    float vb;
    float vc;
    float high_a;
    float high_b;
    float high_c;

    /* A disabled output holds every leg low, so the phase voltage is zero and
     * the current freewheels through the low side. */
    const float duty_a = g.pwm_enabled ? g.duty_a : 0.0f;
    const float duty_b = g.pwm_enabled ? g.duty_b : 0.0f;
    const float duty_c = g.pwm_enabled ? g.duty_c : 0.0f;

    if (g_modulation == SIM_SWITCHING) {
        const float sa = leg_state(duty_a, in_period);
        const float sb = leg_state(duty_b, in_period);
        const float sc = leg_state(duty_c, in_period);
        const float s_mean = (sa + sb + sc) / 3.0f;
        va = g.vbus * (sa - s_mean);
        vb = g.vbus * (sb - s_mean);
        vc = g.vbus * (sc - s_mean);
        high_a = sa;
        high_b = sb;
        high_c = sc;
    } else {
        const float d_mean = (duty_a + duty_b + duty_c) / 3.0f;
        va = g.vbus * (duty_a - d_mean);
        vb = g.vbus * (duty_b - d_mean);
        vc = g.vbus * (duty_c - d_mean);
        /* No legs to switch, so the shunts see the phase current at any
         * instant. */
        high_a = 0.0f;
        high_b = 0.0f;
        high_c = 0.0f;
    }

    if (g_dead_time_ns > 0u) {
        const float currents[3] = {g.ia, g.ib, g.ic};
        float dv[3];
        svm_dead_time_volts(currents, g.vbus, g_dead_time_ns, (uint32_t)PWM_HZ,
                            dv);
        va += dv[0];
        vb += dv[1];
        vc += dv[2];
        g.dead_time_v_a = dv[0];
        g.dead_time_v_b = dv[1];
        g.dead_time_v_c = dv[2];
    } else {
        g.dead_time_v_a = 0.0f;
        g.dead_time_v_b = 0.0f;
        g.dead_time_v_c = 0.0f;
    }

    g.v_a = va;
    g.v_b = vb;
    g.v_c = vc;

    const float sa = sinf(g.theta_elec);
    const float sb = sinf(g.theta_elec - TWO_PI_OVER_3_F);
    const float sc = sinf(g.theta_elec + TWO_PI_OVER_3_F);

    /*
     * Rotor datum: the Park transform in the current loop puts a positive q
     * axis current 90 degrees ahead of the phase a sine, so the back emf of
     * phase a is minus the sine of the angle. With this datum a positive q
     * axis current makes a positive torque, and the power balance holds: the
     * electrical power into the back emf equals the mechanical power out.
     */
    const float emf_peak = KE_V_S_PER_RAD * g.omega_mech;
    const float ea = -emf_peak * sa;
    const float eb = -emf_peak * sb;
    /* The third back emf is not needed: ic is not independent. */

    /* Forward Euler on di/dt = (v - e - R i) / L, one tenth of a microsecond. */
    const float ia = g.ia + STEP_S * (va - ea - PHASE_R_OHM * g.ia) / PHASE_L_H;
    const float ib = g.ib + STEP_S * (vb - eb - PHASE_R_OHM * g.ib) / PHASE_L_H;
    /* The neutral is isolated, so the third current is not independent. */
    const float ic = -(ia + ib);
    g.ia = ia;
    g.ib = ib;
    g.ic = ic;

    /* Torque from power balance: e a i a + e b i b + e c i c over speed, with
     * the same minus sign as the back emf above. */
    const float torque = -KT_NM_PER_A * (ia * sa + ib * sb + ic * sc);

    float omega = g.omega_mech;
    if (g_speed_held) {
        omega = g_held_speed;
    } else if (g_rotor_locked) {
        omega = 0.0f;
    } else {
        const float alpha =
            (torque - VISCOUS_NM_S * omega - g_load_nm) / INERTIA_KG_M2;
        omega += STEP_S * alpha;
    }
    g.omega_mech = omega;

    float theta = g.theta_elec + STEP_S * (float)POLE_PAIRS * omega;
    theta = fmodf(theta, TWO_PI_F);
    if (theta < 0.0f) {
        theta += TWO_PI_F;
    }
    g.theta_elec = theta;

    g_substep++;
    g.time_us = g_substep / SUBSTEPS;

    /* The halls follow the plant angle, with the mounting error added. */
    g.halls = hall_state_from_angle(g.theta_elec + g_hall_offset_rad);

    /*
     * The shunt latch, once per period at the start of it. A leg that is high
     * at that instant has no low side path, so its shunt reads zero.
     */
    const uint32_t now = substep_in_period();
    if (now == 0u) {
        g.shunt_a = (high_a > 0.5f) ? 0.0f : g.ia;
        g.shunt_b = (high_b > 0.5f) ? 0.0f : g.ib;
        g.shunt_c = (high_c > 0.5f) ? 0.0f : g.ic;
    }

    /* The ADC latch. The centre of the window is half a period in. */
    const bool at_centre =
        (g_sample_point == SIM_SAMPLE_CENTRE) && (now == SUB_PER_PERIOD / 2u);
    const bool at_edge = (g_sample_point == SIM_SAMPLE_EDGE) && (now == 0u);
    if (at_centre || at_edge) {
        g_sampled[0] = g.ia;
        g_sampled[1] = g.ib;
        g_sampled[2] = g.ic;
    }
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

void hal_pwm_enable(bool on)
{
    g.pwm_enabled = on;
}

void hal_read_currents(float *ia, float *ib, float *ic)
{
    /* With a sample point set, the ADC reports the latched value. */
    const float *src = (g_sample_point == SIM_SAMPLE_NONE) ? &g.ia : g_sampled;

    if (ia != NULL) {
        *ia = src[0];
    }
    if (ib != NULL) {
        *ib = src[1];
    }
    if (ic != NULL) {
        *ic = src[2];
    }
}

void hal_read_shunts(float *ia, float *ib, float *ic)
{
    if (ia != NULL) {
        *ia = g.shunt_a;
    }
    if (ib != NULL) {
        *ib = g.shunt_b;
    }
    if (ic != NULL) {
        *ic = g.shunt_c;
    }
}

uint8_t hal_read_halls(void)
{
    return g.halls;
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
    /* The NTC sits on the board and is fixed at ambient in the model. */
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
    g.v_a = 0.0f;
    g.v_b = 0.0f;
    g.v_c = 0.0f;
    g.dead_time_v_a = 0.0f;
    g.dead_time_v_b = 0.0f;
    g.dead_time_v_c = 0.0f;
    g.shunt_a = 0.0f;
    g.shunt_b = 0.0f;
    g.shunt_c = 0.0f;
    g.halls = hall_state_from_angle(0.0f);
    g.pwm_enabled = true;
    g.time_us = 0u;
    g_substep = 0u;
    g_rotor_locked = false;
    g_speed_held = false;
    g_held_speed = 0.0f;
    g_load_nm = 0.0f;
    g_hall_offset_rad = 0.0f;
    g_modulation = SIM_AVERAGE;
    g_sample_point = SIM_SAMPLE_NONE;
    g_dead_time_ns = 0u;
    g_sampled[0] = 0.0f;
    g_sampled[1] = 0.0f;
    g_sampled[2] = 0.0f;
}

void sim_advance_us(uint32_t us)
{
    for (uint32_t i = 0u; i < us * SUBSTEPS; i++) {
        plant_step();
    }
}

void sim_lock_rotor(bool locked)
{
    g_rotor_locked = locked;
}

void sim_hold_speed_mech(float rad_s)
{
    g_speed_held = true;
    g_held_speed = rad_s;
}

void sim_set_load_nm(float torque)
{
    g_load_nm = torque;
}

void sim_set_vbus(float volts)
{
    g.vbus = volts;
}

void sim_set_hall_offset_rad(float offset_rad)
{
    g_hall_offset_rad = offset_rad;
}

void sim_set_modulation(sim_modulation_t mode)
{
    g_modulation = mode;
}

void sim_set_dead_time_ns(uint32_t ns)
{
    g_dead_time_ns = ns;
}

void sim_set_sample_point(sim_sample_point_t point)
{
    g_sample_point = point;
    g_sampled[0] = 0.0f;
    g_sampled[1] = 0.0f;
    g_sampled[2] = 0.0f;
}

bool sim_pwm_enabled(void)
{
    return g.pwm_enabled;
}

sim_state_t sim_get_state(void)
{
    return g;
}
