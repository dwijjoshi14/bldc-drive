/*
 * Drive tests: the top level loop, the fault stop, the recorder and the replay.
 *
 * The drive is the firmware. The plant is the stage 1 to stage 5 model, and the
 * protection limits come from params/motor.json. The fault tests make a real
 * fault, not a forged latch: a locked rotor with a current demand above the
 * overcurrent trip, and a bus that steps above the overvoltage trip.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "current_loop.h"
#include "drive.h"
#include "hal.h"
#include "hal_sim.h"
#include "params.h"
#include "protect.h"
#include "speed_loop.h"
#include "telemetry.h"
#include "tests.h"

#define PERIOD_US (1000000u / (uint32_t)PWM_HZ)
#define TWO_PI_TEST_F 6.28318530717958647692f
#define RPM_TO_RAD_S (TWO_PI_TEST_F / 60.0f)
#define LOG_RECORDS ((uint16_t)TELEMETRY_RECORDS)

static protect_limits_t make_limits(void)
{
    protect_limits_t limits;
    limits.overcurrent_a = PROTECT_OVERCURRENT_A;
    limits.overvoltage_v = PROTECT_OVERVOLTAGE_V;
    limits.overvoltage_clear_v = PROTECT_OVERVOLTAGE_CLEAR_V;
    limits.undervoltage_v = PROTECT_UNDERVOLTAGE_V;
    limits.undervoltage_clear_v = PROTECT_UNDERVOLTAGE_CLEAR_V;
    limits.overtemperature_c = PROTECT_OVERTEMP_C;
    limits.overtemperature_clear_c = PROTECT_OVERTEMP_CLEAR_C;
    limits.stall_rpm = PROTECT_STALL_RPM;
    limits.overcurrent_ms = (uint32_t)PROTECT_OVERCURRENT_MS;
    limits.stall_ms = (uint32_t)PROTECT_STALL_MS;
    return limits;
}

static drive_config_t make_config(void)
{
    drive_config_t config;
    current_loop_gains(PHASE_R_OHM, PHASE_L_H, CURRENT_LOOP_HZ,
                       &config.current_kp, &config.current_ki);
    speed_loop_gains(INERTIA_KG_M2, KT_NM_PER_A, SPEED_LOOP_BW_HZ,
                     &config.speed_kp, &config.speed_ki);
    config.current_limit_a = CURRENT_LIMIT_A;
    config.pole_pairs = POLE_PAIRS;
    config.pwm_hz = PWM_HZ;
    config.speed_hz = SPEED_LOOP_HZ;
    config.dead_time_ns = DEAD_TIME_NS;
    config.dead_time_comp = true;
    config.limits = make_limits();
    return config;
}

static float peak_current(void)
{
    float ia = 0.0f;
    float ib = 0.0f;
    float ic = 0.0f;
    hal_read_currents(&ia, &ib, &ic);
    return fmaxf(fabsf(ia), fmaxf(fabsf(ib), fabsf(ic)));
}

static void run(drive_t *drive, uint32_t periods)
{
    for (uint32_t k = 0u; k < periods; k++) {
        (void)drive_step(drive);
        sim_advance_us(PERIOD_US);
    }
}

/*
 * A speed reference through the whole drive: idle, start, run, hold. The
 * numbers are the stage 4 step, with protection and the recorder in the path.
 */
