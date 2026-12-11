#include "shunt.h"

#include <stddef.h>

float shunt_max_duty(float min_on_ns, uint32_t pwm_hz)
{
    if (min_on_ns <= 0.0f || pwm_hz == 0u) {
        return 1.0f;
    }
    /* The low side is on for (1 - duty) * T, half at each edge of the period. */
    const float needed = 2.0f * min_on_ns * 1e-9f * (float)pwm_hz;
    if (needed >= 1.0f) {
        return 0.0f;
    }
    return 1.0f - needed;
}

bool shunt_window_ok(float duty, float min_on_ns, uint32_t pwm_hz)
{
    if (duty < 0.0f || duty > 1.0f) {
        return false;
    }
    return duty <= shunt_max_duty(min_on_ns, pwm_hz);
}

void shunt_reconstruct(const float raw[3], const float duty[3],
                       float min_on_ns, uint32_t pwm_hz, shunt_frame_t *frame)
{
    if (raw == NULL || duty == NULL || frame == NULL) {
        return;
    }

    uint8_t mask = 0u;
    for (int k = 0; k < 3; k++) {
        if (shunt_window_ok(duty[k], min_on_ns, pwm_hz)) {
            mask |= (uint8_t)(1u << (unsigned)k);
        }
    }

    const unsigned count = (unsigned)((mask & 1u) != 0u) +
                           (unsigned)((mask & 2u) != 0u) +
                           (unsigned)((mask & 4u) != 0u);

    frame->measured = mask;

    /* One good leg is not enough: with a floating neutral there is no third
     * equation, so the whole frame is held. */
    if (count < 2u) {
        frame->complete = false;
        return;
    }

    for (int k = 0; k < 3; k++) {
        if ((mask & (uint8_t)(1u << (unsigned)k)) != 0u) {
            frame->phase[k] = raw[k];
        }
    }

    if (count == 2u) {
        /* The skipped phase comes from the sum. */
        float sum = 0.0f;
        for (int k = 0; k < 3; k++) {
            if ((mask & (uint8_t)(1u << (unsigned)k)) != 0u) {
                sum += raw[k];
            }
        }
        for (int k = 0; k < 3; k++) {
            if ((mask & (uint8_t)(1u << (unsigned)k)) == 0u) {
                frame->phase[k] = -sum;
            }
        }
    }

    frame->complete = true;
}
