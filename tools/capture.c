/*
 * Capture model output for the figures in docs/images.
 *
 * Three runs of the real firmware over the simulator write three CSV files:
 *
 *   speed_step.csv  1000 rpm reference through the drive, then a 0.02 N m
 *                   load step at 40 ms, one row per 20 kHz period.
 *   fault_trip.csv  locked rotor with an 8 A current demand on a 6.0 A trip.
 *                   The rows are the telemetry records replayed oldest first.
 *   brake_stop.csv  1000 rpm, then a 25.0 V bus on a 24.0 V trip. The rows
 *                   show the brake current that the disabled outputs make.
 *
 * The output is a model result, not a bench measurement. tools/make_visuals.py
 * reads these files and draws the SVG figures.
 *
 * Usage: bldc_capture <output-directory>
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

#define PERIOD_US (1000000u / (uint32_t)PWM_HZ)
#define PERIOD_MS (1000.0f / (float)PWM_HZ)
#define TWO_PI_CAPTURE_F 6.28318530717958647692f
#define LOG_RECORDS ((uint16_t)TELEMETRY_RECORDS)
#define PATH_LEN 512u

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

static float peak_current(const sim_state_t *state)
{
    float peak = fabsf(state->ia);
    if (fabsf(state->ib) > peak) {
        peak = fabsf(state->ib);
    }
    if (fabsf(state->ic) > peak) {
        peak = fabsf(state->ic);
    }
    return peak;
}

static float speed_rpm(const sim_state_t *state)
{
    return state->omega_mech * 60.0f / TWO_PI_CAPTURE_F;
}

static int open_csv(FILE **file, const char *outdir, const char *name)
{
    char path[PATH_LEN];
    const int n = snprintf(path, sizeof(path), "%s/%s", outdir, name);
    if (n < 0 || (size_t)n >= sizeof(path)) {
        fprintf(stderr, "capture: output path is too long\n");
        return 1;
    }
    *file = fopen(path, "w");
    if (*file == NULL) {
        fprintf(stderr, "capture: cannot write %s\n", path);
        return 1;
    }
    return 0;
}

static int capture_speed_step(const char *outdir, const drive_config_t *config)
{
    sim_reset();
    sim_set_dead_time_ns(DEAD_TIME_NS);

    drive_t drive;
    drive_init(&drive, config, NULL);
    drive_set_speed_rpm(&drive, 1000.0f);
    if (!drive_start(&drive)) {
        fprintf(stderr, "capture: the speed run refused to start\n");
        return 1;
    }

    FILE *file = NULL;
    if (open_csv(&file, outdir, "speed_step.csv") != 0) {
        return 1;
    }
    fprintf(file,
            "period,time_ms,speed_rpm,ref_rpm,iq_a,peak_current_a\n");

    double sum = 0.0;
    uint32_t counted = 0u;
    float worst = 0.0f;
    float peak_speed = 0.0f;
    float peak_i = 0.0f;
    float low_after_load = 1.0e9f;

    for (uint32_t k = 0u; k < 1600u; k++) {
        if (k == 800u) {
            sim_set_load_nm(0.02f);
        }
        const bool running = drive_step(&drive);
        sim_advance_us(PERIOD_US);
        if (!running) {
            fprintf(stderr, "capture: the speed run stopped at period %u\n",
                    (unsigned)k);
            fclose(file);
            return 1;
        }
        const sim_state_t state = sim_get_state();
        const float rpm = speed_rpm(&state);
        const float peak = peak_current(&state);
        const float iq = drive_iq_a(&drive);
        const float t_ms = (float)(k + 1u) * PERIOD_MS;
        fprintf(file, "%u,%.2f,%.3f,%.1f,%.4f,%.4f\n", (unsigned)k, (double)t_ms,
                (double)rpm, 1000.0, (double)iq, (double)peak);

        if (rpm > peak_speed) {
            peak_speed = rpm;
        }
        if (peak > peak_i) {
            peak_i = peak;
        }
        if (k >= 800u && rpm < low_after_load) {
            low_after_load = rpm;
        }
        if (k >= 1200u) {
            const float error = fabsf(rpm - 1000.0f);
            sum += (double)rpm;
            if (error > worst) {
                worst = error;
            }
            counted++;
        }
    }
    fclose(file);

    const float mean = (float)(sum / (double)counted);
    printf("speed step: mean %.2f rpm, worst %.2f rpm over %u periods from "
           "60 ms, peak %.2f rpm, lowest after load %.2f rpm, peak phase "
           "current %.2f A\n",
           (double)mean, (double)worst, (unsigned)counted, (double)peak_speed,
           (double)low_after_load, (double)peak_i);
    return 0;
}

static int capture_fault_trip(const char *outdir, const drive_config_t *config)
{
    static telemetry_frame_t frames[LOG_RECORDS];
    recorder_t recorder;
    recorder_init(&recorder, frames, LOG_RECORDS);

    drive_config_t faulted = *config;
    faulted.current_limit_a = 8.0f;

    sim_reset();
    sim_set_dead_time_ns(DEAD_TIME_NS);
    sim_lock_rotor(true);

    drive_t drive;
    drive_init(&drive, &faulted, &recorder);
    drive_set_speed_rpm(&drive, 1000.0f);
    if (!drive_start(&drive)) {
        fprintf(stderr, "capture: the locked rotor run refused to start\n");
        return 1;
    }

    uint32_t trip_period = UINT32_MAX;
    for (uint32_t k = 0u; k < 2000u; k++) {
        const bool running = drive_step(&drive);
        sim_advance_us(PERIOD_US);
        if (!running) {
            trip_period = drive_fault_period(&drive);
            break;
        }
    }
    if (trip_period == UINT32_MAX) {
        fprintf(stderr, "capture: the locked rotor run did not trip\n");
        return 1;
    }

    /* Keep recording after the trip, so the window shows the current decay. */
    for (uint32_t k = 0u; k < 32u; k++) {
        (void)drive_step(&drive);
        sim_advance_us(PERIOD_US);
    }

    FILE *file = NULL;
    if (open_csv(&file, outdir, "fault_trip.csv") != 0) {
        return 1;
    }
    fprintf(file, "period,time_ms,ia_ma,ib_ma,ic_ma,peak_current_ma,mode,"
                  "faults,pwm_on\n");

    const uint16_t count = recorder_count(&recorder);
    for (uint16_t i = 0u; i < count; i++) {
        const telemetry_frame_t *frame = recorder_at(&recorder, i);
        if (frame == NULL) {
            fclose(file);
            return 1;
        }
        int32_t peak = frame->ia_ma;
        const int32_t values[3] = {frame->ia_ma, frame->ib_ma, frame->ic_ma};
        for (int j = 0; j < 3; j++) {
            const int32_t value = (values[j] < 0) ? -values[j] : values[j];
            if (value > peak) {
                peak = value;
            }
        }
        const int pwm_on =
            ((frame->flags & (uint8_t)TELEMETRY_PWM_ON) != 0u) ? 1 : 0;
        const float t_ms = (float)i * PERIOD_MS;
        fprintf(file, "%u,%.2f,%d,%d,%d,%d,%u,%u,%d\n", (unsigned)i,
                (double)t_ms, (int)frame->ia_ma, (int)frame->ib_ma,
                (int)frame->ic_ma, (int)peak, (unsigned)frame->mode,
                (unsigned)frame->faults, pwm_on);
    }
    fclose(file);

    replay_summary_t summary;
    replay_summary(&recorder, &summary);
    printf("fault trip: period %u (%.2f ms), %u records, peak current %d mA, "
           "first fault record %u, bits 0x%02x\n",
           (unsigned)trip_period, (double)((float)trip_period * PERIOD_MS),
           (unsigned)summary.frames, (int)summary.peak_current_ma,
           (unsigned)summary.first_fault_index, (unsigned)summary.first_fault);
    return 0;
}

