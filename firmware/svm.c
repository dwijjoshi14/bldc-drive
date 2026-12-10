#include "svm.h"

#include <math.h>
#include <stddef.h>

#define SQRT3_OVER_2_F 0.8660254037844386f
#define ONE_OVER_SQRT3_F 0.5773502691896258f

float svm_linear_limit(float vbus)
{
    if (vbus <= 0.0f) {
        return 0.0f;
    }
    return vbus * ONE_OVER_SQRT3_F;
}

void svm_duties(float valpha, float vbeta, float vbus, float duty[3],
                bool *clipped)
{
    if (duty == NULL) {
        return;
    }
    if (vbus <= 0.0f) {
        duty[0] = 0.5f;
        duty[1] = 0.5f;
        duty[2] = 0.5f;
        if (clipped != NULL) {
            *clipped = true;
        }
        return;
    }

    /*
     * Scale the vector down to the limit, so the duty span is at most one. The
     * span is the widest spread of the three phase voltages, which is sqrt(3)
     * times the peak at 30 degrees.
     */
    bool hit = false;
    const float limit = svm_linear_limit(vbus);
    const float mag = sqrtf(valpha * valpha + vbeta * vbeta);
    if (mag > limit) {
        const float scale = limit / mag;
        valpha *= scale;
        vbeta *= scale;
        hit = true;
    }

    const float inv = 1.0f / vbus;
    const float d0 = 0.5f + valpha * inv;
    const float d1 = 0.5f + (-0.5f * valpha + SQRT3_OVER_2_F * vbeta) * inv;
    const float d2 = 0.5f + (-0.5f * valpha - SQRT3_OVER_2_F * vbeta) * inv;

    /* Put the widest duty at 0 and the narrowest at 1. */
    const float dmax = fmaxf(d0, fmaxf(d1, d2));
    const float dmin = fminf(d0, fminf(d1, d2));
    const float shift = 0.5f - 0.5f * (dmax + dmin);

    duty[0] = fminf(fmaxf(d0 + shift, 0.0f), 1.0f);
    duty[1] = fminf(fmaxf(d1 + shift, 0.0f), 1.0f);
    duty[2] = fminf(fmaxf(d2 + shift, 0.0f), 1.0f);

    if (clipped != NULL) {
        *clipped = hit;
    }
}

void svm_volt_seconds(const float duty[3], float vbus, float *valpha,
                      float *vbeta)
{
    const float mean = svm_neutral(duty);
    if (valpha != NULL) {
        *valpha = vbus * (duty[0] - mean);
    }
    if (vbeta != NULL) {
        *vbeta = vbus * (duty[1] - duty[2]) * ONE_OVER_SQRT3_F;
    }
}

float svm_neutral(const float duty[3])
{
    return (duty[0] + duty[1] + duty[2]) / 3.0f;
}

void svm_dead_time_volts(const float currents[3], float vbus,
                         uint32_t dead_time_ns, uint32_t pwm_hz, float out[3])
{
    if (out == NULL) {
        return;
    }
    const float frac = ((float)dead_time_ns * 1e-9f) * (float)pwm_hz;
    const float step = vbus * frac;

    float raw[3];
    for (int k = 0; k < 3; k++) {
        if (currents[k] > 0.0f) {
            raw[k] = -step;
        } else if (currents[k] < 0.0f) {
            raw[k] = step;
        } else {
            raw[k] = 0.0f;
        }
    }

    /* The floating neutral takes the common part. Only the spread is left. */
    const float mean = (raw[0] + raw[1] + raw[2]) / 3.0f;
    out[0] = raw[0] - mean;
    out[1] = raw[1] - mean;
    out[2] = raw[2] - mean;
}
