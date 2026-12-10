/*
 * The sampling study: current error and THD at the centre and at the edge of
 * the control window.
 *
 * The reference is the same voltage vector run through the average voltage
 * plant, which has no ripple. Each sample is compared with the reference at the
 * same instant, so the number is the ripple and nothing else.
 *
 * The 20 kHz ripple sits on harmonic 200 of a 100 Hz cycle, outside the 40
 * harmonics this THD counts. So THD reports the dead time distortion and the
 * current error reports the ripple.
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

#define MEAS_PER_CYCLE 200u
#define MEAS_CYCLES 3u
#define MEAS_N (MEAS_PER_CYCLE * MEAS_CYCLES)
#define MEAS_AMP_V 1.0f
#define MEAS_HZ 100.0f
#define MEAS_MAX_HARMONIC 40u

/*
 * Three electrical cycles of a 100 Hz voltage vector at 1 V peak, rotor held,
 * one PWM period per command. out[n] is what the ADC reports after period n.
 */
static void run_sine(sim_modulation_t mode, sim_sample_point_t point,
                     uint32_t dead_time_ns, float *out)
{
    const float omega = TWO_PI_F * MEAS_HZ;
    const uint32_t period_us = 1000000u / (uint32_t)PWM_HZ;

    sim_reset();
    sim_lock_rotor(true);
    sim_set_dead_time_ns(dead_time_ns);
    sim_set_modulation(mode);
    sim_set_sample_point(point);

    for (uint32_t n = 0u; n < MEAS_N; n++) {
        const float theta = omega * (float)n / (float)PWM_HZ;
        float duty[3];
        bool clipped = false;
        svm_duties(MEAS_AMP_V * cosf(theta), MEAS_AMP_V * sinf(theta),
                   BUS_NOMINAL_V, duty, &clipped);
        hal_pwm_set(duty[0], duty[1], duty[2]);
        sim_advance_us(period_us);
        hal_read_currents(&out[n], NULL, NULL);
    }
}

/* Amplitude of one DFT bin of x, over n samples from index start. */
static double bin_amplitude(const float *x, uint32_t start, uint32_t n,
                            uint32_t h)
{
    double re = 0.0;
    double im = 0.0;
    for (uint32_t k = 0u; k < n; k++) {
        const double a = 6.283185307179586 * (double)h * (double)k / (double)n;
        re += (double)x[start + k] * cos(a);
        im += (double)x[start + k] * sin(a);
    }
    return 2.0 * sqrt(re * re + im * im) / (double)n;
}

/* Total harmonic distortion in percent, harmonics 2 to 40. */
static float thd_percent(const float *x)
{
    const uint32_t start = MEAS_N - MEAS_PER_CYCLE;
    const double h1 = bin_amplitude(x, start, MEAS_PER_CYCLE, 1u);
    if (h1 < 1e-9) {
        return 0.0f;
    }
    double sum = 0.0;
    for (uint32_t h = 2u; h <= MEAS_MAX_HARMONIC; h++) {
        const double a = bin_amplitude(x, start, MEAS_PER_CYCLE, h);
        sum += a * a;
    }
    return (float)(100.0 * sqrt(sum) / h1);
}

static float rms_diff(const float *a, uint32_t ai, const float *b, uint32_t bi,
                      uint32_t n)
{
    double sum = 0.0;
    for (uint32_t k = 0u; k < n; k++) {
        const double d = (double)a[ai + k] - (double)b[bi + k];
        sum += d * d;
    }
    return (float)sqrt(sum / (double)n);
}