int drive_runs_a_speed_reference(void)
{
    const drive_config_t config = make_config();
    sim_reset();
    sim_set_dead_time_ns(DEAD_TIME_NS);

    drive_t drive;
    drive_init(&drive, &config, NULL);
    drive_set_speed_rpm(&drive, 1000.0f);

    CHECK(drive_mode(&drive) == DRIVE_IDLE);
    CHECK(!drive_pwm_on(&drive));
    CHECK(!sim_pwm_enabled());
    CHECK(drive_start(&drive));
    CHECK(drive_mode(&drive) == DRIVE_RUNNING);
    CHECK(drive_pwm_on(&drive));
    CHECK(sim_pwm_enabled());

    double sum = 0.0;
    float worst = 0.0f;
    uint32_t counted = 0u;
    for (uint32_t k = 0u; k < 1600u; k++) {
        if (!drive_step(&drive)) {
            printf("FAIL: the drive stopped at period %u\n", (unsigned)k);
            return 1;
        }
        sim_advance_us(PERIOD_US);
        if (k >= 1200u) {
            const float rpm = drive_speed_rpm(&drive);
            sum += (double)rpm;
            const float error = fabsf(rpm - 1000.0f);
            if (error > worst) {
                worst = error;
            }
            counted++;
        }
    }

    const float mean = (float)(sum / (double)counted);
    printf("1000 rpm through the drive: mean %.2f rpm, worst error %.2f rpm "
           "over %u periods, mode %u, fault 0x%02x\n",
           (double)mean, (double)worst, (unsigned)counted,
           (unsigned)drive_mode(&drive), (unsigned)drive_fault(&drive));

    CHECK_NEAR(mean, 1000.0f, 10.0f);
    CHECK(worst < 30.0f);
    CHECK(drive_mode(&drive) == DRIVE_RUNNING);
    CHECK(drive_pwm_on(&drive));
    CHECK(drive_fault(&drive) == (uint32_t)PROTECT_NONE);
    CHECK(peak_current() < PROTECT_OVERCURRENT_A);
    return 0;
}

/*
 * The recorder gets one record per period, oldest first, and the newest record
 * holds the measurements of the period that just ran.
 */
int drive_records_every_period(void)
{
    static telemetry_frame_t frames[LOG_RECORDS];
    recorder_t recorder;
    recorder_init(&recorder, frames, LOG_RECORDS);

    const drive_config_t config = make_config();
    sim_reset();
    sim_set_dead_time_ns(DEAD_TIME_NS);

    drive_t drive;
    drive_init(&drive, &config, &recorder);
    drive_set_speed_rpm(&drive, 1000.0f);
    CHECK(drive_start(&drive));
    run(&drive, 100u);

    CHECK(recorder_count(&recorder) == 100u);
    CHECK(recorder_dropped(&recorder) == 0u);
    CHECK(!recorder_full(&recorder));
    CHECK(recorder_at(&recorder, 100u) == NULL);

    const telemetry_frame_t *first = recorder_at(&recorder, 0u);
    const telemetry_frame_t *last = recorder_at(&recorder, 99u);
    CHECK(first != NULL);
    CHECK(last != NULL);

    float duty[3];
    drive_duty(&drive, duty);
    printf("100 periods: %u records, first speed %d rpm, last speed %d rpm "
           "(drive %.2f rpm), last iq %.3f A, duty %d %d %d per mille\n",
           (unsigned)recorder_count(&recorder), (int)first->speed_rpm,
           (int)last->speed_rpm, (double)drive_speed_rpm(&drive),
           (double)(0.001f * (float)last->iq_ma), (int)last->duty_a_pm,
           (int)last->duty_b_pm, (int)last->duty_c_pm);

    /* The first record is the first period, before the plant has moved. */
    CHECK(first->speed_rpm == 0);
    CHECK(first->mode == (uint8_t)DRIVE_RUNNING);
    CHECK((first->flags & (uint8_t)TELEMETRY_PWM_ON) != 0u);
    CHECK(first->faults == 0u);

    CHECK(last->mode == (uint8_t)DRIVE_RUNNING);
    CHECK((last->flags & (uint8_t)TELEMETRY_PWM_ON) != 0u);
    CHECK(last->faults == 0u);
    CHECK_NEAR((float)last->speed_rpm, drive_speed_rpm(&drive), 1.0f);
    CHECK_NEAR(0.001f * (float)last->iq_ma, drive_iq_a(&drive), 0.002f);
    CHECK_NEAR(0.001f * (float)last->duty_a_pm, duty[0], 0.001f);
    CHECK_NEAR(0.001f * (float)last->duty_b_pm, duty[1], 0.001f);
    CHECK_NEAR(0.001f * (float)last->duty_c_pm, duty[2], 0.001f);
    CHECK_NEAR(0.01f * (float)last->vbus_cv, BUS_NOMINAL_V, 0.01f);
    CHECK_NEAR(0.1f * (float)last->temp_c10, 25.0f, 0.1f);
    return 0;
}

