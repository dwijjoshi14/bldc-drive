/*
 * Modulator tests: space vector duties and dead time.
 *
 * The modulator is tested against its own inverse, and the plant is tested
 * against the volt-seconds the modulator asked for. Neither is a validation of
 * the maths on the board.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "hal.h"
#include "hal_sim.h"
#include "params.h"
#include "svm.h"
#include "tests.h"

/* No voltage asked for means the middle duty on all three legs. */
int svm_zero_vector_is_mid_duty(void)
{
    float duty[3] = {0.0f, 0.0f, 0.0f};
    bool clipped = true;
    svm_duties(0.0f, 0.0f, BUS_NOMINAL_V, duty, &clipped);

    printf("zero vector: duty %.6f %.6f %.6f clipped=%d\n",
           (double)duty[0], (double)duty[1], (double)duty[2], (int)clipped);

    CHECK(!clipped);
    for (int k = 0; k < 3; k++) {
        CHECK_NEAR(duty[k], 0.5f, 1e-6f);
    }
    return 0;
}

/* Duties to volt-seconds and back must return the vector that went in. */
int svm_round_trip_volt_seconds(void)
{
    const float vbus = BUS_NOMINAL_V;
    const float limit = svm_linear_limit(vbus);
    const float amps[3] = {0.1f * limit, 0.5f * limit, 0.9f * limit};
    float worst = 0.0f;

    for (int a = 0; a < 3; a++) {
        for (int k = 0; k < 12; k++) {
            const float th = TWO_PI_F * (float)k / 12.0f;
            const float va = amps[a] * cosf(th);
            const float vb = amps[a] * sinf(th);
            float duty[3];
            bool clipped = true;
            svm_duties(va, vb, vbus, duty, &clipped);

            CHECK(!clipped);
            for (int p = 0; p < 3; p++) {
                CHECK(duty[p] >= 0.0f);
                CHECK(duty[p] <= 1.0f);
            }

            float ba = 0.0f, bb = 0.0f;
            svm_volt_seconds(duty, vbus, &ba, &bb);
            const float err = fmaxf(fabsf(ba - va), fabsf(bb - vb));
            if (err > worst) {
                worst = err;
            }
        }
    }

    printf("round trip over 36 points, worst error %.3e V at %.2f V peak\n",
           (double)worst, (double)(0.9f * limit));
    CHECK(worst < 1e-4f);
    return 0;
}

/* The limit is vbus / sqrt(3). Past it the vector is scaled, not wrapped. */
int svm_linear_limit_and_clip(void)
{
    const float vbus = BUS_NOMINAL_V;
    const float limit = svm_linear_limit(vbus);
    const float want_limit = vbus / SQRT3_F;

    /*
     * At 30 degrees the three phase voltages are 0.866, 0 and -0.866 of the
     * peak, the widest spread in the cycle. So there the duty span at the limit
     * is the whole of 0 to 1. At 0 degrees the span is only 0.866.
     */
    const float th = PI_F / 6.0f;
    const float near_limit = 0.999f * limit;
    float duty[3];
    bool clipped = true;
    svm_duties(near_limit * cosf(th), near_limit * sinf(th), vbus, duty,
               &clipped);
    const bool near_clipped = clipped;
    const float lo = fminf(duty[0], fminf(duty[1], duty[2]));
    const float hi = fmaxf(duty[0], fmaxf(duty[1], duty[2]));

    float va = 0.0f, vb = 0.0f;
    svm_volt_seconds(duty, vbus, &va, &vb);

    svm_duties(1.25f * limit, 0.25f * limit, vbus, duty, &clipped);
    const bool clipped_hi = clipped;
    float ca = 0.0f, cb = 0.0f;
    svm_volt_seconds(duty, vbus, &ca, &cb);
    const float mag = sqrtf(ca * ca + cb * cb);
    const float asked = sqrtf(1.25f * 1.25f + 0.25f * 0.25f) * limit;

    printf("limit=%.4f V, vbus/sqrt3=%.4f V\n", (double)limit,
           (double)want_limit);
    printf("at %.3f V at 30 deg: duty %.5f to %.5f, recovered %.4f V, "
           "clipped=%d\n",
           (double)near_limit, (double)lo, (double)hi, (double)va,
           (int)near_clipped);
    printf("at %.2f V asked: recovered %.4f V, clipped=%d\n",
           (double)asked, (double)mag, (int)clipped_hi);

    CHECK_NEAR(limit, want_limit, 1e-5f);
    CHECK(!near_clipped);
    CHECK(lo > -1e-5f);
    CHECK(hi < 1.0f + 1e-5f);
    CHECK(lo < 0.005f);
    CHECK(hi > 0.995f);
    CHECK_NEAR(va, near_limit * cosf(th), 1e-2f);

    CHECK(clipped_hi);
    CHECK_NEAR(mag, limit, 1e-3f);
    return 0;
}

