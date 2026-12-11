#include "current_loop.h"

#include <math.h>
#include <stddef.h>

#include "svm.h"

#define TWO_PI_F 6.28318530717958647692f
#define TWO_PI_OVER_3_F 2.09439510239319549231f
#define SQRT3_OVER_2_F 0.8660254037844386f
#define ONE_OVER_SQRT3_F 0.5773502691896258f
#define TWO_THIRDS_F 0.6666666666666666f

void current_loop_gains(float r_ohm, float l_h, float loop_hz, float *kp,
                        float *ki)
{
    const float wc = TWO_PI_F * loop_hz;
    if (kp != NULL) {
        *kp = l_h * wc;
    }
    if (ki != NULL) {
        *ki = r_ohm * wc;
    }
}

void current_loop_init(current_loop_t *loop, float kp, float ki, float ts_s)
{
    if (loop == NULL) {
        return;
    }
    loop->kp = kp;
    loop->ki = ki;
    loop->ts_s = ts_s;
    loop->integral_d = 0.0f;
    loop->integral_q = 0.0f;
    loop->dead_time_ns = 0u;
    loop->pwm_hz = 0u;
    loop->dead_time_comp = false;
}

void current_loop_reset(current_loop_t *loop)
{
    if (loop == NULL) {
        return;
    }
    loop->integral_d = 0.0f;
    loop->integral_q = 0.0f;
}

void current_loop_set_dead_time(current_loop_t *loop, uint32_t dead_time_ns,
                                uint32_t pwm_hz, bool compensate)
{
    if (loop == NULL) {
        return;
    }
    loop->dead_time_ns = dead_time_ns;
    loop->pwm_hz = pwm_hz;
    loop->dead_time_comp = compensate;
}

void current_loop_dq(const float current[3], float theta_elec, float *id,
                     float *iq)
{
    if (current == NULL) {
        return;
    }
    const float c0 = cosf(theta_elec);
    const float s0 = sinf(theta_elec);
    const float c1 = cosf(theta_elec - TWO_PI_OVER_3_F);
    const float s1 = sinf(theta_elec - TWO_PI_OVER_3_F);
    const float c2 = cosf(theta_elec + TWO_PI_OVER_3_F);
    const float s2 = sinf(theta_elec + TWO_PI_OVER_3_F);

    if (id != NULL) {
        *id = TWO_THIRDS_F * (current[0] * c0 + current[1] * c1 +
                              current[2] * c2);
    }
    if (iq != NULL) {
        *iq = -TWO_THIRDS_F * (current[0] * s0 + current[1] * s1 +
                               current[2] * s2);
    }
}

void current_loop_abc(float vd, float vq, float theta_elec, float v[3])
{
    if (v == NULL) {
        return;
    }
    const float alpha = vd * cosf(theta_elec) - vq * sinf(theta_elec);
    const float beta = vd * sinf(theta_elec) + vq * cosf(theta_elec);
    v[0] = alpha;
    v[1] = -0.5f * alpha + SQRT3_OVER_2_F * beta;
    v[2] = -0.5f * alpha - SQRT3_OVER_2_F * beta;
}

bool current_loop_step(current_loop_t *loop, float id_ref, float iq_ref,
                       const float current[3], float theta_elec, float vbus,
                       float duty[3])
{
    if (loop == NULL || current == NULL || duty == NULL) {
        return false;
    }

    float id = 0.0f;
    float iq = 0.0f;
    current_loop_dq(current, theta_elec, &id, &iq);

    const float ed = id_ref - id;
    const float eq = iq_ref - iq;

    const float vd = loop->kp * ed + loop->integral_d;
    const float vq = loop->kp * eq + loop->integral_q;

    float v[3];
    current_loop_abc(vd, vq, theta_elec, v);

    if (loop->dead_time_comp && loop->dead_time_ns > 0u && vbus > 0.0f) {
        float dv[3];
        svm_dead_time_volts(current, vbus, loop->dead_time_ns, loop->pwm_hz,
                            dv);
        /* The inverter loses dv, so the loop asks for dv more. */
        v[0] -= dv[0];
        v[1] -= dv[1];
        v[2] -= dv[2];
    }

    /* The phase voltages sum to zero, so the neutral is already removed. */
    float valpha = v[0];
    float vbeta = (v[1] - v[2]) * ONE_OVER_SQRT3_F;

    const float limit = svm_linear_limit(vbus);
    const float mag = sqrtf(valpha * valpha + vbeta * vbeta);
    bool saturated = false;
    if (mag > limit && mag > 0.0f) {
        const float scale = limit / mag;
        valpha *= scale;
        vbeta *= scale;
        saturated = true;
    }

    /*
     * Conditional integration: the integrator only moves while the loop has
     * voltage left. It is also held inside the limit, so a long saturation
     * cannot build a demand that the bus could never make.
     */
    if (!saturated) {
        loop->integral_d += loop->ki * ed * loop->ts_s;
        loop->integral_q += loop->ki * eq * loop->ts_s;
        loop->integral_d = fminf(fmaxf(loop->integral_d, -limit), limit);
        loop->integral_q = fminf(fmaxf(loop->integral_q, -limit), limit);
    }

    svm_duties(valpha, vbeta, vbus, duty, NULL);
    return saturated;
}