/*
 * A real overcurrent stops the drive in the period it trips: the vector goes to
 * zero, the outputs are disabled, and no new duty reaches the plant.
 *
 * The current limit is set to 8 A on purpose, above the 6 A trip. With the 5 A
 * limit the loop holds 5 A and the overcurrent path never runs. An 8 A limit is
 * the fault a wrong parameter, or a short the loop cannot follow, gives.
 */
int drive_stops_the_pwm_on_a_fault(void)
{
    drive_config_t config = make_config();
    config.current_limit_a = 8.0f;

    sim_reset();
    sim_set_dead_time_ns(DEAD_TIME_NS);
    sim_lock_rotor(true);

    drive_t drive;
    drive_init(&drive, &config, NULL);
    drive_set_speed_rpm(&drive, 1000.0f);
    CHECK(drive_start(&drive));

    uint32_t k = 0u;
    for (; k < 2000u; k++) {
        const bool running = drive_step(&drive);
        sim_advance_us(PERIOD_US);
        if (!running) {
            break;
        }
    }

    float duty[3];
    drive_duty(&drive, duty);
    const sim_state_t plant = sim_get_state();
    printf("locked rotor, 8.0 A demand: tripped on period %u with 0x%02x, "
           "mode %u, PWM %d, duties %.3f %.3f %.3f\n",
           (unsigned)drive_fault_period(&drive), (unsigned)drive_fault(&drive),
           (unsigned)drive_mode(&drive), (int)drive_pwm_on(&drive),
           (double)duty[0], (double)duty[1], (double)duty[2]);

    CHECK(k < 2000u);
    CHECK(k < 100u);
    CHECK(drive_mode(&drive) == DRIVE_FAULT);
    CHECK(!drive_pwm_on(&drive));
    CHECK(!plant.pwm_enabled);
    CHECK(!sim_pwm_enabled());
    CHECK(drive_fault(&drive) == (uint32_t)PROTECT_OVERCURRENT);
    CHECK_NEAR(duty[0], 0.5f, 1e-6f);
    CHECK_NEAR(duty[1], 0.5f, 1e-6f);
    CHECK_NEAR(duty[2], 0.5f, 1e-6f);
    CHECK_NEAR(plant.duty_a, 0.5f, 1e-6f);
    CHECK(peak_current() > PROTECT_OVERCURRENT_A);

    /* The outputs are off, so the current decays and the drive stays stopped. */
    run(&drive, 100u);
    const float after = peak_current();
    printf("100 periods later: peak current %.3f A, mode %u, PWM %d, "
           "latched 0x%02x\n",
           (double)after, (unsigned)drive_mode(&drive),
           (int)drive_pwm_on(&drive), (unsigned)drive_fault(&drive));

    CHECK(after < 0.2f);
    CHECK(drive_mode(&drive) == DRIVE_FAULT);
    CHECK(!drive_pwm_on(&drive));
    CHECK(drive_fault(&drive) == (uint32_t)PROTECT_OVERCURRENT);
    return 0;
}

/*
 * A fault holds the outputs off until a clear, and a clear needs the condition
 * gone. The drive never goes from a fault back to running by itself.
 */
