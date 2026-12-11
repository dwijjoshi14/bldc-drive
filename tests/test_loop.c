/*
 * Current loop tests: tracking, the voltage limit, dead time compensation, and
 * a run on reconstructed shunt currents.
 *
 * The loop is the firmware. The plant is the model. Agreement here means the
 * control law does what the design says against this model, not that it will do
 * the same on a board.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "current_loop.h"
#include "hal.h"
#include "hal_sim.h"
#include "params.h"
#include "shunt.h"
#include "svm.h"
#include "tests.h"

#define PERIOD_US (1000000u / (uint32_t)PWM_HZ)
#define STEP_S (1.0f / (float)PWM_HZ)
#define HOLD_OMEGA_MECH (1500.0f * 6.283185307179586f / 60.0f)

/* The gains the firmware is told to use, from the parameter file. */
static current_loop_t make_loop(bool compensate)
{
    current_loop_t loop;
    float kp = 0.0f;
    float ki = 0.0f;
    current_loop_gains(PHASE_R_OHM, PHASE_L_H, CURRENT_LOOP_HZ, &kp, &ki);
    current_loop_init(&loop, kp, ki, STEP_S);
    current_loop_set_dead_time(&loop, DEAD_TIME_NS, PWM_HZ, compensate);
    return loop;
}

/* Current error in the rotor frame at the instant the loop reads it. */
static void sample_error(float *id, float *iq)
{
    float ia = 0.0f;
    float ib = 0.0f;
    float ic = 0.0f;
    hal_read_currents(&ia, &ib, &ic);
    const float cur[3] = {ia, ib, ic};
    current_loop_dq(cur, hal_read_angle(), id, iq);
}

/* A 2 A step in the q axis settles and holds inside the loop band. */
int current_loop_tracks_a_step(void)
{
    current_loop_t loop = make_loop(false);
    const float ref_q = 2.0f;
    const uint32_t settle = 200u;  /* 10 ms, ten closed loop time constants */
    const uint32_t window = 600u;  /* 30 ms, three electrical cycles */

    sim_reset();
    sim_hold_speed_mech(HOLD_OMEGA_MECH);

    float duty[3] = {0.5f, 0.5f, 0.5f};
    double sum_d = 0.0;
    double sum_q = 0.0;
    float worst_q = 0.0f;
    uint32_t saturated = 0u;

    for (uint32_t k = 0u; k < settle + window; k++) {
        float id = 0.0f;
        float iq = 0.0f;
        sample_error(&id, &iq);
        if (k >= settle) {
            sum_d += (double)id * id;
            sum_q += (double)(iq - ref_q) * (double)(iq - ref_q);
            worst_q = fmaxf(worst_q, fabsf(iq - ref_q));
        }

        float ia = 0.0f;
        float ib = 0.0f;
        float ic = 0.0f;
        hal_read_currents(&ia, &ib, &ic);
        const float cur[3] = {ia, ib, ic};
        if (current_loop_step(&loop, 0.0f, ref_q, cur, hal_read_angle(),
                              hal_read_vbus(), duty)) {
            saturated++;
        }
        hal_pwm_set(duty[0], duty[1], duty[2]);
        sim_advance_us(PERIOD_US);
    }

    const float e_d = sqrtf((float)(sum_d / (double)window));
    const float e_q = sqrtf((float)(sum_q / (double)window));
    printf("q step %.1f A at %.0f rpm, kp %.3f V/A ki %.0f V/(A s)\n",
           (double)ref_q,
           (double)(HOLD_OMEGA_MECH * 60.0f / 6.283185307179586f),
           (double)loop.kp, (double)loop.ki);
    printf("error over the last %u periods: id %.4f A rms, iq %.4f A rms, "
           "worst iq %.4f A, saturated %u\n",
           (unsigned)window, (double)e_d, (double)e_q, (double)worst_q,
           (unsigned)saturated);

    /* 2 percent of the reference, on a loop band of 1 kHz. */
    CHECK(e_q < 0.02f * ref_q);
    CHECK(e_d < 0.02f * ref_q);
    CHECK(worst_q < 0.05f * ref_q);
    CHECK(saturated == 0u);
    return 0;
}

