/*
 * Hall tests: the sector angle, and the one offset that a mounting error needs.
 *
 * The table and its inverse live in the firmware, so checking one against the
 * other is a consistency check, not a validation of the wiring. The plant
 * drives the hall pins through the same inverse, so the numbers here say what
 * the quantisation costs, not that the sequence is right for a real motor.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "hal.h"
#include "hal_sim.h"
#include "params.h"
#include "hall.h"
#include "tests.h"

#define HOLD_OMEGA_MECH (1500.0f * 6.283185307179586f / 60.0f)

/* An angle error wrapped to plus or minus pi. */
static float wrap_pi(float a)
{
    while (a > PI_F) {
        a -= TWO_PI_F;
    }
    while (a < -PI_F) {
        a += TWO_PI_F;
    }
    return a;
}

/* A hall read gives the middle of a 60 degree sector, so the error is at most
 * half a sector and 15 degrees on average. */
int hall_angle_quantised_to_a_sector(void)
{
    const uint32_t steps = 720u;
    float worst = 0.0f;
    double sum_abs = 0.0;

    for (uint32_t k = 0u; k < steps; k++) {
        const float theta = TWO_PI_F * (float)k / (float)steps;
        const uint8_t halls = hall_state_from_angle(theta);
        CHECK(hall_state_valid(halls));
        const float err = wrap_pi(hall_angle(halls) - theta);
        const float abs_err = fabsf(err);
        sum_abs += (double)abs_err;
        if (abs_err > worst) {
            worst = abs_err;
        }
    }

    const double mean_deg = 180.0 * (sum_abs / (double)steps) / (double)PI_F;
    const double worst_deg = 180.0 * (double)worst / (double)PI_F;
    printf("%u angles: worst error %.2f deg, mean %.2f deg, half a sector is "
           "30 deg\n",
           (unsigned)steps, worst_deg, mean_deg);

    CHECK(worst <= PI_F / 6.0f + 1e-4f);
    CHECK_NEAR((float)mean_deg, 15.0f, 1.0f);
    return 0;
}

/* A mounting error shows up as a mean error, and one offset takes it out. */
int hall_offset_aligns_the_mean(void)
{
    const float mount_offset = 10.0f * PI_F / 180.0f;
    const uint32_t samples = 100u;
    double sum_plain = 0.0;
    double sum_fixed = 0.0;
    float worst_plain = 0.0f;

    sim_reset();
    sim_hold_speed_mech(HOLD_OMEGA_MECH);
    sim_set_hall_offset_rad(mount_offset);

    for (uint32_t k = 0u; k < samples; k++) {
        sim_advance_us(100u);
        const float truth = hal_read_angle();
        const uint8_t halls = hal_read_halls();
        CHECK(hall_state_valid(halls));

        const float e_plain = wrap_pi(hall_angle(halls) - truth);
        const float e_fixed = wrap_pi(hall_angle_with_offset(
                                        halls, mount_offset) - truth);
        sum_plain += (double)e_plain;
        sum_fixed += (double)e_fixed;
        if (fabsf(e_plain) > worst_plain) {
            worst_plain = fabsf(e_plain);
        }
    }

    const float mean_plain = (float)(sum_plain / (double)samples);
    const float mean_fixed = (float)(sum_fixed / (double)samples);
    const float mount_deg = 180.0f * mount_offset / PI_F;
    printf("%u samples at %.0f rpm, mounting error %.1f deg\n",
           (unsigned)samples, (double)(HOLD_OMEGA_MECH * 60.0f / TWO_PI_F),
           (double)mount_deg);
    printf("mean error without the offset %.3f deg, with it %.3f deg, worst "
           "%.1f deg, half a sector plus the mounting error is %.1f deg\n",
           (double)(180.0f * mean_plain / PI_F),
           (double)(180.0f * mean_fixed / PI_F),
           (double)(180.0f * worst_plain / PI_F),
           (double)(30.0f + mount_deg));

    /* The plain mean is the mounting error, to the resolution of the table. */
    CHECK_NEAR(180.0f * mean_plain / PI_F, mount_deg, 1.0f);
    /* The offset removes the mean, not the 60 degree quantisation. */
    CHECK_NEAR(180.0f * mean_fixed / PI_F, 0.0f, 1.0f);
    /* The worst error is half a sector with the mounting error on top. */
    CHECK(worst_plain <= PI_F / 6.0f + mount_offset + 1e-3f);
    return 0;
}

/* A hall state that no position can make is rejected, not given an angle. */
int hall_rejects_an_impossible_state(void)
{
    CHECK(!hall_state_valid(0u));
    CHECK(!hall_state_valid(7u));
    CHECK(hall_state_valid(1u));
    CHECK(hall_state_valid(6u));

    printf("state 0: valid %d angle %.4f rad, state 6: valid %d angle %.4f\n",
           (int)hall_state_valid(0u), (double)hall_angle(0u),
           (int)hall_state_valid(6u), (double)hall_angle(6u));

    CHECK_NEAR(hall_angle(0u), 0.0f, 1e-9f);
    CHECK_NEAR(hall_angle(7u), 0.0f, 1e-9f);
    CHECK(hall_angle(1u) >= 0.0f);
    CHECK(hall_angle(1u) < TWO_PI_F);

    /* Every valid state maps to a distinct sector, half a sector apart. */
    for (uint8_t h = 1u; h <= 6u; h++) {
        const float a = hall_angle(h);
        const uint8_t back = hall_state_from_angle(a);
        CHECK(back == h);
    }

    /* The offset wraps into 0 to 2 pi. */
    const float wrapped = hall_angle_with_offset(1u, 3.0f * PI_F);
    CHECK(wrapped >= 0.0f);
    CHECK(wrapped < TWO_PI_F);

    /* A known sector: halls 5 is the first, 0 to 60 degrees, so 30 degrees. */
    CHECK_NEAR(hall_angle(5u), PI_F / 6.0f, 1e-6f);
    return 0;
}