int drive_holds_the_pwm_off_while_the_fault_is_present(void)
{
    const drive_config_t config = make_config();
    sim_reset();
    sim_set_dead_time_ns(DEAD_TIME_NS);

    drive_t drive;
    drive_init(&drive, &config, NULL);
    drive_set_speed_rpm(&drive, 1000.0f);
    CHECK(drive_start(&drive));
    run(&drive, 400u);
    CHECK(drive_mode(&drive) == DRIVE_RUNNING);

    sim_set_vbus(25.0f);
    CHECK(!drive_step(&drive));
    CHECK(drive_mode(&drive) == DRIVE_FAULT);
    CHECK(drive_fault(&drive) == (uint32_t)PROTECT_OVERVOLTAGE);
    CHECK(!drive_pwm_on(&drive));
    CHECK(!sim_pwm_enabled());

    /*
     * The bus is still high, so a clear is refused and nothing restarts. The
     * outputs are off, and in this model off means all three low sides on. That
     * shorts the back emf of a shaft still turning at 1000 rpm, so the current
     * passes the overcurrent trip as well. Protection records it, which is
     * right: the brake current is a real fault current.
     */
    const bool cleared_high = drive_clear(&drive);
    float brake_peak = 0.0f;
    for (uint32_t k = 0u; k < 50u; k++) {
        (void)drive_step(&drive);
        sim_advance_us(PERIOD_US);
        const float peak = peak_current();
        if (peak > brake_peak) {
            brake_peak = peak;
        }
    }
    printf("overvoltage trip: clear at 25.0 V returned %d, 50 periods of brake: "
           "peak current %.2f A, mode %u, PWM %d, latched 0x%02x\n",
           (int)cleared_high, (double)brake_peak, (unsigned)drive_mode(&drive),
           (int)drive_pwm_on(&drive), (unsigned)drive_fault(&drive));

    CHECK(!cleared_high);
    CHECK(drive_mode(&drive) == DRIVE_FAULT);
    CHECK(!drive_pwm_on(&drive));
    CHECK(brake_peak > PROTECT_OVERCURRENT_A);
    CHECK((drive_fault(&drive) & (uint32_t)PROTECT_OVERVOLTAGE) != 0u);
    CHECK((drive_fault(&drive) & (uint32_t)PROTECT_OVERCURRENT) != 0u);

    /* The bus is back, so the clear works, and it leaves the drive idle. */
    sim_set_vbus(BUS_NOMINAL_V);
    CHECK(drive_clear(&drive));
    CHECK(drive_mode(&drive) == DRIVE_IDLE);
    CHECK(!drive_pwm_on(&drive));
    CHECK(drive_fault(&drive) == (uint32_t)PROTECT_NONE);
    CHECK(!sim_pwm_enabled());

    /* Idle does not run, and a start is the only way back. */
    CHECK(!drive_step(&drive));
    CHECK(!drive_pwm_on(&drive));
    CHECK(drive_start(&drive));
    CHECK(drive_mode(&drive) == DRIVE_RUNNING);
    CHECK(drive_pwm_on(&drive));
    CHECK(sim_pwm_enabled());
    return 0;
}

/*
 * The recording of a trip replays: the same frames, oldest first, the first
 * fault record is the period the drive stopped on, and the bits match.
 */