int sampling_point_error_and_thd(void)
{
    static float ref[MEAS_N];
    static float centre[MEAS_N];
    static float edge[MEAS_N];
    static float dead[MEAS_N];

    const uint32_t start = MEAS_N - MEAS_PER_CYCLE;
    const uint32_t period_us = 1000000u / (uint32_t)PWM_HZ;

    /* Ripple free reference: the average voltage model, same vector. */
    run_sine(SIM_AVERAGE, SIM_SAMPLE_NONE, 0u, ref);

    /* Switching legs, no dead time, sampled at the centre and at the edge. */
    run_sine(SIM_SWITCHING, SIM_SAMPLE_CENTRE, 0u, centre);
    run_sine(SIM_SWITCHING, SIM_SAMPLE_EDGE, 0u, edge);

    /* Switching legs with dead time, sampled at the centre. */
    run_sine(SIM_SWITCHING, SIM_SAMPLE_CENTRE, DEAD_TIME_NS, dead);

    /*
     * The ripple itself, so the current error has a cause next to it. Half the
     * linear limit on beta, rotor held, one period after the current settles.
     */
    sim_reset();
    sim_lock_rotor(true);
    sim_set_modulation(SIM_SWITCHING);
    float half_duty[3];
    bool half_clipped = false;
    svm_duties(0.0f, 0.5f * svm_linear_limit(BUS_NOMINAL_V), BUS_NOMINAL_V,
               half_duty, &half_clipped);
    hal_pwm_set(half_duty[0], half_duty[1], half_duty[2]);
    sim_advance_us(200u * period_us);
    float lo = 1e9f;
    float hi = -1e9f;
    for (uint32_t k = 0u; k < period_us; k++) {
        sim_advance_us(1u);
        float ia = 0.0f;
        hal_read_currents(&ia, NULL, NULL);
        lo = fminf(lo, ia);
        hi = fmaxf(hi, ia);
    }

    /*
     * The edge sample sits at the end of the period and compares with the
     * reference for that period. The centre sample is half a period earlier, so
     * it compares with the midpoint of two references. A time miss would show
     * up as a sine phase error of 0.027 A and would hide the effect under test.
     */
    static float ref_mid[MEAS_N];
    ref_mid[0] = ref[0];
    for (uint32_t k = 1u; k < MEAS_N; k++) {
        ref_mid[k] = 0.5f * (ref[k - 1u] + ref[k]);
    }

    const float e_centre =
        rms_diff(centre, start, ref_mid, start, MEAS_PER_CYCLE);
    const float e_edge = rms_diff(edge, start, ref, start, MEAS_PER_CYCLE);
    const float e_dead = rms_diff(dead, start, ref_mid, start, MEAS_PER_CYCLE);

    printf("vector %.2f V peak at %.0f Hz, rotor held, %u periods per cycle\n",
           (double)MEAS_AMP_V, (double)MEAS_HZ, (unsigned)MEAS_PER_CYCLE);
    printf("phase a fundamental %.3f A peak\n",
           (double)bin_amplitude(ref, start, MEAS_PER_CYCLE, 1u));
    printf("phase a ripple at half the limit: %.3f A peak to peak, "
           "mean %.3f A\n",
           (double)(hi - lo), (double)(0.5f * (hi + lo)));
    printf("current error, no dead time: centre %.4f A, edge %.4f A\n",
           (double)e_centre, (double)e_edge);
    printf("current error, dead time %.0f ns at the centre: %.4f A\n",
           (double)DEAD_TIME_NS, (double)e_dead);
    printf("thd, harmonics 2 to %u: centre %.2f %%, edge %.2f %%\n",
           (unsigned)MEAS_MAX_HARMONIC,
           (double)thd_percent(centre), (double)thd_percent(edge));
    printf("thd with dead time at the centre: %.2f %%\n",
           (double)thd_percent(dead));

    /*
     * In this model the centre sample is only a little better than the edge
     * sample, so the first check allows 5 percent the other way. With a centre
     * aligned carrier both instants are moments when all three line voltages
     * are zero, and the model has no switching noise, no gate delay and no ADC
     * settling, so it cannot show the usual reason to sample at the centre.
     * Dead time, by contrast, is far larger than the sampling difference.
     */
    CHECK(hi - lo > 0.01f);
    CHECK(!half_clipped);
    CHECK(e_centre <= 1.05f * e_edge);
    CHECK(e_dead > 10.0f * e_centre);
    CHECK(thd_percent(dead) > thd_percent(centre));
    return 0;
}