/* The plant must see the volt-seconds that the modulator asked for. */
int svm_duties_reach_the_plant(void)
{
    const float vbus = BUS_NOMINAL_V;
    float duty[3];
    bool clipped = true;
    svm_duties(5.0f, -2.0f, vbus, duty, &clipped);

    sim_reset();
    sim_lock_rotor(true);
    hal_pwm_set(duty[0], duty[1], duty[2]);
    sim_advance_us(1u);

    const sim_state_t s = sim_get_state();
    /* vbeta is not the phase b voltage: beta is (v_b - v_c) / sqrt(3). */
    const float beta = (s.v_b - s.v_c) / SQRT3_F;
    printf("asked alpha 5.000 beta -2.000 V, plant v_a=%.4f v_b=%.4f "
           "v_c=%.4f V\n",
           (double)s.v_a, (double)s.v_b, (double)s.v_c);
    printf("from the plant voltages: alpha %.4f V, beta %.4f V\n",
           (double)s.v_a, (double)beta);

    CHECK(!clipped);
    CHECK_NEAR(s.v_a, 5.0f, 1e-4f);
    CHECK_NEAR(beta, -2.0f, 1e-4f);
    CHECK(fabsf(s.v_a + s.v_b + s.v_c) < 1e-4f);
    return 0;
}

/* Dead time is signed by the current and its common part is removed. */
int dead_time_volts_signed_by_current(void)
{
    const float currents[3] = {2.0f, -1.0f, -1.0f};
    float dv[3];
    svm_dead_time_volts(currents, BUS_NOMINAL_V, DEAD_TIME_NS,
                        (uint32_t)PWM_HZ, dv);

    const float step =
        BUS_NOMINAL_V * (float)DEAD_TIME_NS * 1e-9f * (float)PWM_HZ;
    const float raw[3] = {-step, step, step};
    const float mean = (raw[0] + raw[1] + raw[2]) / 3.0f;

    printf("dead time %.0f ns at %u Hz is %.3f V per phase\n",
           (double)DEAD_TIME_NS, (unsigned)PWM_HZ, (double)step);
    printf("dv = %.4f %.4f %.4f V, sum %.3e V\n",
           (double)dv[0], (double)dv[1], (double)dv[2],
           (double)(dv[0] + dv[1] + dv[2]));

    for (int k = 0; k < 3; k++) {
        CHECK_NEAR(dv[k], raw[k] - mean, 1e-6f);
    }
    CHECK(fabsf(dv[0] + dv[1] + dv[2]) < 1e-6f);
    CHECK(dv[0] < 0.0f);
    CHECK(dv[1] > 0.0f);

    /* No current, no dead time voltage. */
    const float zero[3] = {0.0f, 0.0f, 0.0f};
    float dz[3];
    svm_dead_time_volts(zero, BUS_NOMINAL_V, DEAD_TIME_NS,
                        (uint32_t)PWM_HZ, dz);
    CHECK(fabsf(dz[0]) < 1e-9f);
    CHECK(fabsf(dz[1]) < 1e-9f);
    CHECK(fabsf(dz[2]) < 1e-9f);
    return 0;
}

/* Dead time moves the line to line voltage against the current. */
int dead_time_moves_line_voltage(void)
{
    sim_reset();
    sim_lock_rotor(true);
    hal_pwm_set(0.55f, 0.45f, 0.50f);
    sim_advance_us(200u);
    const sim_state_t plain = sim_get_state();

    sim_reset();
    sim_lock_rotor(true);
    sim_set_dead_time_ns(DEAD_TIME_NS);
    hal_pwm_set(0.55f, 0.45f, 0.50f);
    sim_advance_us(200u);
    const sim_state_t dt = sim_get_state();

    float want[3];
    const float currents[3] = {dt.ia, dt.ib, dt.ic};
    svm_dead_time_volts(currents, BUS_NOMINAL_V, DEAD_TIME_NS,
                        (uint32_t)PWM_HZ, want);

    const float vab_plain = plain.v_a - plain.v_b;
    const float vab_dt = dt.v_a - dt.v_b;

    printf("ia=%.3f ib=%.3f ic=%.3f A\n",
           (double)dt.ia, (double)dt.ib, (double)dt.ic);
    printf("dead time volts %.4f %.4f %.4f V, sum %.3e V\n",
           (double)dt.dead_time_v_a, (double)dt.dead_time_v_b,
           (double)dt.dead_time_v_c,
           (double)(dt.dead_time_v_a + dt.dead_time_v_b +
                    dt.dead_time_v_c));
    printf("v_ab without %.5f V, with %.5f V, change %.5f V\n",
           (double)vab_plain, (double)vab_dt, (double)(vab_dt - vab_plain));

    CHECK(fabsf(dt.dead_time_v_a + dt.dead_time_v_b + dt.dead_time_v_c) <
          1e-6f);
    CHECK_NEAR(dt.dead_time_v_a, want[0], 1e-6f);
    CHECK_NEAR(dt.dead_time_v_b, want[1], 1e-6f);

    /* The phase voltage the plant applied has the dead time part in it. */
    CHECK_NEAR(dt.v_a, plain.v_a + dt.dead_time_v_a, 1e-4f);
    CHECK_NEAR(dt.v_b, plain.v_b + dt.dead_time_v_b, 1e-4f);
    CHECK(fabsf(dt.v_a + dt.v_b + dt.v_c) < 1e-4f);

    /* ia is positive and ib is negative, so the a to b voltage falls. */
    CHECK(vab_dt < vab_plain);
    CHECK_NEAR(vab_dt - vab_plain, want[0] - want[1], 1e-4f);
    return 0;
}