static int capture_brake_stop(const char *outdir, const drive_config_t *config)
{
    sim_reset();
    sim_set_dead_time_ns(DEAD_TIME_NS);

    drive_t drive;
    drive_init(&drive, config, NULL);
    drive_set_speed_rpm(&drive, 1000.0f);
    if (!drive_start(&drive)) {
        fprintf(stderr, "capture: the brake run refused to start\n");
        return 1;
    }

    FILE *file = NULL;
    if (open_csv(&file, outdir, "brake_stop.csv") != 0) {
        return 1;
    }
    fprintf(file,
            "period,time_ms,speed_rpm,peak_current_a,pwm_on,faults\n");

    float brake_peak = 0.0f;
    float speed_at_trip = 0.0f;
    float speed_end = 0.0f;
    uint32_t trip_period = UINT32_MAX;
    uint32_t trip_faults = 0u;

    for (uint32_t k = 0u; k <= 450u; k++) {
        if (k == 400u) {
            sim_set_vbus(25.0f);
        }
        const bool running = drive_step(&drive);
        const sim_state_t state = sim_get_state();
        const float rpm = speed_rpm(&state);
        const float peak = peak_current(&state);
        const int pwm_on = drive_pwm_on(&drive) ? 1 : 0;
        const uint32_t faults = drive_fault(&drive);
        const float t_ms = (float)k * PERIOD_MS;
        fprintf(file, "%u,%.2f,%.3f,%.4f,%d,0x%02x\n", (unsigned)k,
                (double)t_ms, (double)rpm, (double)peak, pwm_on,
                (unsigned)faults);

        if (k < 400u && !running) {
            fprintf(stderr, "capture: the brake run stopped early at %u\n",
                    (unsigned)k);
            fclose(file);
            return 1;
        }
        if (k == 400u) {
            if (running) {
                fprintf(stderr, "capture: the 25.0 V bus did not trip\n");
                fclose(file);
                return 1;
            }
            trip_period = drive_fault_period(&drive);
            trip_faults = faults;
            speed_at_trip = rpm;
        }
        if (k > 400u) {
            if (peak > brake_peak) {
                brake_peak = peak;
            }
        }
        if (k == 450u) {
            speed_end = rpm;
        }
        sim_advance_us(PERIOD_US);
    }
    fclose(file);

    printf("brake stop: trip on period %u (%.2f ms) with 0x%02x, speed %.2f "
           "rpm at the trip, peak brake current %.2f A, speed %.2f rpm after "
           "50 periods, latch 0x%02x\n",
           (unsigned)trip_period,
           (double)((float)trip_period * PERIOD_MS), (unsigned)trip_faults,
           (double)speed_at_trip, (double)brake_peak, (double)speed_end,
           (unsigned)drive_fault(&drive));
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s <output-directory>\n", argv[0]);
        return 2;
    }
    const drive_config_t config = make_config();
    if (capture_speed_step(argv[1], &config) != 0) {
        return 1;
    }
    if (capture_fault_trip(argv[1], &config) != 0) {
        return 1;
    }
    if (capture_brake_stop(argv[1], &config) != 0) {
        return 1;
    }
    return 0;
}
