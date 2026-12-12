/*
 * The position loop: one proportional controller around the speed loop.
 *
 * The drive has one encoder angle, in electrical radians, and no index. That
 * angle repeats every electrical turn, so the position this loop sees is the
 * mechanical angle modulo 2 pi / pole_pairs, which is a quarter of a mechanical
 * turn on a four pole pair motor. The loop therefore holds a position inside
 * that window. A move that crosses the window takes the short way round, and a
 * multi turn position would need a counter driven by a hall edge or an index
 * pulse. This repo does not have one.
 *
 * The controller is proportional: a speed demand of kp times the angle error.
 * There is no integral, because the speed loop inside already removes a steady
 * speed error and an integral here would fight the wrap.
 *
 * kp comes from the wanted bandwidth: kp = 2 pi f, in (rad/s of mechanical
 * speed) per rad of mechanical angle. The speed loop is inside this one, so f
 * has to stay well below the speed loop band. The parameter file sets it to a
 * fifth of that band.
 */
#ifndef BLDC_POSITION_LOOP_H
#define BLDC_POSITION_LOOP_H

#include <stdint.h>

typedef struct {
    float kp;        /* (rad/s) / rad, mechanical */
    float max_speed; /* rad/s, mechanical, the speed demand limit */
} position_loop_t;

/* Proportional gain for a wanted closed loop bandwidth, in Hz. */
float position_loop_gain(float loop_hz);

/* Set the gain and the speed limit. */
void position_loop_init(position_loop_t *loop, float kp, float max_speed);

/* Shortest angle from theta_meas to theta_ref, in rad, within plus or minus
 * pi / pole_pairs. */
float position_error(float theta_ref_elec, float theta_meas_elec,
                     uint32_t pole_pairs);

/*
 * One step. Both angles are electrical, in rad. Returns a mechanical speed
 * demand in rad/s, clamped to the limit.
 */
float position_loop_step(const position_loop_t *loop, float theta_ref_elec,
                         float theta_meas_elec, uint32_t pole_pairs);

#endif /* BLDC_POSITION_LOOP_H */
