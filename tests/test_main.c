/*
 * One test binary, one ctest entry per test.
 *
 * Run all:      ./bldc_tests
 * Run one:      ./bldc_tests duty_vector_drives_phase_current
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "hal_sim.h"
#include "params.h"

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            return 1;                                                  \
        }                                                              \
    } while (0)

#define CHECK_NEAR(value, want, tol)                                   \
    do {                                                               \
        const float v_ = (value);                                      \
        const float w_ = (want);                                       \
        const float t_ = (tol);                                        \
        if (fabsf(v_ - w_) > t_) {                                     \
            printf("FAIL %s:%d: %s = %.6f, want %.6f +- %.6f\n",       \
                   __FILE__, __LINE__, #value, (double)v_, (double)w_, \
                   (double)t_);                                        \
            return 1;                                                  \
        }                                                              \
    } while (0)

static float phase_voltage(float duty)
{
    /* One phase duty against a floating neutral at the mean duty. */
    return BUS_NOMINAL_V * duty;
}

/* A shared duty vector makes no net voltage, so no current flows. */
static int pwm_zero_average_gives_no_current(void)
{
    sim_reset();
    hal_pwm_set(0.5f, 0.5f, 0.5f);
    sim_advance_us(1000u);

    float ia = 0.0f, ib = 0.0f, ic = 0.0f;
    hal_read_currents(&ia, &ib, &ic);
    printf("ia=%.6f A ib=%.6f A ic=%.6f A\n",
           (double)ia, (double)ib, (double)ic);

    CHECK(fabsf(ia) < 1e-6f);
    CHECK(fabsf(ib) < 1e-6f);
    CHECK(fabsf(ic) < 1e-6f);
    return 0;
}

/* An unbalanced duty vector drives current through the phase resistance. */
static int duty_vector_drives_phase_current(void)
{
    const uint32_t steps = 200u;
    const float t_s = (float)steps * 1e-6f;

    sim_reset();
    sim_lock_rotor(true);
    hal_pwm_set(0.6f, 0.2f, 0.2f);
    sim_advance_us(steps);

    float ia = 0.0f, ib = 0.0f, ic = 0.0f;
    hal_read_currents(&ia, &ib, &ic);

    const float v_a = phase_voltage(0.6f - 1.0f / 3.0f);
    const float tau = PHASE_L_H / PHASE_R_OHM;
    const float want = (v_a / PHASE_R_OHM) * (1.0f - expf(-t_s / tau));
    printf("va=%.3f V tau=%.1f us\n", (double)v_a, (double)(tau * 1e6f));
    printf("ia=%.3f A want=%.3f A ib=%.3f A ic=%.3f A\n",
           (double)ia, (double)want, (double)ib, (double)ic);

    CHECK_NEAR(ia, want, 0.02f * want);
    CHECK_NEAR(ib, -0.5f * ia, 1e-3f);
    CHECK_NEAR(ic, -0.5f * ia, 1e-3f);
    CHECK(fabsf(ia + ib + ic) < 1e-4f);
    return 0;
}

/* With the rotor held, the current rises with the L/R time constant. */
static int electrical_time_constant(void)
{
    const float v_a = phase_voltage(0.6f - 1.0f / 3.0f);
    const float i_final = v_a / PHASE_R_OHM;
    const float tau = PHASE_L_H / PHASE_R_OHM;
    const float target = 0.632f * i_final;

    sim_reset();
    sim_lock_rotor(true);
    hal_pwm_set(0.6f, 0.2f, 0.2f);

    uint32_t us = 0u;
    float ia = 0.0f;
    while (us < 5000u) {
        sim_advance_us(1u);
        us++;
        hal_read_currents(&ia, NULL, NULL);
        if (ia >= target) {
            break;
        }
    }

    printf("L/R=%.1f us measured=%.1f us ia=%.3f A ifinal=%.3f A\n",
           (double)(tau * 1e6f), (double)((float)us),
           (double)ia, (double)i_final);

    CHECK(us < 5000u);
    CHECK_NEAR((float)us, tau * 1e6f, 0.05f * tau * 1e6f);
    return 0;
}

/* The millisecond tick counts from zero and advances with plant time. */
static int millis_tracks_time(void)
{
    sim_reset();
    CHECK(hal_millis() == 0u);
    sim_advance_us(1500u);
    printf("after 1500 us hal_millis()=%u\n", (unsigned)hal_millis());
    CHECK(hal_millis() == 1u);
    return 0;
}

/* The bus the simulator reports is the bus in the parameter file. */
static int bus_voltage_from_params(void)
{
    sim_reset();
    const float v = hal_read_vbus();
    printf("bus=%.3f V nominal=%.3f V\n",
           (double)v, (double)BUS_NOMINAL_V);
    CHECK_NEAR(v, BUS_NOMINAL_V, 1e-6f);
    return 0;
}

typedef struct {
    const char *name;
    int (*fn)(void);
} test_case;

static const test_case TESTS[] = {
    {"pwm_zero_average_gives_no_current", pwm_zero_average_gives_no_current},
    {"duty_vector_drives_phase_current", duty_vector_drives_phase_current},
    {"electrical_time_constant", electrical_time_constant},
    {"millis_tracks_time", millis_tracks_time},
    {"bus_voltage_from_params", bus_voltage_from_params},
};

static const size_t TEST_COUNT = sizeof(TESTS) / sizeof(TESTS[0]);

int main(int argc, char **argv)
{
    if (argc == 1) {
        size_t failed = 0u;
        for (size_t i = 0u; i < TEST_COUNT; i++) {
            printf("[ RUN  ] %s\n", TESTS[i].name);
            if (TESTS[i].fn() != 0) {
                printf("[ FAIL ] %s\n", TESTS[i].name);
                failed++;
            } else {
                printf("[  OK  ] %s\n", TESTS[i].name);
            }
        }
        printf("%zu of %zu tests passed\n", TEST_COUNT - failed, TEST_COUNT);
        return failed == 0u ? 0 : 1;
    }

    for (size_t i = 0u; i < TEST_COUNT; i++) {
        if (strcmp(argv[1], TESTS[i].name) == 0) {
            const int rc = TESTS[i].fn();
            printf("[ %s ] %s\n", rc == 0 ? "  OK  " : " FAIL ", TESTS[i].name);
            return rc;
        }
    }

    printf("no test named %s. Known tests:\n", argv[1]);
    for (size_t i = 0u; i < TEST_COUNT; i++) {
        printf("  %s\n", TESTS[i].name);
    }
    return 2;
}
