/*
 * Speed loop tests: a step, a load, the current limit, and the measurement.
 *
 * The speed loop is the firmware. The plant is the model, and the shaft is
 * free: no dynamometer holds it, the torque from the q axis current sets the
 * speed. The current loop inside is the stage 3 loop, on the average plant.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "current_loop.h"
#include "hal.h"
#include "hal_sim.h"
#include "params.h"
#include "speed_loop.h"
#include "tests.h"

#define PERIOD_US (1000000u / (uint32_t)PWM_HZ)
#define STEP_S (1.0f / (float)PWM_HZ)
#define TWO_PI_TEST_F 6.28318530717958647692f
#define SPEED_TICK_PERIODS ((uint32_t)PWM_HZ / (uint32_t)SPEED_LOOP_HZ)
#define SPEED_TS_S (1.0f / (float)SPEED_LOOP_HZ)
#define RPM_TO_RAD_S (TWO_PI_TEST_F / 60.0f)

static current_loop_t make_current_loop(void)
{
    current_loop_t loop;
    float kp = 0.0f;
    float ki = 0.0f;
    current_loop_gains(PHASE_R_OHM, PHASE_L_H, CURRENT_LOOP_HZ, &kp, &ki);
    current_loop_init(&loop, kp, ki, STEP_S);
    current_loop_set_dead_time(&loop, DEAD_TIME_NS, PWM_HZ, true);
    return loop;
}

static speed_loop_t make_speed_loop(void)
{
    speed_loop_t loop;
    float kp = 0.0f;
    float ki = 0.0f;
    speed_loop_gains(INERTIA_KG_M2, KT_NM_PER_A, SPEED_LOOP_BW_HZ, &kp, &ki);
    speed_loop_init(&loop, kp, ki, SPEED_TS_S, CURRENT_LIMIT_A);
    return loop;
}

typedef struct {
    float mean;       /* rad/s, mean speed over the window */
    float worst;      /* rad/s, worst absolute error over the window */
    float peak;       /* rad/s, highest speed in the whole run */
    uint32_t limited; /* speed ticks where the current limit was hit */
    float kp;
    float ki;
} speed_result_t;

/*
 * Run the cascade on a free shaft. The load torque is applied at period
 * load_at, and the window is the last (total - settle) periods.
 */
static speed_result_t run_speed(float ref_rad_s, uint32_t settle,
                                uint32_t total, float load_nm,
                                uint32_t load_at)
{
    current_loop_t cl = make_current_loop();
    speed_loop_t sl = make_speed_loop();
    speed_result_t r = {0.0f, 0.0f, 0.0f, 0u, sl.kp, sl.ki};

    sim_reset();
    sim_set_dead_time_ns(DEAD_TIME_NS);

    float duty[3] = {0.5f, 0.5f, 0.5f};
    float theta_prev = hal_read_angle();
    float iq_ref = 0.0f;
    double sum = 0.0;
    uint32_t counted = 0u;

    for (uint32_t k = 0u; k < total; k++) {
        if (k == load_at) {
            sim_set_load_nm(load_nm);
        }
        if (k % SPEED_TICK_PERIODS == 0u) {
            const float theta = hal_read_angle();
            const float speed =
                speed_from_angle(theta_prev, theta, SPEED_TS_S, POLE_PAIRS);
            theta_prev = theta;
            if (speed_loop_step(&sl, ref_rad_s, speed, &iq_ref)) {
                r.limited++;
            }
        }

        float ia = 0.0f;
        float ib = 0.0f;
        float ic = 0.0f;
        hal_read_currents(&ia, &ib, &ic);
        const float cur[3] = {ia, ib, ic};
        current_loop_step(&cl, 0.0f, iq_ref, cur, hal_read_angle(),
                          hal_read_vbus(), duty);
        hal_pwm_set(duty[0], duty[1], duty[2]);
        sim_advance_us(PERIOD_US);

        const float omega = sim_get_state().omega_mech;
        if (omega > r.peak) {
            r.peak = omega;
        }
        if (k >= settle) {
            const float error = fabsf(omega - ref_rad_s);
            sum += (double)omega;
            if (error > r.worst) {
                r.worst = error;
            }
            counted++;
        }
    }

    r.mean = (float)(sum / (double)counted);
    return r;
}

/* A step in the speed reference settles at the design band. */
int speed_loop_tracks_a_step(void)
{
    const float ref = 1000.0f * RPM_TO_RAD_S;
    const speed_result_t r = run_speed(ref, 800u, 1600u, 0.0f, UINT32_MAX);

    printf("speed step to %.0f rpm: kp %.4f A/(rad/s), ki %.4f A/rad, "
           "limit %u speed ticks\n",
           1000.0, (double)r.kp, (double)r.ki, (unsigned)r.limited);
    printf("mean %.2f rpm, worst error %.2f rpm (%.2f percent), peak %.2f rpm\n",
           (double)(r.mean / RPM_TO_RAD_S),
           (double)(r.worst / RPM_TO_RAD_S),
           (double)(100.0f * r.worst / ref), (double)(r.peak / RPM_TO_RAD_S));

    CHECK_NEAR(r.mean, ref, 0.01f * ref);
    CHECK(r.worst < 0.03f * ref);
    CHECK(r.peak < 1.10f * ref);
    return 0;
}

