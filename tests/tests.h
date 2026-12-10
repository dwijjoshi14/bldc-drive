/*
 * Shared test harness pieces.
 *
 * One test binary, one ctest entry per test. The checks and the list of test
 * functions live here, so a test file and the runner cannot disagree about a
 * name.
 */
#ifndef BLDC_TESTS_H
#define BLDC_TESTS_H

#include <math.h>
#include <stdio.h>

#define PI_F 3.14159265358979f
#define TWO_PI_F 6.28318530717959f
#define SQRT3_F 1.73205080756888f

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

typedef struct {
    const char *name;
    int (*fn)(void);
} test_case;

/* tests/test_plant.c */
int pwm_zero_average_gives_no_current(void);
int duty_vector_drives_phase_current(void);
int electrical_time_constant(void);
int millis_tracks_time(void);
int bus_voltage_from_params(void);

/* tests/test_svm.c */
int svm_zero_vector_is_mid_duty(void);
int svm_round_trip_volt_seconds(void);
int svm_linear_limit_and_clip(void);
int svm_duties_reach_the_plant(void);
int dead_time_volts_signed_by_current(void);
int dead_time_moves_line_voltage(void);

/* tests/test_sampling.c */
int sampling_point_error_and_thd(void);

#endif /* BLDC_TESTS_H */