/* A demand the bus cannot meet is clamped, and it does not wind up. */
int current_loop_holds_the_voltage_limit(void)
{
    current_loop_t loop = make_loop(false);
    const float vbus = 1.0f;
    const float limit = svm_linear_limit(vbus);

    sim_reset();
    sim_lock_rotor(true);
    sim_set_vbus(vbus);

    float duty[3] = {0.5f, 0.5f, 0.5f};
    uint32_t saturated = 0u;
    float worst_applied = 0.0f;

    for (uint32_t k = 0u; k < 50u; k++) {
        float ia = 0.0f;
        float ib = 0.0f;
        float ic = 0.0f;
        hal_read_currents(&ia, &ib, &ic);
        const float cur[3] = {ia, ib, ic};
        if (current_loop_step(&loop, 0.0f, 5.0f, cur, hal_read_angle(), vbus,
                              duty)) {
            saturated++;
        }
        hal_pwm_set(duty[0], duty[1], duty[2]);
        sim_advance_us(PERIOD_US);

        float va = 0.0f;
        float vb = 0.0f;
        svm_volt_seconds(duty, vbus, &va, &vb);
        const float applied = sqrtf(va * va + vb * vb);
        worst_applied = fmaxf(worst_applied, applied);
    }

    float id = 0.0f;
    float iq = 0.0f;
    sample_error(&id, &iq);
    const float held = sqrtf(id * id + iq * iq);
    printf("bus %.1f V, limit %.4f V, 5 A asked: saturated %u of 50 periods, "
           "applied at most %.4f V\n",
           (double)vbus, (double)limit, (unsigned)saturated,
           (double)worst_applied);
    printf("current held %.3f A, needs %.3f V of resistance, so it cannot "
           "reach 5 A\n",
           (double)held, (double)(held * PHASE_R_OHM));

    CHECK(saturated > 0u);
    CHECK_NEAR(worst_applied, limit, 1e-3f);
    CHECK(held < 5.0f);
    CHECK(held > 1.0f);

    /* The integrator is inside the limit, so the loop leaves fast. */
    for (uint32_t k = 0u; k < 100u; k++) {
        float ia = 0.0f;
        float ib = 0.0f;
        float ic = 0.0f;
        hal_read_currents(&ia, &ib, &ic);
        const float cur[3] = {ia, ib, ic};
        current_loop_step(&loop, 0.0f, 0.0f, cur, hal_read_angle(), vbus, duty);
        hal_pwm_set(duty[0], duty[1], duty[2]);
        sim_advance_us(PERIOD_US);
    }

    sample_error(&id, &iq);
    const float rest = sqrtf(id * id + iq * iq);
    printf("after 5 ms at zero demand: %.4f A, integrator %.4f V\n",
           (double)rest, (double)loop.integral_q);
    CHECK(rest < 0.05f);
    return 0;
}

/* Dead time adds a voltage the loop does not ask for. Compensation takes it
 * back. Measure the same run with it off and on. */
static float run_dead_time(bool compensate, float *mean_q)
{
    current_loop_t loop = make_loop(compensate);
    const uint32_t settle = 200u;
    const uint32_t window = 600u;
    double sum_q = 0.0;
    double sum_err = 0.0;

    sim_reset();
    sim_hold_speed_mech(HOLD_OMEGA_MECH);
    sim_set_dead_time_ns(DEAD_TIME_NS);

    float duty[3] = {0.5f, 0.5f, 0.5f};
    for (uint32_t k = 0u; k < settle + window; k++) {
        float id = 0.0f;
        float iq = 0.0f;
        sample_error(&id, &iq);
        if (k >= settle) {
            sum_q += (double)iq;
            sum_err += (double)id * id + (double)(iq - 2.0f) * (iq - 2.0f);
        }

        float ia = 0.0f;
        float ib = 0.0f;
        float ic = 0.0f;
        hal_read_currents(&ia, &ib, &ic);
        const float cur[3] = {ia, ib, ic};
        current_loop_step(&loop, 0.0f, 2.0f, cur, hal_read_angle(),
                          hal_read_vbus(), duty);
        hal_pwm_set(duty[0], duty[1], duty[2]);
        sim_advance_us(PERIOD_US);
    }

    if (mean_q != NULL) {
        *mean_q = (float)(sum_q / (double)window);
    }
    return sqrtf((float)(sum_err / (double)window));
}

