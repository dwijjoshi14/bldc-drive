cmake_minimum_required(VERSION 3.20)
project(bldc_drive LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(BLDC_SANITIZE "Build with address and undefined behaviour sanitizers" OFF)
option(BLDC_WERROR "Treat compiler warnings as errors" ON)

if(BLDC_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer
                      -fno-sanitize-recover=all)
  add_link_options(-fsanitize=address,undefined)
endif()

add_library(bldc_warnings INTERFACE)
target_compile_options(bldc_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow)
if(BLDC_WERROR)
  target_compile_options(bldc_warnings INTERFACE -Werror)
endif()

# The firmware proper: the modulator and the loops. No hardware calls.
add_library(bldc_firmware STATIC
  firmware/svm.c
  firmware/shunt.c
  firmware/current_loop.c
  firmware/hall.c
  firmware/speed_loop.c
  firmware/position_loop.c
  firmware/protect.c
  firmware/telemetry.c
  firmware/drive.c
)
target_include_directories(bldc_firmware PUBLIC firmware)
target_link_libraries(bldc_firmware PUBLIC bldc_warnings m)

# The simulator implements hal.h over a plant model.
add_library(bldc_sim STATIC sim/hal_sim.c)
target_include_directories(bldc_sim PUBLIC sim)
target_link_libraries(bldc_sim PUBLIC bldc_firmware m)

# Capture model output as CSV for the figures in docs/images.
add_executable(bldc_capture tools/capture.c)
target_link_libraries(bldc_capture PRIVATE bldc_sim bldc_warnings)

enable_testing()

add_executable(bldc_tests
  tests/test_main.c
  tests/test_plant.c
  tests/test_svm.c
  tests/test_sampling.c
  tests/test_loop.c
  tests/test_shunt.c
  tests/test_hall.c
  tests/test_speed.c
  tests/test_position.c
  tests/test_protect.c
  tests/test_drive.c
)
target_link_libraries(bldc_tests PRIVATE bldc_sim bldc_warnings)

# One ctest entry per test, so a failure names the test.
set(BLDC_TESTS
  pwm_zero_average_gives_no_current
  duty_vector_drives_phase_current
  electrical_time_constant
  millis_tracks_time
  bus_voltage_from_params
  svm_zero_vector_is_mid_duty
  svm_round_trip_volt_seconds
  svm_linear_limit_and_clip
  svm_duties_reach_the_plant
  dead_time_volts_signed_by_current
  dead_time_moves_line_voltage
  sampling_point_error_and_thd
  shunt_window_limits_top_duty
  shunt_third_phase_from_the_sum
  shunt_holds_when_two_legs_are_high
  current_loop_tracks_a_step
  current_loop_holds_the_voltage_limit
  dead_time_compensation_cuts_current_error
  loop_runs_on_reconstructed_shunts
  hall_angle_quantised_to_a_sector
  hall_offset_aligns_the_mean
  hall_rejects_an_impossible_state
  speed_loop_tracks_a_step
  speed_loop_rejects_a_load
  speed_loop_holds_the_current_limit
  speed_measurement_wraps_at_the_turn
  position_loop_holds_an_angle
  position_takes_the_short_way_round
  protect_trips_on_overcurrent
  protect_trips_on_overvoltage
  protect_trips_on_undervoltage
  protect_trips_on_overtemperature
  protect_trips_on_stall
  protect_latch_holds_until_clear
  protect_holds_a_normal_run
  drive_runs_a_speed_reference
  drive_records_every_period
  drive_stops_the_pwm_on_a_fault
  drive_holds_the_pwm_off_while_the_fault_is_present
  drive_replay_reproduces_the_trip
  drive_recorder_ring_keeps_the_newest
)
foreach(test_name IN LISTS BLDC_TESTS)
  add_test(NAME ${test_name} COMMAND bldc_tests ${test_name})
endforeach()

find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
  add_test(NAME params_header_in_sync
           COMMAND ${Python3_EXECUTABLE}
                   ${CMAKE_CURRENT_SOURCE_DIR}/tools/gen_params.py --check)
  # The tuning tool has to agree with the design rules it states.
  add_test(NAME tune_reports_the_gains
           COMMAND ${Python3_EXECUTABLE}
                   ${CMAKE_CURRENT_SOURCE_DIR}/tools/tune.py --check)
  # The figures and their data have to match a fresh capture of the model.
  add_test(NAME visuals_match_the_model
           COMMAND ${Python3_EXECUTABLE}
                   ${CMAKE_CURRENT_SOURCE_DIR}/tools/make_visuals.py --check
                   --capture $<TARGET_FILE:bldc_capture>)
else()
  message(WARNING "python3 not found, the params_header_in_sync test is not registered")
endif()
