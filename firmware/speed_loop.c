#include "speed_loop.h"

#include <math.h>
#include <stddef.h>

#define TWO_PI_F 6.28318530717958647692f
#define PI_F 3.14159265358979323846f

/* The integrator zero sits at a fifth of the wanted band. */
#define SPEED_ZERO_RATIO 5.0f

void speed_loop_gains(float inertia_kg_m2, float kt, float loop_hz, float *kp,
                      float *ki)
{
    if (kt <= 0.0f) {
        if (kp != NULL) {
            *kp = 0.0f;
        }
        if (ki != NULL) {
            *ki = 0.0f;
        }
        return;
    }
    const float wc = TWO_PI_F * loop_hz;
    const float proportional = inertia_kg_m2 * wc / kt;
    if (kp != NULL) {
        *kp = proportional;
    }
    if (ki != NULL) {
        *ki = proportional * wc / SPEED_ZERO_RATIO;
    }
}

void speed_loop_init(speed_loop_t *loop, float kp, float ki, float ts_s,
                     float limit_a)
{
    if (loop == NULL) {
        return;
    }
    loop->kp = kp;
    loop->ki = ki;
    loop->ts_s = ts_s;
    loop->integral = 0.0f;
    loop->limit_a = limit_a;
}

void speed_loop_reset(speed_loop_t *loop)
{
    if (loop == NULL) {
        return;
    }
    loop->integral = 0.0f;
}

bool speed_loop_step(speed_loop_t *loop, float speed_ref, float speed,
                     float *iq_ref)
{
    if (loop == NULL) {
        return false;
    }

    const float error = speed_ref - speed;
    const float raw = loop->kp * error + loop->integral;

    float out = raw;
    bool limited = false;
    if (loop->limit_a > 0.0f) {
        if (out > loop->limit_a) {
            out = loop->limit_a;
            limited = true;
        } else if (out < -loop->limit_a) {
            out = -loop->limit_a;
            limited = true;
        }
    }

    /*
     * Conditional integration: while the output sits on the limit and the
     * error pushes it further, the integrator holds. It is also held inside
     * the limit, so the release from a long clamp is quick.
     */
    if (!limited) {
        loop->integral += loop->ki * error * loop->ts_s;
        loop->integral = fminf(fmaxf(loop->integral, -loop->limit_a),
                               loop->limit_a);
    }

    if (iq_ref != NULL) {
        *iq_ref = out;
    }
    return limited;
}

float speed_from_angle(float theta_prev_elec, float theta_now_elec, float ts_s,
                       uint32_t pole_pairs)
{
    if (ts_s <= 0.0f || pole_pairs == 0u) {
        return 0.0f;
    }
    float delta = theta_now_elec - theta_prev_elec;
    if (delta > PI_F) {
        delta -= TWO_PI_F;
    } else if (delta < -PI_F) {
        delta += TWO_PI_F;
    }
    return delta / ((float)pole_pairs * ts_s);
}