int drive_replay_reproduces_the_trip(void)
{
    static telemetry_frame_t frames[LOG_RECORDS];
    recorder_t recorder;
    recorder_init(&recorder, frames, LOG_RECORDS);

    drive_config_t config = make_config();
    config.current_limit_a = 8.0f;

    sim_reset();
    sim_set_dead_time_ns(DEAD_TIME_NS);
    sim_lock_rotor(true);

    drive_t drive;
    drive_init(&drive, &config, &recorder);
    drive_set_speed_rpm(&drive, 1000.0f);
    CHECK(drive_start(&drive));

    for (uint32_t k = 0u; k < 2000u; k++) {
        const bool running = drive_step(&drive);
        sim_advance_us(PERIOD_US);
        if (!running) {
            break;
        }
    }
    CHECK(drive_mode(&drive) == DRIVE_FAULT);

    const uint32_t trip_period = drive_fault_period(&drive);
    CHECK(recorder_count(&recorder) == (uint16_t)(trip_period + 1u));
    CHECK(!recorder_full(&recorder));

    replay_summary_t summary;
    replay_summary(&recorder, &summary);
    printf("trip on period %u: %u records, first fault record %u, bits 0x%02x, "
           "peak current %d mA, peak speed %d rpm\n",
           (unsigned)trip_period, (unsigned)summary.frames,
           (unsigned)summary.first_fault_index, (unsigned)summary.first_fault,
           (int)summary.peak_current_ma, (int)summary.peak_speed_rpm);

    CHECK(summary.frames == recorder_count(&recorder));
    CHECK(summary.first_fault_index == (uint16_t)trip_period);
    CHECK(summary.last_fault_index == (uint16_t)trip_period);
    CHECK(summary.first_fault == (uint8_t)PROTECT_OVERCURRENT);
    CHECK(summary.last_fault == (uint8_t)PROTECT_OVERCURRENT);
    CHECK(summary.peak_current_ma > (int16_t)(PROTECT_OVERCURRENT_A * 1000.0f));

    /* The record before the trip is clean, and the trip record is the fault. */
    const telemetry_frame_t *before = recorder_at(&recorder, (uint16_t)trip_period - 1u);
    CHECK(before != NULL);
    CHECK(before->faults == 0u);
    const telemetry_frame_t *at = recorder_at(&recorder, (uint16_t)trip_period);
    CHECK(at != NULL);
    CHECK(at->faults == (uint8_t)PROTECT_OVERCURRENT);
    CHECK(at->mode == (uint8_t)DRIVE_FAULT);

    /* A walk returns every record, oldest first. */
    replay_t replay;
    replay_start(&replay, &recorder);
    telemetry_frame_t frame;
    uint16_t index = 0u;
    uint32_t first_fault = UINT32_MAX;
    while (replay_next(&replay, &frame)) {
        if (frame.faults != 0u && first_fault == UINT32_MAX) {
            first_fault = index;
        }
        index++;
    }
    CHECK(index == summary.frames);
    CHECK(first_fault == trip_period);
    return 0;
}

/* The ring keeps the newest records, counts the lost ones, and wraps. */
int drive_recorder_ring_keeps_the_newest(void)
{
    telemetry_frame_t frames[4];
    recorder_t recorder;
    recorder_init(&recorder, frames, 4u);
    CHECK(recorder_count(&recorder) == 0u);
    CHECK(recorder_at(&recorder, 0u) == NULL);

    const float duty[3] = {0.5f, 0.5f, 0.5f};
    for (uint16_t i = 0u; i < 6u; i++) {
        const float current[3] = {(float)i, 0.0f, 0.0f};
        telemetry_frame_t frame;
        telemetry_frame_fill(&frame, current, 0.0f, (float)(10 * i),
                             BUS_NOMINAL_V, 25.0f, duty, 1u, 0u, 0u);
        CHECK(recorder_push(&recorder, &frame));
    }

    printf("6 records into 4 slots: count %u, dropped %u, oldest speed %d rpm, "
           "newest speed %d rpm\n",
           (unsigned)recorder_count(&recorder),
           (unsigned)recorder_dropped(&recorder),
           (int)recorder_at(&recorder, 0u)->speed_rpm,
           (int)recorder_at(&recorder, 3u)->speed_rpm);

    CHECK(recorder_count(&recorder) == 4u);
    CHECK(recorder_dropped(&recorder) == 2u);
    CHECK(recorder_full(&recorder));
    CHECK(recorder_at(&recorder, 0u)->speed_rpm == 20);
    CHECK(recorder_at(&recorder, 0u)->ia_ma == 2000);
    CHECK(recorder_at(&recorder, 3u)->speed_rpm == 50);
    CHECK(recorder_at(&recorder, 4u) == NULL);

    recorder_clear(&recorder);
    CHECK(recorder_count(&recorder) == 0u);
    CHECK(recorder_dropped(&recorder) == 0u);
    CHECK(recorder_at(&recorder, 0u) == NULL);
    return 0;
}
