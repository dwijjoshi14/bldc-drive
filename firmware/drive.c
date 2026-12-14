#include "drive.h"

#include <math.h>
#include <stddef.h>

#include "hal.h"

#define TWO_PI_F 6.28318530717958647692f
#define RPM_TO_RAD_S (TWO_PI_F / 60.0f)

/* A zero voltage vector is the middle duty on all three legs. */
#define ZERO_DUTY 0.5f

static uint32_t periods_per_tick(uint32_t pwm_hz, uint32_t speed_hz)
{
    if (pwm_hz == 0u || speed_hz == 0u || speed_hz > pwm_hz) {
        return 1u;
    }
    const uint32_t periods = pwm_hz / speed_hz;
    return (periods == 0u) ? 1u : periods;
}

static void outputs_off(drive_t *drive)
{
    drive->duty[0] = ZERO_DUTY;
    drive->duty[1] = ZERO_DUTY;
    drive->duty[2] = ZERO_DUTY;
    hal_pwm_set(ZERO_DUTY, ZERO_DUTY, ZERO_DUTY);
    hal_pwm_enable(false);
    drive->pwm_on = false;
    drive->clipped = false;
}

/* Speed from two angle reads, one period apart. */
static void measure(drive_t *drive)
{
    const float theta = hal_read_angle();
    const float ts_s = 1.0f / (float)drive->config.pwm_hz;
    drive->speed_rad_s =
        speed_from_angle(drive->theta_prev_elec, theta, ts_s,
                         drive->config.pole_pairs);
    drive->theta_prev_elec = theta;
}

static void sample_conditions(drive_t *drive, const float current[3],
                              bool demand_at_limit)
{
    (void)protect_step(&drive->protect, current, hal_read_vbus(),
                       hal_read_temp(), drive->speed_rad_s / RPM_TO_RAD_S,
                       demand_at_limit);
}

static void record_frame(drive_t *drive, const float current[3],
                         bool demand_at_limit)
{
    if (drive->recorder == NULL) {
        return;
    }
    uint8_t flags = 0u;
    if (demand_at_limit) {
        flags |= (uint8_t)TELEMETRY_AT_LIMIT;
    }
    if (drive->pwm_on) {
        flags |= (uint8_t)TELEMETRY_PWM_ON;
    }
    if (drive->clipped) {
        flags |= (uint8_t)TELEMETRY_CLIPPED;
    }
    telemetry_frame_t frame;
    telemetry_frame_fill(&frame, current, drive->iq_ref,
                         drive->speed_rad_s / RPM_TO_RAD_S, hal_read_vbus(),
                         hal_read_temp(), drive->duty, (uint8_t)drive->mode,
                         protect_latched(&drive->protect), flags);
    (void)recorder_push(drive->recorder, &frame);
}

void drive_init(drive_t *drive, const drive_config_t *config,
                recorder_t *recorder)
{
    if (drive == NULL || config == NULL) {
        return;
    }
    drive->config = *config;
    const float tick_s =
        (float)periods_per_tick(config->pwm_hz, config->speed_hz) /
        (float)config->pwm_hz;

    current_loop_init(&drive->current, config->current_kp, config->current_ki,
                      1.0f / (float)config->pwm_hz);
    current_loop_set_dead_time(&drive->current, config->dead_time_ns,
                               config->pwm_hz, config->dead_time_comp);
    speed_loop_init(&drive->speed, config->speed_kp, config->speed_ki, tick_s,
                    config->current_limit_a);
    protect_init(&drive->protect, &config->limits,
                 (1000000u / config->pwm_hz));

    drive->recorder = recorder;
    drive->periods_per_tick =
        periods_per_tick(config->pwm_hz, config->speed_hz);
    drive->mode = DRIVE_IDLE;
    drive->speed_ref_rad_s = 0.0f;
    drive->speed_rad_s = 0.0f;
    drive->iq_ref = 0.0f;
    drive->theta_prev_elec = hal_read_angle();
    drive->period = 0u;
    drive->limited_ticks = 0u;
    drive->fault_period = UINT32_MAX;
    drive->faults = 0u;
    outputs_off(drive);
}

