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

/* tests/test_loop.c */
int current_loop_tracks_a_step(void);
int current_loop_holds_the_voltage_limit(void);
int dead_time_compensation_cuts_current_error(void);
int loop_runs_on_reconstructed_shunts(void);

/* tests/test_shunt.c */
int shunt_window_limits_top_duty(void);
int shunt_third_phase_from_the_sum(void);
int shunt_holds_when_two_legs_are_high(void);

/* tests/test_hall.c */
int hall_angle_quantised_to_a_sector(void);
int hall_offset_aligns_the_mean(void);
int hall_rejects_an_impossible_state(void);

/* tests/test_speed.c */
int speed_loop_tracks_a_step(void);
int speed_loop_rejects_a_load(void);
int speed_loop_holds_the_current_limit(void);
int speed_measurement_wraps_at_the_turn(void);

/* tests/test_position.c */
int position_loop_holds_an_angle(void);
int position_takes_the_short_way_round(void);

/* tests/test_protect.c */
int protect_trips_on_overcurrent(void);
int protect_trips_on_overvoltage(void);
int protect_trips_on_undervoltage(void);
int protect_trips_on_overtemperature(void);
int protect_trips_on_stall(void);
int protect_latch_holds_until_clear(void);
int protect_holds_a_normal_run(void);

/* tests/test_drive.c */
int drive_runs_a_speed_reference(void);
int drive_records_every_period(void);
int drive_stops_the_pwm_on_a_fault(void);
int drive_holds_the_pwm_off_while_the_fault_is_present(void);
int drive_replay_reproduces_the_trip(void);
int drive_recorder_ring_keeps_the_newest(void);

#endif /* BLDC_TESTS_H */