/* A load torque needs current, and the integrator supplies it. */
int speed_loop_rejects_a_load(void)
{
    const float ref = 1000.0f * RPM_TO_RAD_S;
    const float load_nm = 0.02f;
    const speed_result_t r = run_speed(ref, 1600u, 2400u, load_nm, 800u);

    /* The current the load needs, from torque over Kt. */
    const float iq_load = load_nm / KT_NM_PER_A;
    printf("%.0f rpm held, then %.2f N m of load at period 800\n", 1000.0,
           (double)load_nm);
    printf("load needs %.3f A of q axis current, mean %.2f rpm, worst error "
           "%.2f rpm (%.2f percent)\n",
           (double)iq_load, (double)(r.mean / RPM_TO_RAD_S),
           (double)(r.worst / RPM_TO_RAD_S),
           (double)(100.0f * r.worst / ref));

    CHECK_NEAR(r.mean, ref, 0.01f * ref);
    CHECK(r.worst < 0.03f * ref);
    return 0;
}

/* The demand stops at the current limit, and leaves it quickly. */
int speed_loop_holds_the_current_limit(void)
{
    speed_loop_t sl = make_speed_loop();
    float iq = 0.0f;

    const bool first = speed_loop_step(&sl, 1000.0f, 0.0f, &iq);
    CHECK(first);
    CHECK_NEAR(iq, CURRENT_LIMIT_A, 1e-4f);

    /* Ten ticks with the error still large: the integrator must not climb. */
    for (int i = 0; i < 10; i++) {
        speed_loop_step(&sl, 1000.0f, 0.0f, &iq);
    }
    printf("20 A of demand on a %.1f A limit: output %.4f A, integrator "
           "%.4f A\n",
           (double)CURRENT_LIMIT_A, (double)iq, (double)sl.integral);
    CHECK_NEAR(iq, CURRENT_LIMIT_A, 1e-4f);
    CHECK(fabsf(sl.integral) <= CURRENT_LIMIT_A + 1e-4f);

    /* A small error the other way is inside the limit, so the loop is free. */
    const bool second = speed_loop_step(&sl, 0.0f, 20.0f, &iq);
    printf("error -20 rad/s: output %.4f A, limited %d\n", (double)iq,
           (int)second);
    CHECK(!second);
    CHECK(iq < 0.0f);
    CHECK(fabsf(iq) < CURRENT_LIMIT_A);

    /* Idle at zero demand. */
    speed_loop_reset(&sl);
    speed_loop_step(&sl, 0.0f, 0.0f, &iq);
    CHECK_NEAR(iq, 0.0f, 1e-6f);
    CHECK_NEAR(sl.integral, 0.0f, 1e-6f);
    return 0;
}

/* Two angle reads give the speed, and the wrap at 2 pi does not spike it. */
int speed_measurement_wraps_at_the_turn(void)
{
    const float rpm = 1000.0f;
    const float omega = rpm * RPM_TO_RAD_S;
    const float step_elec = omega * (float)POLE_PAIRS * SPEED_TS_S;

    const float plain = speed_from_angle(0.1f, 0.1f + step_elec, SPEED_TS_S,
                                         POLE_PAIRS);
    const float across = speed_from_angle(TWO_PI_TEST_F - 0.5f * step_elec,
                                          0.5f * step_elec, SPEED_TS_S,
                                          POLE_PAIRS);
    printf("%.0f rpm: %.2f rad/s in one tick, %.2f rad/s across the 2 pi "
           "wrap, step is %.4f rad of electrical angle\n",
           (double)rpm, (double)plain, (double)across, (double)step_elec);

    CHECK_NEAR(plain, omega, 0.01f * omega);
    /* The same move, with the end angle wrapped past 2 pi. */
    CHECK_NEAR(across, omega, 0.01f * omega);

    /* A stale pair of angles, and no pole pairs, give zero, not a spike. */
    CHECK_NEAR(speed_from_angle(1.0f, 1.0f, SPEED_TS_S, POLE_PAIRS), 0.0f,
               1e-6f);
    CHECK_NEAR(speed_from_angle(0.0f, 1.0f, 0.0f, POLE_PAIRS), 0.0f, 1e-6f);
    CHECK_NEAR(speed_from_angle(0.0f, 1.0f, SPEED_TS_S, 0u), 0.0f, 1e-6f);
    return 0;
}
