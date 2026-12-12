/*
 * Position loop tests: a move inside one electrical turn, and the wrap.
 *
 * The drive has one encoder angle in electrical radians and no index, so the
 * position is known modulo one electrical turn. The test moves the shaft by a
 * fraction of that window and checks that it stops there.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "current_loop.h"
#include "hal.h"
#include "hal_sim.h"
#include "params.h"
#include "position_loop.h"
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

/* The shaft moves to the demanded electrical angle and stays there. */
int position_loop_holds_an_angle(void)
{
    const uint32_t total = 2400u;  /* 120 ms */
    const uint32_t window = 200u;  /* last 10 ms */
    const float ref = 0.6f;        /* electrical rad */
    const float max_speed = SPEED_MAX_RPM * RPM_TO_RAD_S;

    current_loop_t cl = make_current_loop();
    speed_loop_t sl;
    position_loop_t pl;

    float sp_kp = 0.0f;
    float sp_ki = 0.0f;
    speed_loop_gains(INERTIA_KG_M2, KT_NM_PER_A, SPEED_LOOP_BW_HZ, &sp_kp,
                     &sp_ki);
    speed_loop_init(&sl, sp_kp, sp_ki, SPEED_TS_S, CURRENT_LIMIT_A);
    position_loop_init(&pl, position_loop_gain(POSITION_LOOP_BW_HZ), max_speed);

    sim_reset();
    sim_set_dead_time_ns(DEAD_TIME_NS);

    float duty[3] = {0.5f, 0.5f, 0.5f};
    float theta_prev = hal_read_angle();
    float speed_ref = 0.0f;
    float iq_ref = 0.0f;
    float peak = 0.0f;
    double sum_abs = 0.0;
    uint32_t counted = 0u;

    for (uint32_t k = 0u; k < total; k++) {
        if (k % SPEED_TICK_PERIODS == 0u) {
            const float theta = hal_read_angle();
            const float speed =
                speed_from_angle(theta_prev, theta, SPEED_TS_S, POLE_PAIRS);
            theta_prev = theta;
            speed_ref = position_loop_step(&pl, ref, theta, POLE_PAIRS);
            speed_loop_step(&sl, speed_ref, speed, &iq_ref);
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

        if (hal_read_angle() > peak) {
            peak = hal_read_angle();
        }
        if (k >= total - window) {
            sum_abs += (double)fabsf(
                position_error(ref, hal_read_angle(), POLE_PAIRS));
            counted++;
        }
    }

    const float mean_abs = (float)(sum_abs / (double)counted);
    const float error = position_error(ref, hal_read_angle(), POLE_PAIRS);
    printf("position move %.2f rad electrical, %.1f degrees mechanical, "
           "kp %.1f (rad/s)/rad, speed limit %.0f rpm\n",
           (double)ref, (double)(ref / (float)POLE_PAIRS * 180.0f / 3.14159265f),
           (double)pl.kp, (double)SPEED_MAX_RPM);
    printf("final error %.4f rad mechanical (%.2f degrees electrical), mean "
           "%.4f rad, peak angle %.4f rad, speed demand %.3f rad/s\n",
           (double)error,
           (double)(error * (float)POLE_PAIRS * 180.0f / 3.14159265f),
           (double)mean_abs, (double)peak, (double)speed_ref);

    /* Within a hundredth of a mechanical radian, about 0.6 degrees. */
    CHECK(fabsf(error) < 0.01f);
    CHECK(mean_abs < 0.012f);
    /* The move does not overshoot past the demand. */
    CHECK(peak < ref + 0.05f);
    return 0;
}

/* The loop takes the short way round, and stops at the speed limit. */
int position_takes_the_short_way_round(void)
{
    position_loop_t pl;
    position_loop_init(&pl, position_loop_gain(POSITION_LOOP_BW_HZ),
                       SPEED_MAX_RPM * RPM_TO_RAD_S);

    /* 3.0 and -3.0 rad electrical are 0.07 rad mechanical apart, not 1.5. */
    const float error = position_error(3.0f, -3.0f, POLE_PAIRS);
    const float speed = position_loop_step(&pl, 3.0f, -3.0f, POLE_PAIRS);
    const float direct = position_error(0.2f, 0.0f, POLE_PAIRS);
    printf("error from -3.0 to 3.0 rad electrical: %.4f rad mechanical, "
           "speed demand %.2f rad/s\n",
           (double)error, (double)speed);
    printf("error from 0.0 to 0.2 rad electrical: %.4f rad mechanical\n",
           (double)direct);

    CHECK_NEAR(error, 0.0f, PI_F / (float)POLE_PAIRS);
    CHECK(fabsf(error) < 0.08f);
    /* The short way is backwards, so the demand is negative. */
    CHECK(speed < 0.0f);
    CHECK_NEAR(direct, 0.05f, 1e-6f);

    /* A large gain still stops at the speed limit. */
    position_loop_t fast;
    position_loop_init(&fast, 1e6f, 10.0f);
    CHECK_NEAR(position_loop_step(&fast, 1.0f, -1.0f, POLE_PAIRS), 10.0f,
               1e-5f);
    CHECK_NEAR(position_loop_step(&fast, -1.0f, 1.0f, POLE_PAIRS), -10.0f,
               1e-5f);

    /* Edges: no pole pairs, no loop. */
    CHECK_NEAR(position_error(1.0f, 0.0f, 0u), 0.0f, 1e-9f);
    CHECK_NEAR(position_loop_step(NULL, 1.0f, 0.0f, POLE_PAIRS), 0.0f,
               1e-9f);
    CHECK_NEAR(position_loop_gain(POSITION_LOOP_BW_HZ),
               TWO_PI_TEST_F * POSITION_LOOP_BW_HZ, 1e-4f);
    return 0;
}
