/*
 * Shunt tests: the low side window, and the third current from the sum.
 *
 * The window maths is a duty against a time, so the test checks it against the
 * same arithmetic. The plant side is in test_loop.c, where the loop runs on the
 * reconstructed currents.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "params.h"
#include "shunt.h"
#include "tests.h"

/* The low side of a leg is on for (1 - duty) * T / 2 at each edge. */
int shunt_window_limits_top_duty(void)
{
    const float max_duty = shunt_max_duty(SHUNT_MIN_ON_NS, (uint32_t)PWM_HZ);
    const float window_ns =
        (float)PWM_HZ > 0.0f ? 1e9f / (float)PWM_HZ : 0.0f;
    const float want = 1.0f - 2.0f * SHUNT_MIN_ON_NS / window_ns;

    printf("min on %.0f ns in a %.0f ns period: highest duty %.4f\n",
           (double)SHUNT_MIN_ON_NS, (double)window_ns, (double)max_duty);

    CHECK_NEAR(max_duty, want, 1e-5f);
    CHECK(shunt_window_ok(0.0f, SHUNT_MIN_ON_NS, (uint32_t)PWM_HZ));
    CHECK(shunt_window_ok(0.5f, SHUNT_MIN_ON_NS, (uint32_t)PWM_HZ));
    CHECK(shunt_window_ok(max_duty, SHUNT_MIN_ON_NS, (uint32_t)PWM_HZ));
    CHECK(!shunt_window_ok(max_duty + 0.01f, SHUNT_MIN_ON_NS,
                           (uint32_t)PWM_HZ));
    CHECK(!shunt_window_ok(1.0f, SHUNT_MIN_ON_NS, (uint32_t)PWM_HZ));
    CHECK(!shunt_window_ok(-0.1f, SHUNT_MIN_ON_NS, (uint32_t)PWM_HZ));

    /* No minimum means every duty can be measured. */
    CHECK_NEAR(shunt_max_duty(0.0f, (uint32_t)PWM_HZ), 1.0f, 1e-6f);
    return 0;
}

/* Two good legs give the third current from the sum. */
int shunt_third_phase_from_the_sum(void)
{
    /* Phase c is at 0.99 duty, so its low side window is too short. */
    const float raw[3] = {1.5f, -0.5f, 0.0f};
    const float duty[3] = {0.50f, 0.40f, 0.99f};
    shunt_frame_t frame = {{0.0f, 0.0f, 0.0f}, 0u, false};

    shunt_reconstruct(raw, duty, SHUNT_MIN_ON_NS, (uint32_t)PWM_HZ, &frame);

    printf("duty %.2f %.2f %.2f, measured mask %u, ia %.4f ib %.4f ic %.4f A\n",
           (double)duty[0], (double)duty[1], (double)duty[2],
           (unsigned)frame.measured, (double)frame.phase[0],
           (double)frame.phase[1], (double)frame.phase[2]);

    CHECK(frame.complete);
    CHECK(frame.measured == 3u);
    CHECK_NEAR(frame.phase[0], 1.5f, 1e-6f);
    CHECK_NEAR(frame.phase[1], -0.5f, 1e-6f);
    CHECK_NEAR(frame.phase[2], -1.0f, 1e-6f);
    CHECK_NEAR(frame.phase[0] + frame.phase[1] + frame.phase[2], 0.0f, 1e-6f);
    return 0;
}

/* Fewer than two good legs holds the frame, as a real drive does. */
int shunt_holds_when_two_legs_are_high(void)
{
    const float raw[3] = {0.0f, 0.0f, 0.4f};
    const float duty[3] = {0.98f, 0.99f, 0.30f};
    shunt_frame_t frame = {{1.0f, 2.0f, -3.0f}, 7u, true};

    shunt_reconstruct(raw, duty, SHUNT_MIN_ON_NS, (uint32_t)PWM_HZ, &frame);

    printf("duty %.2f %.2f %.2f, measured mask %u, complete %d, ia %.4f A\n",
           (double)duty[0], (double)duty[1], (double)duty[2],
           (unsigned)frame.measured, (int)frame.complete,
           (double)frame.phase[0]);

    CHECK(!frame.complete);
    CHECK(frame.measured == 4u);
    CHECK_NEAR(frame.phase[0], 1.0f, 1e-6f);
    CHECK_NEAR(frame.phase[1], 2.0f, 1e-6f);
    CHECK_NEAR(frame.phase[2], -3.0f, 1e-6f);

    /* All three high is the same case, and it must not divide by anything. */
    const float all_high[3] = {0.99f, 0.98f, 0.97f};
    shunt_reconstruct(raw, all_high, SHUNT_MIN_ON_NS, (uint32_t)PWM_HZ, &frame);
    CHECK(!frame.complete);
    CHECK(frame.measured == 0u);
    CHECK_NEAR(frame.phase[0], 1.0f, 1e-6f);
    return 0;
}
