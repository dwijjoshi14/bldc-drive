#include "position_loop.h"

#include <math.h>
#include <stddef.h>

#define TWO_PI_F 6.28318530717958647692f

float position_loop_gain(float loop_hz)
{
    return TWO_PI_F * loop_hz;
}

void position_loop_init(position_loop_t *loop, float kp, float max_speed)
{
    if (loop == NULL) {
        return;
    }
    loop->kp = kp;
    loop->max_speed = max_speed;
}

float position_error(float theta_ref_elec, float theta_meas_elec,
                     uint32_t pole_pairs)
{
    if (pole_pairs == 0u) {
        return 0.0f;
    }
    /* Mechanical angle error, then wrap it into one electrical turn. */
    const float per_turn = TWO_PI_F / (float)pole_pairs;
    const float half = 0.5f * per_turn;
    float error = (theta_ref_elec - theta_meas_elec) / (float)pole_pairs;
    while (error > half) {
        error -= per_turn;
    }
    while (error < -half) {
        error += per_turn;
    }
    return error;
}

float position_loop_step(const position_loop_t *loop, float theta_ref_elec,
                         float theta_meas_elec, uint32_t pole_pairs)
{
    if (loop == NULL) {
        return 0.0f;
    }
    const float error = position_error(theta_ref_elec, theta_meas_elec,
                                       pole_pairs);
    float speed = loop->kp * error;
    if (loop->max_speed > 0.0f) {
        speed = fminf(fmaxf(speed, -loop->max_speed), loop->max_speed);
    }
    return speed;
}
