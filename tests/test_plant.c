/*
 * Plant tests: the motor model behind hal.h.
 *
 * These read the same header as the plant, so they are a consistency check on
 * the model, not a validation of it.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>

#include "hal.h"
#include "hal_sim.h"
#include "params.h"
#include "tests.h"

static float phase_voltage(float duty)
{
    /* One phase duty against a floating neutral at the mean duty. */
    return BUS_NOMINAL_V * duty;
}

/* A shared duty vector makes no net voltage, so no current flows. */
int pwm_zero_average_gives_no_current(void)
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
int duty_vector_drives_phase_current(void)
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
int electrical_time_constant(void)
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
int millis_tracks_time(void)
{
    sim_reset();
    CHECK(hal_millis() == 0u);
    sim_advance_us(1500u);
    printf("after 1500 us hal_millis()=%u\n", (unsigned)hal_millis());
    CHECK(hal_millis() == 1u);
    return 0;
}

/* The bus the simulator reports is the bus in the parameter file. */
int bus_voltage_from_params(void)
{
    sim_reset();
    const float v = hal_read_vbus();
    printf("bus=%.3f V nominal=%.3f V\n",
           (double)v, (double)BUS_NOMINAL_V);
    CHECK_NEAR(v, BUS_NOMINAL_V, 1e-6f);
    return 0;
}
