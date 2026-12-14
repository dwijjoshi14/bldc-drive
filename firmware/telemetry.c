#include "telemetry.h"

#include <math.h>
#include <stddef.h>

/* A NaN has no integer value. Zero is the only quiet answer. */
static int16_t clamp_i16(float value)
{
    if (!(value == value)) {
        return 0;
    }
    if (value > 32767.0f) {
        return INT16_MAX;
    }
    if (value < -32768.0f) {
        return INT16_MIN;
    }
    return (int16_t)lroundf(value);
}

static int16_t clamp_milli(float value)
{
    return clamp_i16(value * 1000.0f);
}

static int16_t duty_per_mille(float duty)
{
    if (!(duty > 0.0f)) {
        return 0;
    }
    if (duty >= 1.0f) {
        return 1000;
    }
    return (int16_t)lroundf(duty * 1000.0f);
}

void telemetry_frame_fill(telemetry_frame_t *frame, const float current[3],
                          float iq_a, float speed_rpm, float vbus_v,
                          float temp_c, const float duty[3], uint8_t mode,
                          uint32_t faults, uint8_t flags)
{
    if (frame == NULL) {
        return;
    }
    frame->ia_ma = (current == NULL) ? 0 : clamp_milli(current[0]);
    frame->ib_ma = (current == NULL) ? 0 : clamp_milli(current[1]);
    frame->ic_ma = (current == NULL) ? 0 : clamp_milli(current[2]);
    frame->iq_ma = clamp_milli(iq_a);
    frame->speed_rpm = clamp_i16(speed_rpm);
    frame->vbus_cv = clamp_i16(vbus_v * 100.0f);
    frame->temp_c10 = clamp_i16(temp_c * 10.0f);
    frame->duty_a_pm = (duty == NULL) ? 0 : duty_per_mille(duty[0]);
    frame->duty_b_pm = (duty == NULL) ? 0 : duty_per_mille(duty[1]);
    frame->duty_c_pm = (duty == NULL) ? 0 : duty_per_mille(duty[2]);
    frame->mode = mode;
    frame->faults = (uint8_t)(faults & 0xffu);
    frame->flags = flags;
    frame->reserved = 0u;
}

void recorder_init(recorder_t *recorder, telemetry_frame_t *frames,
                   uint16_t capacity)
{
    if (recorder == NULL) {
        return;
    }
    recorder->frames = frames;
    recorder->capacity = (frames == NULL) ? 0u : capacity;
    recorder->head = 0u;
    recorder->count = 0u;
    recorder->dropped = 0u;
}

bool recorder_push(recorder_t *recorder, const telemetry_frame_t *frame)
{
    if (recorder == NULL || frame == NULL || recorder->capacity == 0u) {
        return false;
    }
    recorder->frames[recorder->head] = *frame;
    recorder->head = (uint16_t)((recorder->head + 1u) % recorder->capacity);
    if (recorder->count < recorder->capacity) {
        recorder->count++;
    } else {
        recorder->dropped++;
    }
    return true;
}

void recorder_clear(recorder_t *recorder)
{
    if (recorder == NULL) {
        return;
    }
    recorder->head = 0u;
    recorder->count = 0u;
    recorder->dropped = 0u;
}

uint16_t recorder_count(const recorder_t *recorder)
{
    return (recorder == NULL) ? 0u : recorder->count;
}

uint32_t recorder_dropped(const recorder_t *recorder)
{
    return (recorder == NULL) ? 0u : recorder->dropped;
}

bool recorder_full(const recorder_t *recorder)
{
    return (recorder != NULL) && (recorder->capacity > 0u) &&
           (recorder->count >= recorder->capacity);
}

const telemetry_frame_t *recorder_at(const recorder_t *recorder,
                                     uint16_t index)
{
    if (recorder == NULL || recorder->capacity == 0u || index >= recorder->count) {
        return NULL;
    }
    /* The oldest record sits count places behind the next free slot. */
    const uint16_t oldest =
        (uint16_t)((recorder->head + recorder->capacity - recorder->count) %
                   recorder->capacity);
    const uint16_t slot = (uint16_t)((oldest + index) % recorder->capacity);
    return &recorder->frames[slot];
}

void replay_start(replay_t *replay, const recorder_t *recorder)
{
    if (replay == NULL) {
        return;
    }
    replay->recorder = recorder;
    replay->index = 0u;
}

bool replay_next(replay_t *replay, telemetry_frame_t *frame)
{
    if (replay == NULL || frame == NULL) {
        return false;
    }
    const telemetry_frame_t *next = recorder_at(replay->recorder, replay->index);
    if (next == NULL) {
        return false;
    }
    *frame = *next;
    replay->index++;
    return true;
}

void replay_summary(const recorder_t *recorder, replay_summary_t *summary)
{
    if (summary == NULL) {
        return;
    }
    summary->frames = recorder_count(recorder);
    summary->first_fault_index = 0xffffu;
    summary->last_fault_index = 0xffffu;
    summary->first_fault = 0u;
    summary->last_fault = 0u;
    summary->peak_current_ma = 0;
    summary->peak_speed_rpm = 0;

    for (uint16_t i = 0u; i < summary->frames; i++) {
        const telemetry_frame_t *frame = recorder_at(recorder, i);
        if (frame == NULL) {
            break;
        }
        int16_t peak = frame->ia_ma;
        if (frame->ib_ma > peak) {
            peak = frame->ib_ma;
        }
        if (frame->ic_ma > peak) {
            peak = frame->ic_ma;
        }
        if (-frame->ia_ma > peak) {
            peak = (int16_t)-frame->ia_ma;
        }
        if (-frame->ib_ma > peak) {
            peak = (int16_t)-frame->ib_ma;
        }
        if (-frame->ic_ma > peak) {
            peak = (int16_t)-frame->ic_ma;
        }
        if (peak > summary->peak_current_ma) {
            summary->peak_current_ma = peak;
        }
        const int16_t speed = (frame->speed_rpm < 0) ? (int16_t)-frame->speed_rpm
                                                     : frame->speed_rpm;
        if (speed > summary->peak_speed_rpm) {
            summary->peak_speed_rpm = speed;
        }
        if (frame->faults != 0u) {
            if (summary->first_fault_index == 0xffffu) {
                summary->first_fault_index = i;
                summary->first_fault = frame->faults;
            }
            summary->last_fault_index = i;
            summary->last_fault = frame->faults;
        }
    }
}