bool drive_start(drive_t *drive)
{
    if (drive == NULL) {
        return false;
    }
    /* Sample first: a raised condition refuses the clear and the start. */
    float current[3];
    hal_read_currents(&current[0], &current[1], &current[2]);
    sample_conditions(drive, current, false);

    if (!protect_clear(&drive->protect)) {
        drive->mode = DRIVE_FAULT;
        drive->iq_ref = 0.0f;
        outputs_off(drive);
        return false;
    }

    current_loop_reset(&drive->current);
    speed_loop_reset(&drive->speed);
    drive->theta_prev_elec = hal_read_angle();
    drive->speed_rad_s = 0.0f;
    drive->iq_ref = 0.0f;
    drive->period = 0u;
    drive->limited_ticks = 0u;
    drive->fault_period = UINT32_MAX;
    drive->faults = 0u;
    drive->duty[0] = ZERO_DUTY;
    drive->duty[1] = ZERO_DUTY;
    drive->duty[2] = ZERO_DUTY;
    drive->clipped = false;
    hal_pwm_set(ZERO_DUTY, ZERO_DUTY, ZERO_DUTY);
    hal_pwm_enable(true);
    drive->pwm_on = true;
    drive->mode = DRIVE_RUNNING;
    return true;
}

void drive_stop(drive_t *drive)
{
    if (drive == NULL) {
        return;
    }
    outputs_off(drive);
    drive->iq_ref = 0.0f;
    drive->mode = DRIVE_IDLE;
}

bool drive_clear(drive_t *drive)
{
    if (drive == NULL) {
        return false;
    }
    float current[3];
    hal_read_currents(&current[0], &current[1], &current[2]);
    sample_conditions(drive, current, false);
    outputs_off(drive);
    drive->iq_ref = 0.0f;

    if (!protect_clear(&drive->protect)) {
        drive->mode = DRIVE_FAULT;
        return false;
    }
    drive->mode = DRIVE_IDLE;
    return true;
}

void drive_set_speed_rpm(drive_t *drive, float rpm)
{
    if (drive == NULL) {
        return;
    }
    drive->speed_ref_rad_s = rpm * RPM_TO_RAD_S;
}

bool drive_step(drive_t *drive)
{
    if (drive == NULL) {
        return false;
    }

    float current[3];
    hal_read_currents(&current[0], &current[1], &current[2]);
    measure(drive);

    if (drive->mode != DRIVE_RUNNING) {
        /* Outputs are off. Keep the conditions current so a clear can be
         * judged, and record the period like any other. */
        sample_conditions(drive, current, false);
        record_frame(drive, current, false);
        drive->period++;
        return false;
    }

    if ((drive->period % drive->periods_per_tick) == 0u) {
        if (speed_loop_step(&drive->speed, drive->speed_ref_rad_s,
                            drive->speed_rad_s, &drive->iq_ref)) {
            drive->limited_ticks++;
        }
    }

    const bool at_limit =
        fabsf(drive->iq_ref) >= (drive->config.current_limit_a - 1e-3f);
    if (protect_step(&drive->protect, current, hal_read_vbus(),
                     hal_read_temp(), drive->speed_rad_s / RPM_TO_RAD_S,
                     at_limit)) {
        /* The fault stops the drive in this period, before a new duty. */
        drive->mode = DRIVE_FAULT;
        drive->fault_period = drive->period;
        drive->faults++;
        drive->iq_ref = 0.0f;
        outputs_off(drive);
        record_frame(drive, current, at_limit);
        drive->period++;
        return false;
    }

    drive->clipped = current_loop_step(&drive->current, 0.0f, drive->iq_ref,
                                       current, hal_read_angle(),
                                       hal_read_vbus(), drive->duty);
    hal_pwm_set(drive->duty[0], drive->duty[1], drive->duty[2]);
    record_frame(drive, current, at_limit);
    drive->period++;
    return true;
}

drive_mode_t drive_mode(const drive_t *drive)
{
    return (drive == NULL) ? DRIVE_IDLE : drive->mode;
}

bool drive_pwm_on(const drive_t *drive)
{
    return (drive != NULL) && drive->pwm_on;
}

uint32_t drive_fault(const drive_t *drive)
{
    return (drive == NULL) ? (uint32_t)PROTECT_NONE
                           : protect_latched(&drive->protect);
}

uint32_t drive_fault_period(const drive_t *drive)
{
    return (drive == NULL) ? UINT32_MAX : drive->fault_period;
}

float drive_speed_rpm(const drive_t *drive)
{
    return (drive == NULL) ? 0.0f : drive->speed_rad_s / RPM_TO_RAD_S;
}

float drive_iq_a(const drive_t *drive)
{
    return (drive == NULL) ? 0.0f : drive->iq_ref;
}

void drive_duty(const drive_t *drive, float duty[3])
{
    if (duty == NULL) {
        return;
    }
    if (drive == NULL) {
        duty[0] = 0.0f;
        duty[1] = 0.0f;
        duty[2] = 0.0f;
        return;
    }
    duty[0] = drive->duty[0];
    duty[1] = drive->duty[1];
    duty[2] = drive->duty[2];
}