int dead_time_compensation_cuts_current_error(void)
{
    float mean_off = 0.0f;
    float mean_on = 0.0f;
    const float e_off = run_dead_time(false, &mean_off);
    const float e_on = run_dead_time(true, &mean_on);

    printf("2 A in the q axis at %.0f rpm, %.0f ns dead time\n",
           (double)(HOLD_OMEGA_MECH * 60.0f / 6.283185307179586f),
           (double)DEAD_TIME_NS);
    printf("current error: %.4f A rms without compensation, %.4f A rms with, "
           "ratio %.2f\n",
           (double)e_off, (double)e_on, (double)(e_on / e_off));
    printf("mean iq %.4f A without, %.4f A with\n", (double)mean_off,
           (double)mean_on);

    /* There has to be an error to remove, and compensation has to cut it. */
    CHECK(e_off > 0.02f);
    CHECK(e_on < 0.6f * e_off);
    return 0;
}

/* The loop runs on currents rebuilt from the shunts, in a switching plant. */
int loop_runs_on_reconstructed_shunts(void)
{
    current_loop_t loop = make_loop(true);
    const uint32_t settle = 200u;
    const uint32_t window = 600u;
    const float ref_q = 1.0f;

    sim_reset();
    sim_hold_speed_mech(HOLD_OMEGA_MECH);
    sim_set_modulation(SIM_SWITCHING);
    sim_set_dead_time_ns(DEAD_TIME_NS);

    shunt_frame_t frame = {{0.0f, 0.0f, 0.0f}, 0u, false};
    float duty[3] = {0.5f, 0.5f, 0.5f};
    double sum_q = 0.0;
    uint32_t incomplete = 0u;

    for (uint32_t k = 0u; k < settle + window; k++) {
        float raw[3] = {0.0f, 0.0f, 0.0f};
        hal_read_shunts(&raw[0], &raw[1], &raw[2]);
        const sim_state_t s = sim_get_state();
        const float used[3] = {s.duty_a, s.duty_b, s.duty_c};
        shunt_reconstruct(raw, used, SHUNT_MIN_ON_NS, PWM_HZ, &frame);
        if (!frame.complete) {
            incomplete++;
        }

        /* Saturation is not expected at this speed and current. */
        if (current_loop_step(&loop, 0.0f, ref_q, frame.phase,
                              hal_read_angle(), hal_read_vbus(), duty)) {
            CHECK(false);
        }
        hal_pwm_set(duty[0], duty[1], duty[2]);
        sim_advance_us(PERIOD_US);

        if (k >= settle) {
            float id = 0.0f;
            float iq = 0.0f;
            sample_error(&id, &iq);
            sum_q += (double)iq;
        }
    }

    const float mean_q = (float)(sum_q / (double)window);
    printf("shunt fed loop at %.0f rpm, %.0f ns dead time, min window %.0f ns\n",
           (double)(HOLD_OMEGA_MECH * 60.0f / 6.283185307179586f),
           (double)DEAD_TIME_NS, (double)SHUNT_MIN_ON_NS);
    printf("%u of %u periods complete, mean iq %.4f A for a %.1f A demand\n",
           (unsigned)(settle + window - incomplete),
           (unsigned)(settle + window), (double)mean_q, (double)ref_q);

    CHECK(incomplete == 0u);
    CHECK_NEAR(mean_q, ref_q, 0.15f);
    return 0;
}
