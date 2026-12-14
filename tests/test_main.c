/*
 * One test binary, one ctest entry per test.
 *
 * Run all:      ./bldc_tests
 * Run one:      ./bldc_tests svm_round_trip_volt_seconds
 *
 * The tests live in test_plant.c, test_svm.c, test_sampling.c, test_loop.c,
 * test_shunt.c, test_hall.c, test_speed.c, test_position.c, test_protect.c and
 * test_drive.c. This file holds the list and the runner.
 */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "tests.h"

static const test_case TESTS[] = {
    {"pwm_zero_average_gives_no_current", pwm_zero_average_gives_no_current},
    {"duty_vector_drives_phase_current", duty_vector_drives_phase_current},
    {"electrical_time_constant", electrical_time_constant},
    {"millis_tracks_time", millis_tracks_time},
    {"bus_voltage_from_params", bus_voltage_from_params},
    {"svm_zero_vector_is_mid_duty", svm_zero_vector_is_mid_duty},
    {"svm_round_trip_volt_seconds", svm_round_trip_volt_seconds},
    {"svm_linear_limit_and_clip", svm_linear_limit_and_clip},
    {"svm_duties_reach_the_plant", svm_duties_reach_the_plant},
    {"dead_time_volts_signed_by_current", dead_time_volts_signed_by_current},
    {"dead_time_moves_line_voltage", dead_time_moves_line_voltage},
    {"sampling_point_error_and_thd", sampling_point_error_and_thd},
    {"shunt_window_limits_top_duty", shunt_window_limits_top_duty},
    {"shunt_third_phase_from_the_sum", shunt_third_phase_from_the_sum},
    {"shunt_holds_when_two_legs_are_high", shunt_holds_when_two_legs_are_high},
    {"current_loop_tracks_a_step", current_loop_tracks_a_step},
    {"current_loop_holds_the_voltage_limit",
     current_loop_holds_the_voltage_limit},
    {"dead_time_compensation_cuts_current_error",
     dead_time_compensation_cuts_current_error},
    {"loop_runs_on_reconstructed_shunts", loop_runs_on_reconstructed_shunts},
    {"hall_angle_quantised_to_a_sector", hall_angle_quantised_to_a_sector},
    {"hall_offset_aligns_the_mean", hall_offset_aligns_the_mean},
    {"hall_rejects_an_impossible_state", hall_rejects_an_impossible_state},
    {"speed_loop_tracks_a_step", speed_loop_tracks_a_step},
    {"speed_loop_rejects_a_load", speed_loop_rejects_a_load},
    {"speed_loop_holds_the_current_limit",
     speed_loop_holds_the_current_limit},
    {"speed_measurement_wraps_at_the_turn",
     speed_measurement_wraps_at_the_turn},
    {"position_loop_holds_an_angle", position_loop_holds_an_angle},
    {"position_takes_the_short_way_round",
     position_takes_the_short_way_round},
    {"protect_trips_on_overcurrent", protect_trips_on_overcurrent},
    {"protect_trips_on_overvoltage", protect_trips_on_overvoltage},
    {"protect_trips_on_undervoltage", protect_trips_on_undervoltage},
    {"protect_trips_on_overtemperature", protect_trips_on_overtemperature},
    {"protect_trips_on_stall", protect_trips_on_stall},
    {"protect_latch_holds_until_clear", protect_latch_holds_until_clear},
    {"protect_holds_a_normal_run", protect_holds_a_normal_run},
    {"drive_runs_a_speed_reference", drive_runs_a_speed_reference},
    {"drive_records_every_period", drive_records_every_period},
    {"drive_stops_the_pwm_on_a_fault", drive_stops_the_pwm_on_a_fault},
    {"drive_holds_the_pwm_off_while_the_fault_is_present",
     drive_holds_the_pwm_off_while_the_fault_is_present},
    {"drive_replay_reproduces_the_trip", drive_replay_reproduces_the_trip},
    {"drive_recorder_ring_keeps_the_newest",
     drive_recorder_ring_keeps_the_newest},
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
